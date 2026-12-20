#include "slider_element.h"

#include "update_coordinator.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QApplication>
#include <QCoreApplication>
#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QMouseEvent>
#include <QCursor>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QPointF>
#include <QStringList>

#include "cursor_utils.h"
#include "pv_name_utils.h"
#include "text_font_utils.h"
#include "window_utils.h"
#include "medm_widget_state.h"

namespace {

constexpr double kSampleValue = 0.6;
constexpr int kTickCount = 11;
constexpr short kInvalidSeverity = 3;
constexpr double kValueEpsilonFactor = 1e-6;
constexpr qreal kMinimumTrackTravel = 1.0;
constexpr qreal kPreferredMinimumThumbExtent = 30.0;
/* MEDM's BORDER_WIDTH: a valuator without labels is this much taller or
 * wider than its scale, for the keyboard popup. */
constexpr qreal kValuatorPopupBorder = 5.0;

QColor alarmColorForSeverity(short severity)
{
  switch (severity) {
  case 0:
    return QColor(0, 205, 0);
  case 1:
    return QColor(255, 255, 0);
  case 2:
    return QColor(255, 0, 0);
  case 3:
    return QColor(255, 255, 255);
  default:
    return QColor(204, 204, 204);
  }
}

qreal boundedThumbExtent(qreal availableExtent)
{
  if (!std::isfinite(availableExtent) || availableExtent <= 0.0) {
    return 0.0;
  }

  const qreal desiredExtent = std::max<qreal>(availableExtent * 0.10,
      kPreferredMinimumThumbExtent);
  const qreal maxExtent = std::max<qreal>(1.0,
      availableExtent - kMinimumTrackTravel);
  return std::clamp(desiredExtent, 1.0, maxExtent);
}

/* The travel of the thumb's center in an XmScale trough, which
 * SliderElement::troughRectForTrack() widens back to the trough. */
QRectF thumbTravelInTrough(const QRectF &trough, bool vertical,
    qreal *thumbExtent)
{
  const qreal length = vertical ? trough.height() : trough.width();
  qreal extent = boundedThumbExtent(length);
  if (extent <= 0.0) {
    return QRectF();
  }
  /* MEDM draws and moves the thumb of a scale too short for it. Shrink
   * the thumb so it keeps some travel, or the slider would draw nothing
   * and ignore clicks. */
  extent = std::min(extent,
      std::max<qreal>(1.0, length - 4.0 - kMinimumTrackTravel));
  if (thumbExtent) {
    *thumbExtent = extent;
  }
  const qreal endPadding = extent / 2.0 + 2.0;
  return vertical ? trough.adjusted(0.0, endPadding, 0.0, -endPadding)
                  : trough.adjusted(endPadding, 0.0, -endPadding, 0.0);
}

QFont shrinkFontToFit(const QFont &baseFont, const QStringList &texts,
    const QSizeF &targetSize)
{
  if (texts.isEmpty() || targetSize.width() <= 0.0 || targetSize.height() <= 0.0) {
    return baseFont;
  }

  QFont font(baseFont);
  int pixelSize = font.pixelSize();
  double size = pixelSize > 0 ? static_cast<double>(pixelSize)
      : font.pointSizeF();
  if (size <= 0.0) {
    const int pointSize = font.pointSize();
    size = pointSize > 0 ? static_cast<double>(pointSize) : 12.0;
    font.setPointSizeF(size);
    pixelSize = font.pixelSize();
  }

  auto applySize = [&](double newSize) {
    const double clamped = std::max(1.0, newSize);
    if (pixelSize > 0) {
      font.setPixelSize(std::max(1, static_cast<int>(std::round(clamped))));
    } else {
      font.setPointSizeF(clamped);
    }
  };

  auto fits = [&]() {
    const QFontMetricsF metrics(font);
    double lineHeight = metrics.height();
    if (lineHeight <= 0.0) {
      lineHeight = metrics.ascent() + metrics.descent();
    }
    if (lineHeight <= 0.0) {
      return true;
    }
    const double totalHeight = lineHeight * texts.size();
    if (totalHeight > targetSize.height() + 0.1) {
      return false;
    }
    const double availableWidth = targetSize.width();
    for (const QString &text : texts) {
      if (text.isEmpty()) {
        continue;
      }
      if (metrics.horizontalAdvance(text) > availableWidth + 0.1) {
        return false;
      }
    }
    return true;
  };

  constexpr double kMinSize = 6.0;
  applySize(size);
  int iterations = 0;
  while (!fits() && size > kMinSize && iterations < 64) {
    size -= 1.0;
    if (size < kMinSize) {
      size = kMinSize;
    }
    applySize(size);
    ++iterations;
  }

  return font;
}

} // namespace

SliderElement::SliderElement(QWidget *parent)
  : QWidget(parent)
{
  setAttribute(Qt::WA_OpaquePaintEvent, true);
  setAutoFillBackground(false);
  setFocusPolicy(Qt::NoFocus);
  /* As MEDM's limitsAttributeInit(), a new slider takes its limits and
   * precision from the channel. */
  limits_.lowSource = PvLimitSource::kChannel;
  limits_.highSource = PvLimitSource::kChannel;
  limits_.precisionSource = PvLimitSource::kChannel;
  limits_.lowDefault = 0.0;
  limits_.highDefault = 1.0;  /* MEDM's HOPR_DEFAULT */
  limits_.precisionDefault = 0;
  runtimeLow_ = limits_.lowDefault;
  runtimeHigh_ = limits_.highDefault;
}

void SliderElement::setSelected(bool selected)
{
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  update();
}

bool SliderElement::isSelected() const
{
  return selected_;
}

QColor SliderElement::foregroundColor() const
{
  return foregroundColor_;
}

void SliderElement::setForegroundColor(const QColor &color)
{
  if (foregroundColor_ == color) {
    return;
  }
  foregroundColor_ = color;
  update();
}

QColor SliderElement::backgroundColor() const
{
  return backgroundColor_;
}

void SliderElement::setBackgroundColor(const QColor &color)
{
  if (backgroundColor_ == color) {
    return;
  }
  backgroundColor_ = color;
  update();
}

TextColorMode SliderElement::colorMode() const
{
  return colorMode_;
}

void SliderElement::setColorMode(TextColorMode mode)
{
  if (colorMode_ == mode) {
    return;
  }
  colorMode_ = mode;
  update();
}

MeterLabel SliderElement::label() const
{
  return label_;
}

void SliderElement::setLabel(MeterLabel label)
{
  if (label_ == label) {
    return;
  }
  label_ = label;
  update();
}

BarDirection SliderElement::direction() const
{
  return direction_;
}

void SliderElement::setDirection(BarDirection direction)
{
  if (direction_ == direction) {
    return;
  }
  direction_ = direction;
  update();
}

double SliderElement::increment() const
{
  return increment_;
}

void SliderElement::setIncrement(double increment)
{
  double sanitized = std::isfinite(increment) ? increment : 0.0;
  if (sanitized < 0.0) {
    sanitized = -sanitized;
  }
  if (increment_ == sanitized) {
    return;
  }
  increment_ = sanitized;
  update();
}

const PvLimits &SliderElement::limits() const
{
  return limits_;
}

double SliderElement::displayLowLimit() const
{
  return effectiveLowLimit();
}

double SliderElement::displayHighLimit() const
{
  return effectiveHighLimit();
}

void SliderElement::setLimits(const PvLimits &limits)
{
  limits_ = limits;
  limits_.precisionDefault = std::clamp(limits_.precisionDefault, 0, 17);
  runtimeLimitsValid_ = false;
  runtimeLow_ = limits_.lowDefault;
  runtimeHigh_ = limits_.highDefault;
  update();
}

bool SliderElement::hasExplicitLimitsBlock() const
{
  return hasExplicitLimitsBlock_;
}

void SliderElement::setHasExplicitLimitsBlock(bool hasBlock)
{
  hasExplicitLimitsBlock_ = hasBlock;
}

bool SliderElement::hasExplicitLimitsData() const
{
  return hasExplicitLimitsData_;
}

void SliderElement::setHasExplicitLimitsData(bool hasData)
{
  hasExplicitLimitsData_ = hasData;
}

bool SliderElement::hasExplicitLowLimitData() const
{
  return hasExplicitLowLimitData_;
}

void SliderElement::setHasExplicitLowLimitData(bool hasData)
{
  hasExplicitLowLimitData_ = hasData;
}

bool SliderElement::hasExplicitHighLimitData() const
{
  return hasExplicitHighLimitData_;
}

void SliderElement::setHasExplicitHighLimitData(bool hasData)
{
  hasExplicitHighLimitData_ = hasData;
}

bool SliderElement::hasExplicitPrecisionData() const
{
  return hasExplicitPrecisionData_;
}

void SliderElement::setHasExplicitPrecisionData(bool hasData)
{
  hasExplicitPrecisionData_ = hasData;
}

QString SliderElement::channel() const
{
  return channel_;
}

void SliderElement::setChannel(const QString &channel)
{
  const QString normalized = PvNameUtils::normalizePvName(channel);
  if (channel_ == normalized) {
    return;
  }
  channel_ = normalized;
  setToolTip(QString());
  update();
}

void SliderElement::setExecuteMode(bool execute)
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  if (executeMode_ == execute) {
    return;
  }
  if (dragging_) {
    releaseMouse();
    dragging_ = false;
  }
  executeMode_ = execute;
  setFocusPolicy(executeMode_ ? Qt::StrongFocus : Qt::NoFocus);
  if (!executeMode_ && hasFocus()) {
    clearFocus();
  }
  clearRuntimeState();
  updateCursor();
}

bool SliderElement::isExecuteMode() const
{
  return executeMode_;
}

void SliderElement::setRuntimeConnected(bool connected)
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  if (runtimeConnected_ == connected) {
    return;
  }
  runtimeConnected_ = connected;
  if (!runtimeConnected_) {
    runtimeWriteAccess_ = false;
    runtimeSeverity_ = kInvalidSeverity;
  }
  updateCursor();
  update();
}

void SliderElement::setRuntimeWriteAccess(bool writeAccess)
{
  if (runtimeWriteAccess_ == writeAccess) {
    return;
  }
  runtimeWriteAccess_ = writeAccess;
  updateCursor();
}

void SliderElement::setRuntimeSeverity(short severity)
{
  short clamped = std::clamp<short>(severity, 0, 3);
  if (runtimeSeverity_ == clamped) {
    return;
  }
  runtimeSeverity_ = clamped;
  if (executeMode_ && colorMode_ == TextColorMode::kAlarm) {
    update();
  }
}

void SliderElement::setRuntimeLimits(double low, double high)
{
  if (std::isnan(low) || std::isnan(high)) {
    return;
  }
  /* As MEDM's valuatorUpdateGraphicalInfoCb(), widen only 0 to 0; equal
   * limits elsewhere, such as 5 to 5, are kept, so nothing past them is
   * written. */
  if (high == 0.0 && low == 0.0) {
    high = 1.0;
  }
  runtimeLow_ = low;
  runtimeHigh_ = high;
  runtimeLimitsValid_ = true;
  if (executeMode_) {
    update();
  }
}

void SliderElement::setRuntimePrecision(int precision)
{
  int clamped = std::clamp(precision, 0, 17);
  if (runtimePrecision_ == clamped) {
    return;
  }
  runtimePrecision_ = clamped;
  if (executeMode_) {
    update();
  }
}

void SliderElement::setRuntimeValue(double value)
{
  if (!executeMode_) {
    return;
  }
  if (!std::isfinite(value)) {
    return;
  }
  bool firstValue = !hasRuntimeValue_;
  bool changed = firstValue || std::abs(value - runtimeValue_) > sliderEpsilon();
  runtimeValue_ = value;
  hasRuntimeValue_ = true;
  if (!dragging_ && changed) {
    update();
  }
}

void SliderElement::clearRuntimeValue()
{
  /* A drag in progress shows the value being dragged to, which stays. */
  if (!hasRuntimeValue_ || dragging_) {
    return;
  }
  hasRuntimeValue_ = false;
  if (executeMode_) {
    update();
  }
}

void SliderElement::clearRuntimeState()
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  if (dragging_) {
    releaseMouse();
  }
  runtimeConnected_ = false;
  runtimeWriteAccess_ = false;
  runtimeSeverity_ = 0;
  runtimeLimitsValid_ = false;
  runtimePrecision_ = -1;
  runtimeLow_ = limits_.lowDefault;
  runtimeHigh_ = limits_.highDefault;
  hasRuntimeValue_ = false;
  runtimeValue_ = defaultSampleValue();
  dragging_ = false;
  dragValue_ = runtimeValue_;
  hasLastSentValue_ = false;
  lastSentValue_ = runtimeValue_;
  updateCursor();
  update();
}

void SliderElement::setActivationCallback(const std::function<void(double)> &callback)
{
  activationCallback_ = callback;
  hasLastSentValue_ = false;
  updateCursor();
}

void SliderElement::mousePressEvent(QMouseEvent *event)
{
  // Forward middle button and right-click events to parent window for PV info functionality
  if (executeMode_ && (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton)) {
    if (forwardMouseEventToParent(event)) {
      return;
    }
  }

  // Forward left clicks to parent when PV Info picking mode is active
  if (executeMode_ && event->button() == Qt::LeftButton && isParentWindowInPvInfoMode(this)) {
    if (forwardMouseEventToParent(event)) {
      return;
    }
  }

  if (!isInteractive() || event->button() != Qt::LeftButton) {
    QWidget::mousePressEvent(event);
    return;
  }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QPointF pos = event->position();
#else
  const QPointF pos = event->localPos();
#endif
  setFocus(Qt::MouseFocusReason);

  QRectF limitRect;
  QRectF channelRect;
  qreal thumbExtent = 0.0;
  const QRectF trackRect = trackRectForPainting(rect(), limitRect, channelRect,
      &thumbExtent);
  if (!trackRect.isValid() || trackRect.isEmpty()) {
    QWidget::mousePressEvent(event);
    return;
  }

  const QRectF thumbRect = thumbRectForTrack(trackRect, thumbExtent).adjusted(
      -1.0, -1.0, 1.0, 1.0);

  if (thumbRect.contains(pos)) {
    /* Without finite limits a thumb position has no value: MEDM, which
     * converts HOPR through float, would write infinity. Start no drag. */
    if (!std::isfinite(effectiveLowLimit())
        || !std::isfinite(effectiveHighLimit())) {
      event->accept();
      return;
    }
    beginDrag(currentDisplayedValue(), false);
    /* As Motif's XmScale, keep the point where the thumb was grabbed under
     * the pointer, so the first motion moves the value by that motion
     * instead of jumping the thumb's center to the pointer. */
    dragGrabOffset_ = pos - thumbRect.center();
    event->accept();
    return;
  }

  if (!troughRectForTrack(trackRect, thumbExtent).contains(pos)) {
    QWidget::mousePressEvent(event);
    return;
  }

  double step = keyboardStep(event->modifiers());
  if (!std::isfinite(step) || step <= 0.0) {
    step = 1.0;
  }

  const double currentValue = currentDisplayedValue();
  const double requestedValue = valueFromPosition(pos);
  const double epsilon = sliderEpsilon();

  int direction = 0;
  if (std::isfinite(currentValue) && std::isfinite(requestedValue)) {
    if (requestedValue > currentValue + epsilon) {
      direction = 1;
    } else if (requestedValue < currentValue - epsilon) {
      direction = -1;
    }
  }

  if (direction == 0) {
    const QPointF thumbCenter = thumbRect.center();
    if (isVertical()) {
      const double delta = pos.y() - thumbCenter.y();
      if (std::abs(delta) > 0.5) {
        direction = delta > 0.0 ? (isDirectionInverted() ? 1 : -1)
                                : (isDirectionInverted() ? -1 : 1);
      }
    } else {
      const double delta = pos.x() - thumbCenter.x();
      if (std::abs(delta) > 0.5) {
        direction = delta > 0.0 ? (isDirectionInverted() ? -1 : 1)
                                : (isDirectionInverted() ? 1 : -1);
      }
    }
  }

  if (direction != 0) {
    applyKeyboardDelta(direction * step);
  }

  event->accept();
}

void SliderElement::mouseMoveEvent(QMouseEvent *event)
{
  if (!dragging_) {
    QWidget::mouseMoveEvent(event);
    return;
  }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QPointF pos = event->position();
#else
  const QPointF pos = event->localPos();
#endif
  dragMoved_ = true;
  updateDrag(valueFromPosition(pos - dragGrabOffset_), false);
  event->accept();
}

void SliderElement::mouseReleaseEvent(QMouseEvent *event)
{
  if (!dragging_ || event->button() != Qt::LeftButton) {
    QWidget::mouseReleaseEvent(event);
    return;
  }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QPointF pos = event->position();
#else
  const QPointF pos = event->localPos();
#endif
  QRectF limitRect;
  QRectF channelRect;
  qreal thumbExtent = 0.0;
  const QRectF trackRect = trackRectForPainting(rect(), limitRect, channelRect,
      &thumbExtent);

  bool releaseOnThumb = false;
  if (trackRect.isValid() && !trackRect.isEmpty()) {
    QRectF thumbRect = thumbRectForTrack(trackRect, thumbExtent).adjusted(
        -1.0, -1.0, 1.0, 1.0);
    releaseOnThumb = thumbRect.contains(pos);
  }

  if (releaseOnThumb && !dragMoved_) {
    /* As MEDM's XmScale, a click on the thumb changes nothing. A value
     * outside the limits stays shown instead of the limit the thumb is
     * drawn at, so the next step starts from the channel's value. */
    dragging_ = false;
    releaseMouse();
    updateCursor();
    update();
  } else if (releaseOnThumb) {
    endDrag(currentDisplayedValue(), false);
  } else {
    endDrag(valueFromPosition(pos - dragGrabOffset_), true);
  }
  event->accept();
}

void SliderElement::keyPressEvent(QKeyEvent *event)
{
  if (!isInteractive()) {
    QWidget::keyPressEvent(event);
    return;
  }

  const double step = keyboardStep(event->modifiers());
  double delta = 0.0;
  bool handled = false;
  switch (event->key()) {
  case Qt::Key_Right:
    delta = isDirectionInverted() ? -step : step;
    handled = true;
    break;
  case Qt::Key_Left:
    delta = isDirectionInverted() ? step : -step;
    handled = true;
    break;
  case Qt::Key_Up:
    if (isVertical()) {
      delta = isDirectionInverted() ? -step : step;
      handled = true;
    }
    break;
  case Qt::Key_Down:
    if (isVertical()) {
      delta = isDirectionInverted() ? step : -step;
      handled = true;
    }
    break;
  default:
    QWidget::keyPressEvent(event);
    return;
  }

  if (!handled || !std::isfinite(step) || step <= 0.0
      || delta == 0.0 || !std::isfinite(delta)) {
    QWidget::keyPressEvent(event);
    return;
  }

  applyKeyboardDelta(delta);
  event->accept();
}

void SliderElement::paintEvent(QPaintEvent *event)
{
  QWidget::paintEvent(event);

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  painter.fillRect(rect(), effectiveBackground());

  // In execute mode, don't draw slider elements if disconnected or no channel
  if (executeMode_ && (!runtimeConnected_ || channel_.trimmed().isEmpty())) {
    if (selected_) {
      paintSelectionOverlay(painter);
    }
    return;
  }

  QRectF limitRect;
  QRectF channelRect;
  qreal thumbExtent = 0.0;
  QRectF trackRect = trackRectForPainting(rect(), limitRect, channelRect,
      &thumbExtent);
  if (!trackRect.isValid() || trackRect.isEmpty()) {
    if (selected_) {
      paintSelectionOverlay(painter);
    }
    return;
  }

  paintTrack(painter, troughRectForTrack(trackRect, thumbExtent));
  /* Ticks removed per user request */
  /* paintTicks(painter, trackRect); */
  paintThumb(painter, trackRect, thumbExtent);
  paintLabels(painter, trackRect, limitRect, channelRect);

  if (selected_) {
    paintSelectionOverlay(painter);
  }
}

QRectF SliderElement::trackRectForPainting(QRectF contentRect,
    QRectF &limitRect, QRectF &channelRect, qreal *thumbExtent) const
{
  limitRect = QRectF();
  channelRect = QRectF();
  if (thumbExtent) {
    *thumbExtent = 0.0;
  }

  QRectF workingRect = contentRect;
  const bool vertical = isVertical();
  const bool showChannel = label_ == MeterLabel::kChannel;
  const bool showLimits = shouldShowLimitLabels();

  const qreal widgetLeft = 0.0;
  const qreal widgetRight = static_cast<qreal>(width());

  if (vertical && !showLimits) {
    /* As in MEDM, the XmScale of a valuator without labels is its width
     * less a border for the keyboard popup, at the right. The trough sits
     * inside the scale's one-pixel highlight border. */
    const qreal scaleWidth = std::max<qreal>(3.0,
        contentRect.width() - kValuatorPopupBorder);
    const QRectF trough(contentRect.right() - scaleWidth + 1.0,
        contentRect.top() + 1.0, scaleWidth - 2.0,
        contentRect.height() - 2.0);
    return thumbTravelInTrough(trough, true, thumbExtent);
  }

  if (vertical) {
    if (showChannel) {
      const qreal maxLabelHeight = std::min<qreal>(24.0,
          workingRect.height() * 0.35);
      if (maxLabelHeight > 6.0) {
        channelRect = QRectF(widgetLeft, workingRect.top(),
            widgetRight - widgetLeft, maxLabelHeight);
        workingRect.setTop(channelRect.bottom() + 4.0);
      }
    }    
    if (showLimits) {
      const qreal maxLabelWidth = std::min<qreal>(24.0,
          workingRect.width() * 0.35);
      if (maxLabelWidth > 6.0) {
        limitRect = QRectF(workingRect.left(), workingRect.top(), maxLabelWidth,
            workingRect.height());
        workingRect.setLeft(limitRect.right() + 4.0);
        if (limitRect.isValid()) {
          const qreal trackBoundary = workingRect.left();
          const qreal expandedRight = trackBoundary + 7.0;
          limitRect.setRight(std::min(expandedRight, contentRect.right()));
        }
      }
    }
  } else {
    /* As in MEDM, the XmScale fills the bottom height/divisor rows, less a
     * border for the keyboard popup without labels, and the channel title,
     * limits and value are drawn in the rows above it. The trough sits
     * inside the scale's one-pixel highlight border. */
    qreal heightDivisor = 1.0;
    qreal popupBorder = kValuatorPopupBorder;
    if (label_ == MeterLabel::kChannel) {
      heightDivisor = 3.0;
      popupBorder = 0.0;
    } else if (showLimits) {
      heightDivisor = 2.0;
      popupBorder = 0.0;
    }
    const qreal scaleHeight = std::max<qreal>(3.0,
        std::floor(contentRect.height() / heightDivisor) - popupBorder);
    const qreal scaleTop = contentRect.bottom() - scaleHeight;
    if (showChannel) {
      channelRect = QRectF(widgetLeft, contentRect.top(),
          widgetRight - widgetLeft, scaleTop - contentRect.top());
    }
    if (showLimits) {
      limitRect = QRectF(contentRect.left(), contentRect.top(),
          contentRect.width(), scaleTop - contentRect.top());
    }
    const QRectF trough(contentRect.left() + 1.0, scaleTop + 1.0,
        contentRect.width() - 2.0, scaleHeight - 2.0);
    return thumbTravelInTrough(trough, false, thumbExtent);
  }

  //workingRect = workingRect.adjusted(4.0, 4.0, -4.0, -4.0);
  workingRect = workingRect.adjusted(1.0, 1.0, -2.0, -2.0);
  if (workingRect.width() < 2.0 || workingRect.height() < 2.0) {
    return QRectF();
  }

  /* As in MEDM, a vertical scale with labels is width/3 wide with the
   * channel and width/2 otherwise. Its thickness is calculated from the FULL
   * widget width (contentRect), not from workingRect which has already had
   * label space removed. */
  const int widthDivisor = label_ == MeterLabel::kChannel ? 3 : 2;
  const qreal trackWidth = std::max<qreal>(9.0,
      contentRect.width() / widthDivisor);
  const qreal trackRight = contentRect.right() + 1.0;
  const qreal availableWidth = std::max<qreal>(0.0,
      trackRight - workingRect.left());
  if (availableWidth <= 0.0) {
    return QRectF();
  }
  const qreal clampedTrackWidth = std::min(trackWidth, availableWidth);
  const qreal trackLeft = trackRight - clampedTrackWidth;
  if (showLimits && limitRect.isValid()) {
    const qreal adjustedRight = trackLeft - 1.0;
    limitRect.setRight(adjustedRight);
    if (limitRect.right() < limitRect.left()) {
      limitRect.setRight(limitRect.left());
    }
  }
  const qreal computedThumbExtent = boundedThumbExtent(workingRect.height());
  if (computedThumbExtent <= 0.0) {
    return QRectF();
  }
  if (thumbExtent) {
    *thumbExtent = computedThumbExtent;
  }
  const qreal reducedHeight = std::max<qreal>(kMinimumTrackTravel,
      workingRect.height() - computedThumbExtent);
  return QRectF(trackLeft, workingRect.top() + computedThumbExtent / 2.0,
      clampedTrackWidth, reducedHeight);
}

void SliderElement::paintTrack(QPainter &painter, const QRectF &trackRect) const
{
  painter.save();
  painter.setPen(Qt::NoPen);
  
  const QColor baseColor = effectiveBackground();
  
  /* Check if background is very dark using perceived luminance */
  const int r = baseColor.red();
  const int g = baseColor.green();
  const int b = baseColor.blue();
  const double luminance = 0.299 * r + 0.587 * g + 0.114 * b;
  const bool isVeryDark = luminance < 40.0;
  
  /* Draw main track background */
  QColor trackBg;
  if (isVeryDark) {
    /* For very dark backgrounds, brighten by 20% instead of darkening */
    const int brightenAmount = 52; /* 20% of 255 ≈ 26 */
    trackBg = QColor(std::min(255, r + brightenAmount), 
                     std::min(255, g + brightenAmount), 
                     std::min(255, b + brightenAmount));
  } else {
    trackBg = baseColor.darker(120);
  }
  painter.setBrush(trackBg);
  painter.drawRoundedRect(trackRect, 3.0, 3.0);
  
  /* Draw lowered bevel (2 pixels) */
  /* Dark shadow on top/left */
  QColor shadowColor;
  if (isVeryDark) {
    /* For very dark backgrounds, ensure shadow is darker but visible */
    shadowColor = QColor(std::max(0, r - 30), std::max(0, g - 30), std::max(0, b - 30));
  } else {
    shadowColor = baseColor.darker(150);
  }
  QPen bevelPen(shadowColor, 2.0);
  painter.setPen(bevelPen);
  painter.setBrush(Qt::NoBrush);
  QRectF bevelRect = trackRect.adjusted(1.0, 1.0, -1.0, -1.0);
  
  if (isVertical()) {
    /* Left edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.left(), bevelRect.bottom()));
    /* Top edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.top()));
  } else {
    /* Top edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.top()));
    /* Left edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.left(), bevelRect.bottom()));
  }
  
  /* Light highlight on bottom/right */
  QColor highlightColor;
  if (isVeryDark) {
    /* For very dark backgrounds, add absolute lightening to ensure visibility */
    highlightColor = QColor(std::min(255, r + 40), std::min(255, g + 40), std::min(255, b + 40));
  } else {
    highlightColor = baseColor.lighter(130);
  }
  bevelPen.setColor(highlightColor);
  painter.setPen(bevelPen);
  
  if (isVertical()) {
    /* Right edge - light highlight */
    painter.drawLine(QPointF(bevelRect.right(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
    /* Bottom edge - light highlight */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.bottom()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
  } else {
    /* Bottom edge - light highlight */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.bottom()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
    /* Right edge - light highlight */
    painter.drawLine(QPointF(bevelRect.right(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
  }
  
  painter.restore();

  //painter.save();
  //QPen debugPen(Qt::red);
  //debugPen.setWidthF(1.0);
  //painter.setPen(debugPen);
  //painter.setBrush(Qt::NoBrush);
  //painter.drawRect(trackRect.adjusted(0.5, 0.5, -0.5, -0.5));
  //painter.restore();
}

void SliderElement::paintThumb(QPainter &painter, const QRectF &trackRect,
    qreal thumbExtent) const
{
  painter.save();
  
  const QColor bgColor = effectiveBackground();
  const QColor thumbColor = bgColor;
  
  /* Check if background is very dark using perceived luminance */
  const int r = bgColor.red();
  const int g = bgColor.green();
  const int b = bgColor.blue();
  const double luminance = 0.299 * r + 0.587 * g + 0.114 * b;
  const bool isVeryDark = luminance < 40.0;
  
  /* Calculate thumb position, ensuring it stays within track bounds (minus bevel) */
  QRectF thumbRect = thumbRectForTrack(trackRect, thumbExtent);
  
  /* Draw main thumb body */
  painter.setPen(Qt::NoPen);
  painter.setBrush(thumbColor);
  painter.drawRoundedRect(thumbRect, 2.0, 2.0);
  
  /* Draw raised bevel (2 pixels) */
  QColor highlightColor;
  if (isVeryDark) {
    /* For very dark backgrounds, add absolute lightening to ensure visibility */
    highlightColor = QColor(std::min(255, r + 50), std::min(255, g + 50), std::min(255, b + 50));
  } else {
    highlightColor = thumbColor.lighter(140);
  }
  QPen bevelPen(highlightColor, 2.0);
  painter.setPen(bevelPen);
  painter.setBrush(Qt::NoBrush);
  QRectF bevelRect = thumbRect.adjusted(1.0, 1.0, -1.0, -1.0);
  
  /* Light highlight on top/left */
  if (isVertical()) {
    /* Left edge - light highlight */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.left(), bevelRect.bottom()));
    /* Top edge - light highlight */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.top()));
  } else {
    /* Top edge - light highlight */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.top()));
    /* Left edge - light highlight */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.top()),
                     QPointF(bevelRect.left(), bevelRect.bottom()));
  }
  
  /* Dark shadow on bottom/right */
  QColor shadowColor;
  if (isVeryDark) {
    /* For very dark backgrounds, use subtle darkening */
    shadowColor = QColor(std::max(0, r - 15), std::max(0, g - 15), std::max(0, b - 15));
  } else {
    shadowColor = thumbColor.darker(160);
  }
  bevelPen.setColor(shadowColor);
  painter.setPen(bevelPen);
  
  if (isVertical()) {
    /* Right edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.right(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
    /* Bottom edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.bottom()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
  } else {
    /* Bottom edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.left(), bevelRect.bottom()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
    /* Right edge - dark shadow */
    painter.drawLine(QPointF(bevelRect.right(), bevelRect.top()),
                     QPointF(bevelRect.right(), bevelRect.bottom()));
  }
  
  /* Draw center line: black for light backgrounds, white for dark backgrounds */
  const bool isLightBackground = luminance > 127.5;
  const QColor centerLineColor = isLightBackground ? Qt::black : Qt::white;
  QPen centerPen(centerLineColor, 1.0);
  painter.setPen(centerPen);
  
  if (isVertical()) {
    /* Horizontal center line */
    const qreal centerY = thumbRect.center().y();
    painter.drawLine(QPointF(thumbRect.left() + 2.0, centerY),
                     QPointF(thumbRect.right() - 2.0, centerY));
  } else {
    /* Vertical center line */
    const qreal centerX = thumbRect.center().x();
    painter.drawLine(QPointF(centerX, thumbRect.top() + 2.0),
                     QPointF(centerX, thumbRect.bottom() - 2.0));
  }
  
  painter.restore();
}

void SliderElement::paintTicks(QPainter &painter, const QRectF &trackRect) const
{
  painter.save();
  QPen pen(effectiveForeground().darker(140));
  pen.setWidth(1);
  painter.setPen(pen);

  for (int i = 0; i < kTickCount; ++i) {
    const double ratio = static_cast<double>(i) / (kTickCount - 1);
    if (isVertical()) {
      const qreal y = trackRect.top() + ratio * trackRect.height();
      const qreal x1 = trackRect.left() - 6.0;
      const qreal x2 = trackRect.right() + 6.0;
      painter.drawLine(QPointF(x1, y), QPointF(x2, y));
    } else {
      const qreal x = trackRect.left() + ratio * trackRect.width();
      const qreal y1 = trackRect.top() - 6.0;
      const qreal y2 = trackRect.bottom() + 6.0;
      painter.drawLine(QPointF(x, y1), QPointF(x, y2));
    }
  }

  painter.restore();
}

void SliderElement::paintLabels(QPainter &painter, const QRectF &trackRect,
    const QRectF &limitRect, const QRectF &channelRect) const
{
  if (label_ == MeterLabel::kNone || label_ == MeterLabel::kNoDecorations) {
    return;
  }

  painter.save();
  const QColor penColor = effectiveForeground();
  painter.setPen(penColor);
  painter.setBrush(Qt::NoBrush);

  QFont labelFont = medmSliderLabelFont(label_, direction_, size());
  if (labelFont.family().isEmpty()) {
    labelFont = painter.font();
  }
  painter.setFont(labelFont);

  if (!isVertical()) {
    paintHorizontalLabels(painter, limitRect);
    painter.restore();
    return;
  }

  if (label_ == MeterLabel::kChannel) {
    const QString text = channel_.trimmed();
    if (!text.isEmpty() && channelRect.isValid() && !channelRect.isEmpty()) {
      const QRectF channelBounds = channelRect.adjusted(2.0, 0.0, -2.0, -2.0);
      const Qt::Alignment channelAlignment = isVertical()
          ? (Qt::AlignHCenter | Qt::AlignBottom)
          : (Qt::AlignHCenter | Qt::AlignVCenter);
      painter.save();
      const QFont fitted = shrinkFontToFit(painter.font(), QStringList{text},
          channelBounds.size());
      painter.setFont(fitted);
      painter.drawText(channelBounds, channelAlignment, text);
      painter.restore();
      //drawDebugRect(channelRect);
    }
  }

  if (shouldShowLimitLabels() && limitRect.isValid() && !limitRect.isEmpty()) {
    const double lowValue = effectiveLowLimit();
    const double highValue = effectiveHighLimit();
    QString lowText = formatLimit(lowValue);
    QString highText = formatLimit(highValue);
    if (isDirectionInverted()) {
      std::swap(lowText, highText);
    }
    const bool showValue = executeMode_
        && (label_ == MeterLabel::kChannel || label_ == MeterLabel::kLimits);
    QString valueText;
    if (showValue) {
      if (runtimeConnected_ && (hasRuntimeValue_ || dragging_)) {
        valueText = formatLimit(currentDisplayedValue());
      } else {
        valueText = QStringLiteral("--");
      }
    }
    QRectF bounds = limitRect.adjusted(2.0, 2.0, -2.0, -2.0);
    bounds.setRight(std::min(bounds.right(), trackRect.left() - 1.0));
    if (bounds.right() < bounds.left()) {
      bounds.setRight(bounds.left());
    }
    QStringList limitSamples;
    limitSamples << highText << lowText;
    if (showValue) {
      limitSamples << valueText;
    }
    painter.save();
    const QFont fitted = shrinkFontToFit(painter.font(), limitSamples,
        bounds.size());
    painter.setFont(fitted);
    painter.drawText(bounds, Qt::AlignRight | Qt::AlignBottom, lowText);
    if (showValue) {
      painter.save();
      painter.setPen(effectiveForegroundForValueText());
      painter.drawText(bounds, Qt::AlignRight | Qt::AlignVCenter, valueText);
      painter.restore();
    }
    painter.drawText(bounds, Qt::AlignRight | Qt::AlignTop, highText);
    painter.restore();
    //drawDebugRect(limitRect);
  }

  painter.restore();
}

/* Horizontal labels where MEDM's valuatorRedrawValue and
 * valuatorUpdateGraphicalInfoCb draw them: the limits and value share a
 * baseline just above the scale, and the channel name is at the top left.
 * MEDM uses the valuator font as is, so text is not shrunk to fit. */
void SliderElement::paintHorizontalLabels(QPainter &painter,
    const QRectF &limitRect) const
{
  if (!limitRect.isValid()) {
    return;
  }
  const QFontMetrics metrics(painter.font());
  const int widgetWidth = width();

  if (label_ == MeterLabel::kChannel) {
    const QString text = channel_.trimmed();
    if (!text.isEmpty()) {
      painter.drawText(QPoint(2, metrics.ascent() + 2), text);
    }
  }

  QString lowText = formatLimit(effectiveLowLimit());
  QString highText = formatLimit(effectiveHighLimit());
  if (isDirectionInverted()) {
    std::swap(lowText, highText);
  }
  const int baseline = static_cast<int>(limitRect.bottom())
      - metrics.descent();
  painter.drawText(QPoint(2, baseline), lowText);
  painter.drawText(QPoint(widgetWidth - metrics.horizontalAdvance(highText)
          - 2, baseline),
      highText);

  if (executeMode_
      && (label_ == MeterLabel::kChannel || label_ == MeterLabel::kLimits)) {
    const QString valueText = runtimeConnected_
            && (hasRuntimeValue_ || dragging_)
        ? formatLimit(currentDisplayedValue()) : QStringLiteral("--");
    painter.save();
    painter.setPen(effectiveForegroundForValueText());
    painter.drawText(QPoint(widgetWidth / 2
            - metrics.horizontalAdvance(valueText) / 2, baseline),
        valueText);
    painter.restore();
  }
}

bool SliderElement::shouldShowLimitLabels() const
{
  return label_ == MeterLabel::kOutline || label_ == MeterLabel::kLimits
      || label_ == MeterLabel::kChannel;
}

QColor SliderElement::effectiveForeground() const
{
  if (executeMode_ && (!runtimeConnected_ || channel_.trimmed().isEmpty())) {
    return QColor(204, 204, 204);
  }
  if (foregroundColor_.isValid()) {
    return foregroundColor_;
  }
  if (const QWidget *parent = parentWidget()) {
    return parent->palette().color(QPalette::WindowText);
  }
  if (qApp) {
    return qApp->palette().color(QPalette::WindowText);
  }
  return QColor(Qt::black);
}

QColor SliderElement::effectiveForegroundForValueText() const
{
  if (executeMode_) {
    if (!runtimeConnected_ || channel_.trimmed().isEmpty()) {
      return QColor(204, 204, 204);
    }
    if (colorMode_ == TextColorMode::kAlarm) {
      return alarmColorForSeverity(runtimeSeverity_);
    }
  }
  return effectiveForeground();
}

QColor SliderElement::effectiveBackground() const
{
  if (executeMode_ && (!runtimeConnected_ || channel_.trimmed().isEmpty())) {
    return QColor(Qt::white);
  }
  if (backgroundColor_.isValid()) {
    return backgroundColor_;
  }
  if (const QWidget *parent = parentWidget()) {
    return parent->palette().color(QPalette::Window);
  }
  if (qApp) {
    return qApp->palette().color(QPalette::Window);
  }
  return QColor(Qt::white);
}

void SliderElement::paintSelectionOverlay(QPainter &painter) const
{
  painter.save();
  QPen pen(Qt::black);
  pen.setStyle(Qt::DashLine);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(rect().adjusted(0, 0, -1, -1));
  painter.restore();
}

bool SliderElement::isVertical() const
{
  return direction_ == BarDirection::kUp || direction_ == BarDirection::kDown;
}

bool SliderElement::isDirectionInverted() const
{
  return direction_ == BarDirection::kLeft || direction_ == BarDirection::kDown;
}

double SliderElement::normalizedValue() const
{
  const double low = effectiveLowLimit();
  const double high = effectiveHighLimit();
  const double value = currentDisplayedValue();
  if (!std::isfinite(low) || !std::isfinite(high) || !std::isfinite(value)) {
    return std::clamp(kSampleValue, 0.0, 1.0);
  }
  const double span = high - low;
  if (std::abs(span) < 1e-12) {
    return 0.0;
  }
  double normalized = (value - low) / span;
  return std::clamp(normalized, 0.0, 1.0);
}

double SliderElement::currentDisplayedValue() const
{
  if (dragging_) {
    return dragValue_;
  }
  if (executeMode_ && hasRuntimeValue_) {
    return runtimeValue_;
  }
  return defaultSampleValue();
}

double SliderElement::effectiveLowLimit() const
{
  if (executeMode_ && limits_.lowSource == PvLimitSource::kChannel
      && runtimeLimitsValid_) {
    return runtimeLow_;
  }
  return limits_.lowDefault;
}

double SliderElement::effectiveHighLimit() const
{
  if (executeMode_ && limits_.highSource == PvLimitSource::kChannel
      && runtimeLimitsValid_) {
    return runtimeHigh_;
  }
  return limits_.highDefault;
}

int SliderElement::effectivePrecision() const
{
  const int defaultPrecision = std::clamp(limits_.precisionDefault, 0, 17);
  if (limits_.precisionSource == PvLimitSource::kChannel) {
    if (runtimePrecision_ >= 0) {
      return std::clamp(runtimePrecision_, 0, 17);
    }
    return defaultPrecision;
  }
  return defaultPrecision;
}

double SliderElement::clampToLimits(double value) const
{
  double low = effectiveLowLimit();
  double high = effectiveHighLimit();
  if (!std::isfinite(low) || !std::isfinite(high)) {
    return value;
  }
  if (low > high) {
    std::swap(low, high);
  }
  if (value < low) {
    return low;
  }
  if (value > high) {
    return high;
  }
  return value;
}

double SliderElement::valueFromPosition(const QPointF &pos) const
{
  QRectF limitRect;
  QRectF channelRect;
  QRectF trackRect = trackRectForPainting(rect(), limitRect, channelRect);
  if (!trackRect.isValid() || trackRect.isEmpty()) {
    return currentDisplayedValue();
  }

  double normalized = 0.0;
  if (isVertical()) {
    const double y = std::clamp(pos.y(), trackRect.top(), trackRect.bottom());
    if (isDirectionInverted()) {
      normalized = (y - trackRect.top()) / trackRect.height();
    } else {
      normalized = (trackRect.bottom() - y) / trackRect.height();
    }
  } else {
    const double x = std::clamp(pos.x(), trackRect.left(), trackRect.right());
    if (isDirectionInverted()) {
      normalized = (trackRect.right() - x) / trackRect.width();
    } else {
      normalized = (x - trackRect.left()) / trackRect.width();
    }
  }
  normalized = std::clamp(normalized, 0.0, 1.0);

  const double low = effectiveLowLimit();
  const double high = effectiveHighLimit();
  if (!std::isfinite(low) || !std::isfinite(high)) {
    /* The raw 0 to 1 position is no value of the channel; a click in the
     * trough then steps toward the side of the thumb it is on. */
    return currentDisplayedValue();
  }
  const double span = high - low;
  if (!std::isfinite(span) || std::abs(span) < 1e-12) {
    return low;
  }
  return low + normalized * span;
}

QRectF SliderElement::troughRectForTrack(const QRectF &trackRect,
    qreal thumbExtent) const
{
  /* The track rectangle is the thumb center's travel. Painting and hit
   * testing must both include the trough beyond the travel limits. */
  const qreal endPadding = thumbExtent / 2.0 + 2.0;
  return isVertical()
      ? trackRect.adjusted(0.0, -endPadding, 0.0, endPadding)
      : trackRect.adjusted(-endPadding, 0.0, endPadding, 0.0);
}

QRectF SliderElement::thumbRectForTrack(const QRectF &trackRect,
    qreal thumbExtent) const
{
  if (!trackRect.isValid() || trackRect.isEmpty()) {
    return QRectF();
  }

  QRectF thumbRect = trackRect;
  const qreal bevelSize = 2.0;
  const qreal clampedThumbExtent = std::max<qreal>(1.0, thumbExtent);

  if (isVertical()) {
    const qreal thumbHeight = clampedThumbExtent;
    const qreal center = isDirectionInverted()
        ? trackRect.top() + normalizedValue() * trackRect.height()
        : trackRect.bottom() - normalizedValue() * trackRect.height();
    thumbRect.setTop(center - thumbHeight / 2.0);
    thumbRect.setBottom(center + thumbHeight / 2.0);
    thumbRect.setLeft(trackRect.left() + bevelSize);
    thumbRect.setRight(trackRect.right() - bevelSize);
  } else {
    const qreal thumbWidth = clampedThumbExtent;
    const qreal center = isDirectionInverted()
        ? trackRect.right() - normalizedValue() * trackRect.width()
        : trackRect.left() + normalizedValue() * trackRect.width();
    thumbRect.setLeft(center - thumbWidth / 2.0);
    thumbRect.setRight(center + thumbWidth / 2.0);
    thumbRect.setTop(trackRect.top() + bevelSize);
    thumbRect.setBottom(trackRect.bottom() - bevelSize);
  }

  return thumbRect;
}

void SliderElement::beginDrag(double value, bool sendInitial)
{
  dragging_ = true;
  dragMoved_ = false;
  dragGrabOffset_ = QPointF();
  grabMouse();
  double clamped = clampToLimits(value);
  dragValue_ = clamped;
  if (sendInitial) {
    runtimeValue_ = clamped;
    hasRuntimeValue_ = true;
    hasLastSentValue_ = false;
    sendActivationValue(clamped, true);
  } else {
    lastSentValue_ = clamped;
    hasLastSentValue_ = true;
  }
  update();
}

void SliderElement::updateDrag(double value, bool force)
{
  const double clamped = clampToLimits(value);
  dragValue_ = clamped;
  runtimeValue_ = clamped;
  hasRuntimeValue_ = true;
  sendActivationValue(clamped, force);
  update();
}

void SliderElement::endDrag(double value, bool force)
{
  if (!dragging_) {
    return;
  }
  updateDrag(value, force);
  dragging_ = false;
  releaseMouse();
  updateCursor();
}

void SliderElement::sendActivationValue(double value, bool force)
{
  if (!activationCallback_) {
    return;
  }
  if (!std::isfinite(value)) {
    return;
  }
  /* Drags pass values within the limits. A step is bounded by
   * applyKeyboardDelta() only on the side it moves toward, as in MEDM, and
   * is sent as it is. */
  if (!force && hasLastSentValue_
      && std::abs(value - lastSentValue_) <= sliderEpsilon()) {
    return;
  }
  activationCallback_(value);
  lastSentValue_ = value;
  hasLastSentValue_ = true;
}

void SliderElement::updateCursor()
{
  if (!executeMode_) {
    unsetCursor();
    return;
  }
  if (isInteractive()) {
    setCursor(CursorUtils::arrowCursor());
  } else {
    setCursor(CursorUtils::forbiddenCursor());
  }
}

bool SliderElement::isInteractive() const
{
  return executeMode_ && runtimeConnected_ && runtimeWriteAccess_
      && static_cast<bool>(activationCallback_);
}

double SliderElement::sliderEpsilon() const
{
  double span = effectiveHighLimit() - effectiveLowLimit();
  if (!std::isfinite(span)) {
    span = 1.0;
  }
  span = std::abs(span);
  double epsilon = span * kValueEpsilonFactor;
  if (!std::isfinite(epsilon) || epsilon <= 0.0) {
    epsilon = 1e-9;
  }
  return epsilon;
}

double SliderElement::defaultSampleValue() const
{
  const double low = limits_.lowDefault;
  const double high = limits_.highDefault;
  if (!std::isfinite(low) || !std::isfinite(high)) {
    return 0.0;
  }
  const double span = high - low;
  if (std::abs(span) < 1e-12) {
    return low;
  }
  const double clamped = std::clamp(kSampleValue, 0.0, 1.0);
  return low + span * clamped;
}

QString SliderElement::formatLimit(double value) const
{
  if (std::isnan(value)) {
    return QStringLiteral("--");
  }
  if (std::isinf(value)) {
    return value < 0.0 ? QStringLiteral("-inf") : QStringLiteral("inf");
  }
  const int digits = effectivePrecision();
  return QString::number(value, 'f', digits);
}

double SliderElement::keyboardStep(Qt::KeyboardModifiers modifiers) const
{
  double step = increment_;
  if (!std::isfinite(step) || step <= 0.0) {
    double span = effectiveHighLimit() - effectiveLowLimit();
    if (!std::isfinite(span)) {
      step = 1.0;
    } else {
      span = std::abs(span);
      step = span > 0.0 ? span / 100.0 : 1.0;
      if (!std::isfinite(step) || step <= 0.0) {
        step = 1.0;
      }
    }
  }
  if (modifiers & Qt::ControlModifier) {
    step *= 10.0;
  }
  return step;
}

bool SliderElement::applyKeyboardDelta(double delta)
{
  if (!std::isfinite(delta) || delta == 0.0) {
    return false;
  }

  /* A step moves the channel's value. Until the channel sends a finite
   * value, as while it reports NaN, the editor's sample value stands in
   * for it, and stepping from that wrote a value nobody chose. */
  if (!hasRuntimeValue_ || !std::isfinite(runtimeValue_)) {
    return false;
  }
  const double baseValue = runtimeValue_;

  /* MEDM's valuatorValueChanged() bounds a step only by the limit it moves
   * toward, MAX(lopr, value - increment) or MIN(hopr, value + increment),
   * so a value outside the limits steps from where it is instead of
   * jumping to the opposite limit, and a value between steps of the
   * increment moves by exactly the increment. */
  double candidate = baseValue + delta;
  double low = effectiveLowLimit();
  double high = effectiveHighLimit();
  if (std::isfinite(low) && std::isfinite(high)) {
    if (low > high) {
      std::swap(low, high);
    }
    candidate = delta < 0.0 ? std::max(low, candidate)
                            : std::min(high, candidate);
  }

  if (!std::isfinite(candidate)) {
    return false;
  }

  /* Only a step held at the limit it moves toward leaves the value as it
   * is. Any other step is sent, however small against the limits: a
   * millionth of the span dropped every 0.001 step for limits 0 to 1000. */
  if (candidate == runtimeValue_) {
    return false;
  }

  runtimeValue_ = candidate;
  hasRuntimeValue_ = true;
  dragValue_ = candidate;
  /* MEDM sends every step. A step to the value this slider wrote last
   * must still be sent when the channel has moved away from it since. */
  sendActivationValue(candidate, true);
  update();
  return true;
}

bool SliderElement::forwardMouseEventToParent(QMouseEvent *event) const
{
  if (!event) {
    return false;
  }
  QWidget *target = window();
  if (!target) {
    return false;
  }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QPointF globalPosF = event->globalPosition();
  const QPoint globalPoint = globalPosF.toPoint();
  const QPointF localPos = target->mapFromGlobal(globalPoint);
  QMouseEvent forwarded(event->type(), localPos, localPos, globalPosF,
      event->button(), event->buttons(), event->modifiers());
#else
  const QPoint globalPoint = event->globalPos();
  const QPointF localPos = target->mapFromGlobal(globalPoint);
  QMouseEvent forwarded(event->type(), localPos, localPos,
      QPointF(globalPoint), event->button(), event->buttons(),
      event->modifiers());
#endif
  QCoreApplication::sendEvent(target, &forwarded);
  return true;
}
