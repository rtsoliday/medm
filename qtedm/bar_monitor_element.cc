#include "bar_monitor_element.h"

#include "medm_colors.h"
#include "text_font_utils.h"
#include "update_coordinator.h"
#include "text_format_utils.h"
#include "pv_name_utils.h"
#include "medm_widget_state.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <QApplication>
#include <QFont>
#include <QFontInfo>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QPen>

using TextFormatUtils::xcFloatText;

namespace {

constexpr double kSampleNormalizedValue = 0.65;
constexpr short kInvalidSeverity = 3;
constexpr int kAxisTickCount = 5;
constexpr qreal kAxisTickLength = 6.0;
constexpr qreal kMinimumTrackExtent = 8.0;
constexpr qreal kMinimumTrackExtentNoDecorations = 1.0;
constexpr qreal kMinimumAxisExtent = 12.0;
constexpr qreal kAxisSpacing = 4.0;
constexpr qreal kBevelWidth = 2.0;
constexpr qreal kLayoutPadding = 3.0;
// Unused: kMinimumLabelPointSize, kFontShrinkFactor, kFontGrowFactor, kLabelTextPadding, kMaxFontSizeIterations

bool useLightOverlayText(const QColor &background)
{
  if (!background.isValid()) {
    return false;
  }
  const QColor rgb = background.toRgb();
  const int luma = (299 * rgb.red() + 587 * rgb.green() + 114 * rgb.blue())
      / 1000;
  return luma <= 56;
}

} // namespace

struct BarMonitorElement::Layout
{
  QRectF trackRect;
  QRectF axisRect;
  QRectF readbackRect;
  QRectF channelRect;
  QString channelText;
  QString readbackText;
  QString lowLabel;
  QString highLabel;
  qreal lineHeight = 0.0;
  bool showAxis = false;
  bool showLimits = false;
  bool showReadback = false;
  bool showChannel = false;
  bool vertical = true;
};

BarMonitorElement::BarMonitorElement(QWidget *parent)
  : QWidget(parent)
{
  setAttribute(Qt::WA_OpaquePaintEvent, true);
  setAutoFillBackground(false);
  limits_.lowDefault = 0.0;
  limits_.highDefault = 1.0;  /* MEDM's HOPR_DEFAULT */
  limits_.precisionDefault = 1;
  clearRuntimeState();
}

void BarMonitorElement::setSelected(bool selected)
{
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  update();
}

bool BarMonitorElement::isSelected() const
{
  return selected_;
}

QColor BarMonitorElement::foregroundColor() const
{
  return foregroundColor_;
}

void BarMonitorElement::setForegroundColor(const QColor &color)
{
  if (foregroundColor_ == color) {
    return;
  }
  foregroundColor_ = color;
  update();
}

QColor BarMonitorElement::backgroundColor() const
{
  return backgroundColor_;
}

void BarMonitorElement::setBackgroundColor(const QColor &color)
{
  if (backgroundColor_ == color) {
    return;
  }
  backgroundColor_ = color;
  update();
}

TextColorMode BarMonitorElement::colorMode() const
{
  return colorMode_;
}

void BarMonitorElement::setColorMode(TextColorMode mode)
{
  if (colorMode_ == mode) {
    return;
  }
  colorMode_ = mode;
  update();
}

MeterLabel BarMonitorElement::label() const
{
  return label_;
}

void BarMonitorElement::setLabel(MeterLabel label)
{
  if (label_ == label) {
    return;
  }
  label_ = label;
  applyMedmMinimumSize();
  update();
}

BarDirection BarMonitorElement::direction() const
{
  return direction_;
}

void BarMonitorElement::setDirection(BarDirection direction)
{
  if (direction_ == direction) {
    return;
  }
  direction_ = direction;
  update();
}

BarFill BarMonitorElement::fillMode() const
{
  return fillMode_;
}

void BarMonitorElement::setFillMode(BarFill mode)
{
  if (fillMode_ == mode) {
    return;
  }
  fillMode_ = mode;
  update();
}

const PvLimits &BarMonitorElement::limits() const
{
  return limits_;
}

double BarMonitorElement::displayLowLimit() const
{
  return effectiveLowLimit();
}

double BarMonitorElement::displayHighLimit() const
{
  return effectiveHighLimit();
}

void BarMonitorElement::setLimits(const PvLimits &limits)
{
  limits_ = limits;
  limits_.precisionDefault = std::clamp(limits_.precisionDefault, 0, 17);
  if (limits_.precisionSource == PvLimitSource::kUser) {
    limits_.precisionSource = PvLimitSource::kDefault;
  }
  if (limits_.lowSource == PvLimitSource::kUser) {
    limits_.lowSource = PvLimitSource::kDefault;
  }
  if (limits_.highSource == PvLimitSource::kUser) {
    limits_.highSource = PvLimitSource::kDefault;
  }
  runtimeLimitsValid_ = false;
  if (!executeMode_) {
    runtimeLow_ = limits_.lowDefault;
    runtimeHigh_ = limits_.highDefault;
    runtimePrecision_ = limits_.precisionDefault;
    runtimeValue_ = defaultSampleValue();
  }
  update();
}

bool BarMonitorElement::hasExplicitLimitsBlock() const
{
  return hasExplicitLimitsBlock_;
}

void BarMonitorElement::setHasExplicitLimitsBlock(bool hasBlock)
{
  hasExplicitLimitsBlock_ = hasBlock;
}

bool BarMonitorElement::hasExplicitLimitsData() const
{
  return hasExplicitLimitsData_;
}

void BarMonitorElement::setHasExplicitLimitsData(bool hasData)
{
  hasExplicitLimitsData_ = hasData;
}

bool BarMonitorElement::hasExplicitLowLimitData() const
{
  return hasExplicitLowLimitData_;
}

void BarMonitorElement::setHasExplicitLowLimitData(bool hasData)
{
  hasExplicitLowLimitData_ = hasData;
}

bool BarMonitorElement::hasExplicitHighLimitData() const
{
  return hasExplicitHighLimitData_;
}

void BarMonitorElement::setHasExplicitHighLimitData(bool hasData)
{
  hasExplicitHighLimitData_ = hasData;
}

bool BarMonitorElement::hasExplicitPrecisionData() const
{
  return hasExplicitPrecisionData_;
}

void BarMonitorElement::setHasExplicitPrecisionData(bool hasData)
{
  hasExplicitPrecisionData_ = hasData;
}

QString BarMonitorElement::channel() const
{
  return channel_;
}

void BarMonitorElement::setChannel(const QString &channel)
{
  const QString normalized = PvNameUtils::normalizePvName(channel);
  if (channel_ == normalized) {
    return;
  }
  channel_ = normalized;
  setToolTip(QString());
  update();
}

void BarMonitorElement::setExecuteMode(bool execute)
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  if (executeMode_ == execute) {
    return;
  }
  executeMode_ = execute;
  /* Parent repaints skip opaque children. */
  setAttribute(Qt::WA_OpaquePaintEvent, !execute || !parentWidget());
  applyMedmMinimumSize();
  clearRuntimeState();
}

bool BarMonitorElement::isExecuteMode() const
{
  return executeMode_;
}

void BarMonitorElement::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  medmMinimumSize_.noteResize(*this);
  applyMedmMinimumSize();
}

/* MEDM's bar with decorations is at least 20x20, leaving room for its
 * trough and fill; without decorations it keeps the object size. While the
 * channel is disconnected MEDM unmanages the bar and paints only the object
 * white, so the bar keeps the object size then. */
void BarMonitorElement::applyMedmMinimumSize()
{
  medmMinimumSize_.apply(*this, executeMode_ && runtimeConnected_
      && label_ != MeterLabel::kNoDecorations);
}

void BarMonitorElement::setRuntimeConnected(bool connected)
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  if (runtimeConnected_ == connected) {
    return;
  }
  runtimeConnected_ = connected;
  if (!runtimeConnected_) {
    runtimeSeverity_ = kInvalidSeverity;
    hasRuntimeValue_ = false;
  }
  applyMedmMinimumSize();
  if (executeMode_) {
    UpdateCoordinator::instance().requestParentUpdate(this, true);
  }
}

void BarMonitorElement::setRuntimeSeverity(short severity)
{
  short clamped = std::clamp<short>(severity, 0, 3);
  if (runtimeSeverity_ == clamped) {
    return;
  }
  runtimeSeverity_ = clamped;
  if (executeMode_ && colorMode_ == TextColorMode::kAlarm) {
    UpdateCoordinator::instance().requestParentUpdate(this, true);
  }
}

void BarMonitorElement::setRuntimeValue(double value)
{
  if (!std::isfinite(value)) {
    return;
  }
  const bool firstValue = !hasRuntimeValue_;
  const bool changed = firstValue
      || std::abs(value - runtimeValue_) > valueEpsilon();
  runtimeValue_ = value;
  hasRuntimeValue_ = true;
  if (executeMode_ && runtimeConnected_ && changed) {
    UpdateCoordinator::instance().requestParentUpdate(this);
  }
}

void BarMonitorElement::clearRuntimeValue()
{
  if (!hasRuntimeValue_) {
    return;
  }
  hasRuntimeValue_ = false;
  if (executeMode_ && runtimeConnected_) {
    UpdateCoordinator::instance().requestParentUpdate(this);
  }
}

void BarMonitorElement::setRuntimeLimits(double low, double high)
{
  if (!std::isfinite(low) || !std::isfinite(high)) {
    return;
  }
  if (std::abs(high - low) < 1e-12) {
    high = low + 1.0;
  }
  runtimeLow_ = low;
  runtimeHigh_ = high;
  runtimeLimitsValid_ = true;
  if (executeMode_) {
    update();
  }
}

void BarMonitorElement::setRuntimePrecision(int precision)
{
  const int clamped = std::clamp(precision, 0, 17);
  if (runtimePrecision_ == clamped) {
    return;
  }
  runtimePrecision_ = clamped;
  if (executeMode_) {
    update();
  }
}

void BarMonitorElement::clearRuntimeState()
{
  const MedmWidgetUnmanagedUpdate unmanaged(*this,
      [this]() { return executeMode_ && !runtimeConnected_; });
  runtimeConnected_ = false;
  runtimeLimitsValid_ = false;
  hasRuntimeValue_ = false;
  runtimeLow_ = limits_.lowDefault;
  runtimeHigh_ = limits_.highDefault;
  runtimePrecision_ = -1;
  runtimeValue_ = defaultSampleValue();
  runtimeSeverity_ = kInvalidSeverity;
  applyMedmMinimumSize();
  if (executeMode_) {
    update();
  } else {
    update();
  }
}

namespace {

/* Xc's Rect3d (xc/Control.c): a frame shadeDepth pixels wide with the
 * Motif shadow colors, raised or depressed, around a background fill. */
void drawXcRect3d(QPainter &painter, const QRect &rect, int depth,
    bool raised, const QColor &background)
{
  QColor topShadow;
  QColor bottomShadow;
  MedmColors::computeShadowColors(background, topShadow, bottomShadow);
  const QColor &upperLeft = raised ? topShadow : bottomShadow;
  const QColor &lowerRight = raised ? bottomShadow : topShadow;
  const int x = rect.x();
  const int y = rect.y();
  const int width = std::max(0, rect.width() - 1);
  const int height = std::max(0, rect.height() - 1);
  /* One-pixel fills cover the pixels the shadow lines would, without a pen
   * change for every line: a bar repaints these frames on each value. */
  const auto line = [&painter](int x1, int y1, int x2, int y2,
      const QColor &color) {
    painter.fillRect(std::min(x1, x2), std::min(y1, y2),
        std::abs(x2 - x1) + 1, std::abs(y2 - y1) + 1, color);
  };
  for (int j = 0; j < depth; ++j) {
    line(x + j, y + j, x + j, y + height - j, upperLeft);
    line(x + j, y + j, x + width - j, y + j, upperLeft);
    line(x + j, y + height - j, x + width - j, y + height - j, lowerRight);
    line(x + width - j, y + j, x + width - j, y + height - j, lowerRight);
  }
  if (width > 2 * depth && height > 2 * depth) {
    painter.fillRect(x + depth, y + depth, width - 2 * depth,
        height - 2 * depth, background);
  }
}

} // namespace

/* MEDM draws every bar with decorations as Xc's BarGraph (xc/BarGraph.c
 * Resize, Redisplay, Draw_display). Labels "outline", "limits" and
 * "channel" add a scale with the limits, "limits" and "channel" a value
 * box, and "channel" the channel name above the bar (medmBar.c). */
void BarMonitorElement::paintXcBar(QPainter &painter,
    const QFontMetrics &metrics) const
{
  constexpr int kShadeDepth = 2;
  /* INDICATOR_OKAY_SIZE in medmWidget.h: longer bars get 11 scale
   * segments instead of 5. */
  constexpr int kIndicatorOkaySize = 80;
  const int d = kShadeDepth;
  const int w = width();
  const int h = height();
  const bool vertical = (direction_ == BarDirection::kUp
      || direction_ == BarDirection::kDown);
  const bool reversed = (direction_ == BarDirection::kDown
      || direction_ == BarDirection::kLeft);
  const int segments = label_ == MeterLabel::kNone ? 0
      : ((vertical ? h : w) > kIndicatorOkaySize ? 11 : 5);
  const bool valueVisible = label_ == MeterLabel::kLimits
      || label_ == MeterLabel::kChannel;
  const QString label = label_ == MeterLabel::kChannel
      ? channel_.trimmed() : QString();
  const int ascent = metrics.ascent();
  const int descent = metrics.descent();
  /* For numbers Xc ignores the descent to save space. */
  const int fontHeight = ascent;

  const QRect face(d, d, w - 2 * d, h - 2 * d);
  const int precision = effectivePrecision();
  /* The limits are drawn, and their widths used, only with a scale. */
  const QString upperText = segments > 0
      ? xcFloatText(effectiveHighLimit(), precision) : QString();
  const QString lowerText = segments > 0
      ? xcFloatText(effectiveLowLimit(), precision) : QString();
  /* Down and left bars put the lower limit where the upper one would be. */
  const QString &maxText = reversed ? lowerText : upperText;
  const QString &minText = reversed ? upperText : lowerText;
  const int maxValWidth = segments > 0
      ? metrics.horizontalAdvance(maxText) : 0;
  const int minValWidth = segments > 0
      ? metrics.horizontalAdvance(minText) : 0;
  int maxWidth = std::max(minValWidth, maxValWidth) + 2 * d;
  if (segments == 0) {
    maxWidth = face.width() - 2 * d;
  }

  QRect valueBox(0, h - 2 * d, 0, 0);
  if (valueVisible) {
    valueBox = QRect(w / 2 - maxWidth / 2,
        h - fontHeight - (vertical ? 3 * d : 2 * d + 2),
        maxWidth, fontHeight);
  }

  QPoint labelPos(face.x(), face.y());
  if (!label.isEmpty()) {
    labelPos = QPoint(w / 2 - metrics.horizontalAdvance(label) / 2,
        face.y() + ascent + 1);
  }

  QRect bar;
  if (vertical) {
    const int x = face.x()
        + (segments > 0 ? maxWidth + face.width() / 32 : 0) + 2 * d;
    const int y = labelPos.y() + descent + 2 * d;
    bar = QRect(x, y, std::max(0, face.width() - x - d),
        std::max(0, valueBox.y() - y
            - (valueVisible ? fontHeight - descent : 2 * d)));
  } else {
    const int x = face.x() + face.width() / 16 + d;
    const int y = labelPos.y()
        + (segments > 0 ? fontHeight / 2 + face.height() / 8 + 1 : 0)
        + 2 * d;
    bar = QRect(x, y, std::max(0, (9 * face.width()) / 10 - 2 * d),
        std::max(1, valueBox.y() - y - (valueVisible ? fontHeight : 0)
            - d));
  }

  const QColor background = effectiveBackground();
  drawXcRect3d(painter, rect(), d, true, background);

  /* Xc draws the label, scale, bar border and value box border clipped to
   * the face. */
  painter.save();
  painter.setClipRect(face);
  painter.setPen(Qt::black);
  if (!label.isEmpty()) {
    painter.drawText(labelPos, label);
  }
  if (segments > 0) {
    int x1 = bar.x();
    int y1 = bar.y() - d - face.height() / 32;
    int x2 = bar.x() + bar.width();
    int y2 = y1;
    if (vertical) {
      x1 = bar.x() - d - face.width() / 32;
      y1 = bar.y();
      x2 = x1;
      y2 = bar.y() + bar.height();
    }
    const int segLength = vertical ? face.width() / 16 : face.height() / 16;
    painter.drawLine(x1, y1, x2, y2);
    if (!vertical) {
      painter.drawLine(x1, y1 - segLength, x1, y1);
      painter.drawLine(x2, y2 - segLength, x2, y2);
    }
    const int spacing = (vertical ? bar.height() : bar.width())
        / (segments + 1);
    for (int j = 0; j < segments; ++j) {
      if (vertical) {
        const int y = y1 + (j + 1) * spacing;
        painter.drawLine(x1 - segLength, y, x1, y);
      } else {
        const int x = x1 + (j + 1) * spacing;
        painter.drawLine(x, y1 - segLength, x, y1);
      }
    }

    QPoint maxPos;
    QPoint minPos;
    if (vertical) {
      const int fontCenter = (ascent + descent) / 2 - descent;
      maxPos = QPoint(std::max(d, x2 - maxValWidth), y1 + fontCenter);
      minPos = QPoint(std::max(d, x2 - minValWidth), y2 + fontCenter);
    } else {
      const int textY = y1 - segLength - 1;
      maxPos = QPoint(std::min(face.width() + d - maxValWidth,
                          x2 - maxValWidth / 2),
          textY);
      minPos = QPoint(std::max(d, x1 - minValWidth / 2), textY);
    }
    painter.drawText(maxPos, maxText);
    painter.drawText(minPos, minText);
  }
  drawXcRect3d(painter, bar.adjusted(-d, -d, d, d), d, false, background);
  if (valueVisible) {
    drawXcRect3d(painter, valueBox.adjusted(-d, -d, d, d), d, false,
        background);
  }
  painter.restore();

  /* Draw_display: the bar background, then the bar to the value. */
  if (!bar.isEmpty()) {
    painter.fillRect(bar, barTrackColor());
  }
  /* A connected channel without a usable value has no bar to draw; the
   * sample value used in edit mode would read as the channel's. */
  if (!bar.isEmpty() && (!executeMode_ || hasRuntimeValue_)) {
    const int length = vertical ? bar.height() : bar.width();
    int dim = static_cast<int>(normalizedSampleValue() * length + 0.49);
    dim = std::clamp(dim, 0, length);
    const int mid = length / 2;
    const bool fromCenter = fillMode_ == BarFill::kFromCenter;
    /* Down and right bars grow from the top or left of the bar, up and
     * left bars from the bottom or right. */
    const bool fromStart = (direction_ == BarDirection::kDown
        || direction_ == BarDirection::kRight);
    int start = 0;
    if (fromStart) {
      start = fromCenter ? (dim > mid ? mid : dim) : 0;
    } else {
      start = fromCenter ? (dim > mid ? length - dim : mid) : length - dim;
    }
    const int extent = fromCenter ? std::abs(dim - mid) : dim;
    if (extent > 0) {
      const QRect fill = vertical
          ? QRect(bar.x(), bar.y() + start, bar.width(), extent)
          : QRect(bar.x() + start, bar.y(), extent, bar.height());
      painter.fillRect(fill, barFillColor());
    }
  }

  if (valueVisible) {
    painter.fillRect(valueBox, Qt::white);
    /* Before a channel's first value, currentValue() is a sample value
     * from the display's range, which must not read as the channel's. */
    const QString text = executeMode_ && !hasRuntimeValue_
        ? QStringLiteral("--") : xcFloatText(currentValue(), precision);
    painter.save();
    painter.setClipRect(valueBox);
    painter.setPen(Qt::black);
    painter.drawText(QPoint(valueBox.x() + valueBox.width() / 2
            - metrics.horizontalAdvance(text) / 2,
        valueBox.y() + (valueBox.height() - (ascent + descent)) / 2
            + ascent + 1),
        text);
    painter.restore();
  }
}

void BarMonitorElement::paintEvent(QPaintEvent *event)
{
  QWidget::paintEvent(event);

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, false);

  painter.fillRect(rect(), effectiveBackground());

  if (executeMode_ && !runtimeConnected_) {
    painter.fillRect(rect(), Qt::white);
    if (selected_) {
      paintSelectionOverlay(painter);
    }
    return;
  }

  /* The undecorated track covers the entire widget. Its opaque fill
   * would paint over the bevel, and it has no text to measure. */
  if (label_ == MeterLabel::kNoDecorations && barTrackColor().alpha() == 255) {
    paintFill(painter, QRectF(rect()));
    if (selected_) {
      paintSelectionOverlay(painter);
    }
    return;
  }

  const QFont labelFont = medmIndicatorFont(height());
  painter.setFont(labelFont);
  const QFontMetricsF metrics(labelFont);

  if (label_ != MeterLabel::kNoDecorations) {
    paintXcBar(painter, QFontMetrics(labelFont));
    if (selected_) {
      paintSelectionOverlay(painter);
    }
    return;
  }

  // Paint 2-pixel raised bevel around outer edge (matching MEDM appearance)
  const QColor bg = effectiveBackground();
  QRect bevelOuter = rect().adjusted(0, 0, -1, -1);
  painter.setPen(QPen(bg.lighter(135), 1));
  painter.drawLine(bevelOuter.topLeft(), bevelOuter.topRight());
  painter.drawLine(bevelOuter.topLeft(), bevelOuter.bottomLeft());
  painter.setPen(QPen(bg.darker(145), 1));
  painter.drawLine(bevelOuter.bottomLeft(), bevelOuter.bottomRight());
  painter.drawLine(bevelOuter.topRight(), bevelOuter.bottomRight());

  QRect bevelInner = bevelOuter.adjusted(1, 1, -1, -1);
  painter.setPen(QPen(bg.lighter(150), 1));
  painter.drawLine(bevelInner.topLeft(), bevelInner.topRight());
  painter.drawLine(bevelInner.topLeft(), bevelInner.bottomLeft());
  painter.setPen(QPen(bg.darker(170), 1));
  painter.drawLine(bevelInner.bottomLeft(), bevelInner.bottomRight());
  painter.drawLine(bevelInner.topRight(), bevelInner.bottomRight());

  const qreal padding = (label_ == MeterLabel::kNoDecorations) 
      ? 0.0 
      : (kLayoutPadding + kBevelWidth);
  const QRectF contentRect = rect().adjusted(padding, padding, -padding, -padding);
  if (!contentRect.isValid() || contentRect.isEmpty()) {
    if (selected_) {
      paintSelectionOverlay(painter);
    }
    return;
  }

  const Layout layout = calculateLayout(contentRect, metrics);
  if (!layout.trackRect.isValid() || layout.trackRect.isEmpty()) {
    if (selected_) {
      paintSelectionOverlay(painter);
    }
    return;
  }

  paintTrack(painter, layout.trackRect);
  paintFill(painter, layout.trackRect);
  if (layout.showAxis) {
    paintAxis(painter, layout);
  }
  paintLabels(painter, layout);

  if (selected_) {
    paintSelectionOverlay(painter);
  }
}

BarMonitorElement::Layout BarMonitorElement::calculateLayout(
    const QRectF &bounds, const QFontMetricsF &metrics) const
{
  Layout layout;
  layout.vertical = (direction_ == BarDirection::kUp
      || direction_ == BarDirection::kDown);

  if (!bounds.isValid() || bounds.isEmpty()) {
    return layout;
  }

  layout.lineHeight = std::max<qreal>(metrics.height(), 8.0);
  const qreal spacing = std::max<qreal>(layout.lineHeight * 0.25, kAxisSpacing);

  layout.showAxis = (label_ == MeterLabel::kOutline
      || label_ == MeterLabel::kLimits || label_ == MeterLabel::kChannel);
  layout.showLimits = (label_ == MeterLabel::kOutline
      || label_ == MeterLabel::kLimits || label_ == MeterLabel::kChannel);
  layout.showReadback = (label_ == MeterLabel::kLimits
      || label_ == MeterLabel::kChannel);
  layout.channelText = (label_ == MeterLabel::kChannel)
      ? channel_.trimmed() : QString();
  layout.showChannel = !layout.channelText.isEmpty();

  if (layout.showLimits) {
    layout.lowLabel = axisLabelText(effectiveLowLimit());
    layout.highLabel = axisLabelText(effectiveHighLimit());
  }

  if (layout.showReadback) {
    layout.readbackText = formattedSampleValue();
  }

  const qreal minTrackExtent = (label_ == MeterLabel::kNoDecorations)
      ? kMinimumTrackExtentNoDecorations : kMinimumTrackExtent;

  qreal left = bounds.left();
  qreal right = bounds.right();
  qreal top = bounds.top();
  qreal bottom = bounds.bottom();
  qreal readbackTop = bottom;

  if (layout.vertical) {
    if (layout.showChannel) {
      layout.channelRect = QRectF(left, top, bounds.width(), layout.lineHeight);
      top += layout.lineHeight + spacing;
    }

    // When showing limits (Outline or Limits mode), reserve space for upper limit text
    // The text is centered at the top position, so it extends lineHeight*0.5 above
    if (layout.showLimits && !layout.showChannel) {
      top += layout.lineHeight * 0.5;
    }

    if (layout.showReadback) {
      readbackTop = bottom - layout.lineHeight;
      // Reserve space for readback plus half line height for lower limit text to sit above
      bottom = readbackTop - spacing - (layout.lineHeight * 0.5);
    } else if (layout.showLimits) {
      // When showing limits without readback (Outline mode), reserve space for lower limit text
      // The text is centered at the bottom position, so it extends lineHeight*0.5 below
      bottom -= layout.lineHeight * 0.5;
    }

    if (bottom - top < minTrackExtent) {
      layout.trackRect = QRectF();
      layout.axisRect = QRectF();
      return layout;
    }

    if (layout.showAxis) {
      qreal axisWidth = kMinimumAxisExtent;
      if (layout.showLimits) {
        const qreal lowWidth = metrics.horizontalAdvance(layout.lowLabel);
        const qreal highWidth = metrics.horizontalAdvance(layout.highLabel);
        axisWidth = std::max(axisWidth, lowWidth + 6.0);
        axisWidth = std::max(axisWidth, highWidth + 6.0);
      }
      const qreal available = bounds.width() - spacing - minTrackExtent;
      axisWidth = std::min(axisWidth, std::max<qreal>(available, kMinimumAxisExtent));
      if (axisWidth < kMinimumAxisExtent || axisWidth >= bounds.width()) {
        layout.showAxis = false;
        layout.axisRect = QRectF();
      } else {
        layout.axisRect = QRectF(left, top, axisWidth, bottom - top);
        left = layout.axisRect.right() + spacing;
      }
    }

    const qreal trackWidth = right - left;
    if (trackWidth < minTrackExtent) {
      layout.trackRect = QRectF();
      layout.axisRect = QRectF();
      return layout;
    }
    
    // For vertical bars, extend track to the left by tick length since we removed tick marks
    qreal trackLeft = left;
    qreal trackWidthAdjusted = trackWidth;
    if (layout.showAxis) {
      const qreal tickLength = std::max<qreal>(3.0,
          std::min<qreal>(kAxisTickLength, layout.axisRect.width() * 0.6));
      trackLeft = left - tickLength;
      trackWidthAdjusted = trackWidth + tickLength;
    }
    
    layout.trackRect = QRectF(trackLeft, top, trackWidthAdjusted, bottom - top);

    if (layout.showReadback) {
      // Center readback text across entire widget width
      layout.readbackRect = QRectF(bounds.left(), readbackTop,
          bounds.width(), layout.lineHeight);
    }
  } else {
    if (layout.showChannel) {
      layout.channelRect = QRectF(left, top, bounds.width(), layout.lineHeight);
      top += layout.lineHeight + spacing;
    }

    if (layout.showReadback) {
      readbackTop = bottom - layout.lineHeight;
      bottom = readbackTop - spacing;
    }

    if (bottom - top < minTrackExtent) {
      layout.trackRect = QRectF();
      layout.axisRect = QRectF();
      return layout;
    }

    if (layout.showAxis) {
      qreal axisHeight = std::max(layout.lineHeight + 4.0, kMinimumAxisExtent);
      const qreal available = (bottom - top) - minTrackExtent;
      axisHeight = std::min(axisHeight, std::max<qreal>(available, kMinimumAxisExtent));
      if (axisHeight < kMinimumAxisExtent || axisHeight >= (bottom - top)) {
        layout.showAxis = false;
        layout.axisRect = QRectF();
      } else {
        layout.axisRect = QRectF(left, top, bounds.width(), axisHeight);
        top += axisHeight + spacing;
      }
    }

    const qreal trackHeight = bottom - top;
    if (trackHeight < minTrackExtent) {
      layout.trackRect = QRectF();
      layout.axisRect = QRectF();
      return layout;
    }
    layout.trackRect = QRectF(left, top, bounds.width(), trackHeight);

    if (layout.showReadback) {
      // Center readback text across entire widget width
      layout.readbackRect = QRectF(bounds.left(), readbackTop,
          bounds.width(), layout.lineHeight);
    }
  }

  return layout;
}

void BarMonitorElement::paintTrack(QPainter &painter,
    const QRectF &trackRect) const
{
  if (!trackRect.isValid() || trackRect.isEmpty()) {
    return;
  }

  painter.save();
  painter.setPen(Qt::NoPen);
  painter.setBrush(barTrackColor());
  painter.drawRect(trackRect);

  if (label_ != MeterLabel::kNoDecorations) {
    // Paint 2-pixel sunken bevel around track using absolute colors for visibility on dark backgrounds
    QRectF bevelOuter = trackRect.adjusted(0.5, 0.5, -0.5, -0.5);
    
    // Outer bevel - dark on top/left for sunken effect
    painter.setPen(QPen(QColor(0, 0, 0, 180), 1));  // Semi-transparent black
    painter.drawLine(bevelOuter.topLeft(), bevelOuter.topRight());
    painter.drawLine(bevelOuter.topLeft(), bevelOuter.bottomLeft());
    painter.setPen(QPen(QColor(255, 255, 255, 120), 1));  // Semi-transparent white
    painter.drawLine(bevelOuter.bottomLeft(), bevelOuter.bottomRight());
    painter.drawLine(bevelOuter.topRight(), bevelOuter.bottomRight());
    
    // Inner bevel - slightly less contrast
    QRectF bevelInner = bevelOuter.adjusted(1.0, 1.0, -1.0, -1.0);
    painter.setPen(QPen(QColor(0, 0, 0, 120), 1));  // Lighter black
    painter.drawLine(bevelInner.topLeft(), bevelInner.topRight());
    painter.drawLine(bevelInner.topLeft(), bevelInner.bottomLeft());
    painter.setPen(QPen(QColor(255, 255, 255, 80), 1));  // More transparent white
    painter.drawLine(bevelInner.bottomLeft(), bevelInner.bottomRight());
    painter.drawLine(bevelInner.topRight(), bevelInner.bottomRight());
  }
  painter.restore();
}

void BarMonitorElement::paintFill(QPainter &painter,
    const QRectF &trackRect) const
{
  if (!trackRect.isValid() || trackRect.isEmpty()) {
    return;
  }
  /* A connected channel without a usable value has no bar to draw. */
  if (executeMode_ && !hasRuntimeValue_) {
    return;
  }

  const double normalized = std::clamp(normalizedSampleValue(), 0.0, 1.0);
  QRectF fillRect;

  if (direction_ == BarDirection::kUp || direction_ == BarDirection::kDown) {
    const double length = trackRect.height();
    if (length <= 0.0) {
      return;
    }
    const double d = std::clamp(normalized * length, 0.0, length);
    const double mid = length / 2.0;
    if (fillMode_ == BarFill::kFromCenter) {
      if (direction_ == BarDirection::kUp) {
        if (d >= mid) {
          const double height = d - mid;
          const double top = trackRect.bottom() - d;
          fillRect = QRectF(trackRect.left(), top,
              trackRect.width(), height);
        } else {
          const double height = mid - d;
          const double top = trackRect.bottom() - mid;
          fillRect = QRectF(trackRect.left(), top,
              trackRect.width(), height);
        }
      } else { // Down
        if (d >= mid) {
          const double height = d - mid;
          const double top = trackRect.top() + mid;
          fillRect = QRectF(trackRect.left(), top,
              trackRect.width(), height);
        } else {
          const double height = mid - d;
          const double top = trackRect.top() + d;
          fillRect = QRectF(trackRect.left(), top,
              trackRect.width(), height);
        }
      }
    } else {
      const double height = d;
      if (direction_ == BarDirection::kUp) {
        const double top = trackRect.bottom() - height;
        fillRect = QRectF(trackRect.left(), top,
            trackRect.width(), height);
      } else { // Down
        fillRect = QRectF(trackRect.left(), trackRect.top(),
            trackRect.width(), height);
      }
    }
  } else {
    const double length = trackRect.width();
    if (length <= 0.0) {
      return;
    }
    const double d = std::clamp(normalized * length, 0.0, length);
    const double mid = length / 2.0;
    if (fillMode_ == BarFill::kFromCenter) {
      if (direction_ == BarDirection::kRight) {
        if (d >= mid) {
          const double width = d - mid;
          const double left = trackRect.left() + mid;
          fillRect = QRectF(left, trackRect.top(),
              width, trackRect.height());
        } else {
          const double width = mid - d;
          const double left = trackRect.left() + d;
          fillRect = QRectF(left, trackRect.top(),
              width, trackRect.height());
        }
      } else { // Left
        if (d >= mid) {
          const double width = d - mid;
          const double left = trackRect.right() - d;
          fillRect = QRectF(left, trackRect.top(),
              width, trackRect.height());
        } else {
          const double width = mid - d;
          const double left = trackRect.left() + mid;
          fillRect = QRectF(left, trackRect.top(),
              width, trackRect.height());
        }
      }
    } else {
      const double width = d;
      if (direction_ == BarDirection::kRight) {
        fillRect = QRectF(trackRect.left(), trackRect.top(),
            width, trackRect.height());
      } else { // Left
        const double left = trackRect.right() - width;
        fillRect = QRectF(left, trackRect.top(),
            width, trackRect.height());
      }
    }
  }

  fillRect = fillRect.intersected(trackRect);
  if (!fillRect.isValid() || fillRect.isEmpty()) {
    return;
  }

  // Inset fill by 2 pixels to avoid overlapping the track's sunken bevel
  const qreal bevelInset = (label_ != MeterLabel::kNoDecorations) ? 2.0 : 0.0;
  if (bevelInset > 0.0) {
    /* Keep thin "from center" fills visible.
     * For values close to midpoint, the fill can be only a few pixels wide.
     * Applying a fixed 2 px inset on both sides can collapse it to 0 px. */
    const qreal horizontalInset = (fillRect.width() > (2.0 * bevelInset + 1.0))
        ? bevelInset : 0.0;
    const qreal verticalInset = (fillRect.height() > (2.0 * bevelInset + 1.0))
        ? bevelInset : 0.0;
    fillRect = fillRect.adjusted(horizontalInset, verticalInset,
        -horizontalInset, -verticalInset);
  }
  
  if (!fillRect.isValid() || fillRect.isEmpty()) {
    return;
  }

  painter.save();
  painter.setPen(Qt::NoPen);
  painter.setBrush(barFillColor());
  painter.drawRect(fillRect);

  if (label_ != MeterLabel::kNoDecorations) {
    // Add sunken bevel around the fill
    const QColor fillColor = barFillColor();
    const bool isFull = (normalized >= 0.999); // Consider 99.9% as "full" to handle floating point
    
    // Determine which edges to draw based on direction and fill amount
    bool drawTop = false, drawBottom = false, drawLeft = false, drawRight = false;
    
    if (direction_ == BarDirection::kUp) {
      drawTop = true;
      drawLeft = true;
      drawRight = true;
      drawBottom = isFull; // Only draw bottom if completely filled
    } else if (direction_ == BarDirection::kDown) {
      drawBottom = true;
      drawLeft = true;
      drawRight = true;
      drawTop = isFull;
    } else if (direction_ == BarDirection::kRight) {
      drawTop = true;
      drawBottom = true;
      drawRight = true;
      drawLeft = isFull;
    } else { // Left
      drawTop = true;
      drawBottom = true;
      drawLeft = true;
      drawRight = isFull;
    }
    
    QRectF bevelRect = fillRect.adjusted(0.5, 0.5, -0.5, -0.5);
    
    // Draw sunken bevel (darker on top/left, lighter on bottom/right)
    if (drawTop) {
      painter.setPen(QPen(fillColor.darker(160), 1));
      painter.drawLine(bevelRect.topLeft(), bevelRect.topRight());
    }
    if (drawLeft) {
      painter.setPen(QPen(fillColor.darker(160), 1));
      painter.drawLine(bevelRect.topLeft(), bevelRect.bottomLeft());
    }
    if (drawBottom) {
      painter.setPen(QPen(fillColor.lighter(140), 1));
      painter.drawLine(bevelRect.bottomLeft(), bevelRect.bottomRight());
    }
    if (drawRight) {
      painter.setPen(QPen(fillColor.lighter(140), 1));
      painter.drawLine(bevelRect.topRight(), bevelRect.bottomRight());
    }
  }
  painter.restore();
}

void BarMonitorElement::paintAxis(QPainter &painter, const Layout &layout) const
{
  if (!layout.showAxis || !layout.axisRect.isValid() || layout.axisRect.isEmpty()) {
    return;
  }

  painter.save();
  const QColor axisColor = useLightOverlayText(effectiveBackground())
      ? QColor(Qt::white) : QColor(Qt::black);
  QPen axisPen(axisColor);
  axisPen.setWidth(1);
  painter.setPen(axisPen);
  painter.setBrush(Qt::NoBrush);

  const QFontMetricsF metrics(painter.font());

  if (layout.vertical) {
    const qreal axisX = layout.axisRect.right();
    const qreal axisHeight = layout.axisRect.height();
    const qreal tickLength = std::max<qreal>(3.0,
        std::min<qreal>(kAxisTickLength, layout.axisRect.width() * 0.6));

    // Shift axis line left by tickLength to align with tick marks
    const qreal axisLineX = axisX - tickLength;
    painter.drawLine(QPointF(axisLineX, layout.axisRect.top()),
        QPointF(axisLineX, layout.axisRect.bottom()));

    auto positionForNormalized = [&](double normalized) {
      if (direction_ == BarDirection::kUp) {
        return layout.axisRect.bottom() - normalized * axisHeight;
      }
      return layout.axisRect.top() + normalized * axisHeight;
    };

    for (int i = 0; i <= kAxisTickCount; ++i) {
      // Skip top and bottom tick marks for vertical bars
      if (i == 0 || i == kAxisTickCount) {
        continue;
      }
      const double normalized = static_cast<double>(i) / kAxisTickCount;
      const qreal y = positionForNormalized(normalized);
      // Shift tick marks left by tickLength to align with widened track
      painter.drawLine(QPointF(axisX - tickLength * 2.0, y), 
          QPointF(axisX - tickLength, y));
    }

    if (layout.showLimits) {
      const qreal textRight = axisX - tickLength - 2.0;
      const qreal available = std::max<qreal>(textRight - layout.axisRect.left(), 1.0);

      if (!layout.lowLabel.isEmpty()) {
        const qreal yLow = positionForNormalized(0.0);
        QRectF lowRect(layout.axisRect.left(),
            yLow - layout.lineHeight * 0.5, available, layout.lineHeight);
        painter.drawText(lowRect, Qt::AlignRight | Qt::AlignVCenter,
            layout.lowLabel);
      }

      if (!layout.highLabel.isEmpty()) {
        const qreal yHigh = positionForNormalized(1.0);
        QRectF highRect(layout.axisRect.left(),
            yHigh - layout.lineHeight * 0.5, available, layout.lineHeight);
        painter.drawText(highRect, Qt::AlignRight | Qt::AlignVCenter,
            layout.highLabel);
      }
    }
  } else {
    const qreal axisY = layout.axisRect.bottom();
    const qreal axisWidth = layout.axisRect.width();
    const qreal tickLength = std::max<qreal>(3.0,
        std::min<qreal>(kAxisTickLength, layout.axisRect.height() * 0.6));

    painter.drawLine(QPointF(layout.axisRect.left(), axisY),
        QPointF(layout.axisRect.right(), axisY));

    auto positionForNormalized = [&](double normalized) {
      if (direction_ == BarDirection::kRight) {
        return layout.axisRect.left() + normalized * axisWidth;
      }
      return layout.axisRect.right() - normalized * axisWidth;
    };

    for (int i = 0; i <= kAxisTickCount; ++i) {
      const double normalized = static_cast<double>(i) / kAxisTickCount;
      const qreal x = positionForNormalized(normalized);
      painter.drawLine(QPointF(x, axisY), QPointF(x, axisY - tickLength));
    }

    if (layout.showLimits) {
      const qreal textHeight = std::max<qreal>(layout.axisRect.height() - tickLength - 2.0,
          metrics.height());
      const qreal textTop = axisY - tickLength - textHeight;

      if (!layout.lowLabel.isEmpty()) {
        const qreal width = metrics.horizontalAdvance(layout.lowLabel) + 6.0;
        QRectF lowRect((direction_ == BarDirection::kRight)
                ? layout.axisRect.left()
                : layout.axisRect.right() - width,
            textTop, width, textHeight);
        Qt::Alignment align = (direction_ == BarDirection::kRight)
            ? Qt::AlignLeft : Qt::AlignRight;
        painter.drawText(lowRect, align | Qt::AlignVCenter, layout.lowLabel);
      }

      if (!layout.highLabel.isEmpty()) {
        const qreal width = metrics.horizontalAdvance(layout.highLabel) + 6.0;
        QRectF highRect((direction_ == BarDirection::kRight)
                ? layout.axisRect.right() - width
                : layout.axisRect.left(),
            textTop, width, textHeight);
        Qt::Alignment align = (direction_ == BarDirection::kRight)
            ? Qt::AlignRight : Qt::AlignLeft;
        painter.drawText(highRect, align | Qt::AlignVCenter, layout.highLabel);
      }
    }
  }

  painter.restore();
}

void BarMonitorElement::paintLabels(QPainter &painter, const Layout &layout) const
{
  if (label_ == MeterLabel::kNone || label_ == MeterLabel::kNoDecorations) {
    return;
  }

  painter.save();
  const QColor overlayTextColor = useLightOverlayText(effectiveBackground())
      ? QColor(Qt::white) : QColor(Qt::black);
  painter.setPen(Qt::black);
  painter.setBrush(Qt::NoBrush);

  if (label_ == MeterLabel::kOutline && layout.trackRect.isValid()
      && !layout.trackRect.isEmpty()) {
    QPen pen(Qt::black);
    pen.setStyle(Qt::DotLine);
    pen.setWidth(1);
    painter.setPen(pen);
    painter.drawRect(layout.trackRect.adjusted(3.0, 3.0, -3.0, -3.0));
  }

  if (layout.showChannel && layout.channelRect.isValid()
      && !layout.channelRect.isEmpty()) {
    painter.setPen(overlayTextColor);
    painter.drawText(layout.channelRect.adjusted(2.0, 0.0, -2.0, 0.0),
        Qt::AlignHCenter | Qt::AlignVCenter, layout.channelText);
  }

  if (layout.showReadback && layout.readbackRect.isValid()
      && !layout.readbackRect.isEmpty()) {
    // Calculate tight bounding box for readback text
    QFontMetricsF fm(painter.font());
    const qreal textWidth = fm.boundingRect(layout.readbackText).width();
    const qreal padding = 4.0;  // 2 pixels on each side
    const qreal bgWidth = textWidth + padding;
    
    // Center the white background around the text
    const qreal centerX = layout.readbackRect.center().x();
    const qreal bgLeft = centerX - bgWidth * 0.5;
    QRectF bgRect(bgLeft, layout.readbackRect.top(), 
        bgWidth, layout.readbackRect.height());
    
    // Paint white background for readback text
    painter.fillRect(bgRect, Qt::white);
    painter.setPen(Qt::black);
    painter.drawText(layout.readbackRect.adjusted(2.0, 0.0, -2.0, 0.0),
        Qt::AlignHCenter | Qt::AlignVCenter, layout.readbackText);
  }

  painter.restore();
}

QColor BarMonitorElement::effectiveForeground() const
{
  if (executeMode_) {
    if (colorMode_ == TextColorMode::kAlarm) {
      if (!runtimeConnected_) {
        return QColor(204, 204, 204);
      }
      return MedmColors::alarmColorForSeverity(runtimeSeverity_);
    }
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

QColor BarMonitorElement::effectiveBackground() const
{
  if (executeMode_ && !runtimeConnected_) {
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

QColor BarMonitorElement::barTrackColor() const
{
  QColor color = effectiveBackground();
  if (!color.isValid()) {
    color = QColor(Qt::white);
  }
  return color;
}

QColor BarMonitorElement::barFillColor() const
{
  QColor color = effectiveForeground();
  if (!color.isValid()) {
    color = QColor(Qt::black);
  }
  return color;
}

double BarMonitorElement::normalizedSampleValue() const
{
  const double low = effectiveLowLimit();
  const double high = effectiveHighLimit();
  const double value = sampleValue();
  if (!std::isfinite(low) || !std::isfinite(high) || !std::isfinite(value)) {
    return std::clamp(kSampleNormalizedValue, 0.0, 1.0);
  }
  const double span = high - low;
  if (std::abs(span) < 1e-12) {
    return 0.0;
  }
  double normalized = (value - low) / span;
  return std::clamp(normalized, 0.0, 1.0);
}

double BarMonitorElement::sampleValue() const
{
  return clampToLimits(currentValue());
}

QString BarMonitorElement::formattedSampleValue() const
{
  if (executeMode_) {
    if (!runtimeConnected_ || !hasRuntimeValue_) {
      return QStringLiteral("--");
    }
  }
  return formatValue(currentValue());
}

double BarMonitorElement::effectiveLowLimit() const
{
  if (executeMode_ && limits_.lowSource == PvLimitSource::kChannel
      && runtimeLimitsValid_) {
    return runtimeLow_;
  }
  return limits_.lowDefault;
}

double BarMonitorElement::effectiveHighLimit() const
{
  if (executeMode_ && limits_.highSource == PvLimitSource::kChannel
      && runtimeLimitsValid_) {
    return runtimeHigh_;
  }
  return limits_.highDefault;
}

int BarMonitorElement::effectivePrecision() const
{
  if (executeMode_ && limits_.precisionSource == PvLimitSource::kChannel
      && runtimePrecision_ >= 0) {
    return std::clamp(runtimePrecision_, 0, 17);
  }
  return std::clamp(limits_.precisionDefault, 0, 17);
}

double BarMonitorElement::currentValue() const
{
  if (executeMode_ && runtimeConnected_ && hasRuntimeValue_) {
    return runtimeValue_;
  }
  return defaultSampleValue();
}

double BarMonitorElement::defaultSampleValue() const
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
  const double normalized = std::clamp(kSampleNormalizedValue, 0.0, 1.0);
  return low + span * normalized;
}

double BarMonitorElement::clampToLimits(double value) const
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

QString BarMonitorElement::formatValue(double value, char format, int precision) const
{
  if (!std::isfinite(value)) {
    return QStringLiteral("--");
  }
  int digits = precision;
  if (digits < 0) {
    digits = effectivePrecision();
  } else {
    digits = std::clamp(digits, 0, 17);
  }
  return QString::number(value, format, digits);
}

QString BarMonitorElement::axisLabelText(double value) const
{
  return formatValue(value, 'f', -1);
}

double BarMonitorElement::valueEpsilon() const
{
  double span = effectiveHighLimit() - effectiveLowLimit();
  if (!std::isfinite(span)) {
    span = 1.0;
  }
  span = std::abs(span);
  double epsilon = span * 1e-6;
  if (!std::isfinite(epsilon) || epsilon <= 0.0) {
    epsilon = 1e-9;
  }
  return epsilon;
}

void BarMonitorElement::paintSelectionOverlay(QPainter &painter) const
{
  QPen pen(Qt::black);
  pen.setStyle(Qt::DashLine);
  pen.setWidth(1);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(rect().adjusted(0, 0, -1, -1));
}
