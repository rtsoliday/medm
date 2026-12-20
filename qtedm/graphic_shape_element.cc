#include "graphic_shape_element.h"

#include <algorithm>

#include <QApplication>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QVariant>

#include "medm_colors.h"
#include "pv_name_utils.h"
#include "update_coordinator.h"

GraphicShapeElement::GraphicShapeElement(QWidget *parent)
  : QWidget(parent)
{
  designModeVisible_ = QWidget::isVisible();
}

void GraphicShapeElement::setSelected(bool selected)
{
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  update();
}

bool GraphicShapeElement::isSelected() const
{
  return selected_;
}

QColor GraphicShapeElement::color() const
{
  return color_;
}

void GraphicShapeElement::setForegroundColor(const QColor &color)
{
  QColor effective = color.isValid() ? color : defaultForegroundColor();
  if (color_ == effective) {
    return;
  }
  color_ = effective;
  update();
}

TextColorMode GraphicShapeElement::colorMode() const
{
  return colorMode_;
}

void GraphicShapeElement::setColorMode(TextColorMode mode)
{
  colorMode_ = mode;
}

TextVisibilityMode GraphicShapeElement::visibilityMode() const
{
  return visibilityMode_;
}

void GraphicShapeElement::setVisibilityMode(TextVisibilityMode mode)
{
  visibilityMode_ = mode;
}

QString GraphicShapeElement::visibilityCalc() const
{
  return visibilityCalc_;
}

void GraphicShapeElement::setVisibilityCalc(const QString &calc)
{
  if (visibilityCalc_ == calc) {
    return;
  }
  visibilityCalc_ = calc;
}

QString GraphicShapeElement::channel(int index) const
{
  if (index < 0 || index >= static_cast<int>(channels_.size())) {
    return QString();
  }
  return channels_[index];
}

void GraphicShapeElement::setChannel(int index, const QString &value)
{
  if (index < 0 || index >= static_cast<int>(channels_.size())) {
    return;
  }
  const QString normalized = PvNameUtils::normalizePvName(value);
  if (channels_[index] == normalized) {
    return;
  }
  channels_[index] = normalized;
}

void GraphicShapeElement::setExecuteMode(bool execute)
{
  if (executeMode_ == execute) {
    return;
  }

  if (execute) {
    designModeVisible_ = QWidget::isVisible();
  }

  executeMode_ = execute;
  runtimeConnected_ = false;
  runtimeVisible_ = true;
  runtimeSeverity_ = 0;
  onRuntimeStateReset();
  updateExecuteState();
}

bool GraphicShapeElement::isExecuteMode() const
{
  return executeMode_;
}

void GraphicShapeElement::setRuntimeConnected(bool connected)
{
  if (runtimeConnected_ == connected) {
    return;
  }
  runtimeConnected_ = connected;
  onRuntimeConnectedChanged();
  if (executeMode_) {
    updateExecuteState();
  }
}

void GraphicShapeElement::setRuntimeVisible(bool visible)
{
  if (runtimeVisible_ == visible) {
    return;
  }
  runtimeVisible_ = visible;
  onRuntimeVisibilityChanged();
  if (executeMode_ && paintOnlyVisibility_) {
    UpdateCoordinator::instance().requestParentUpdate(this, true);
    return;
  }
  applyRuntimeVisibility();
}

void GraphicShapeElement::setRuntimeSeverity(short severity)
{
  const short normalized = normalizeRuntimeSeverity(severity);
  if (runtimeSeverity_ == normalized) {
    return;
  }
  runtimeSeverity_ = normalized;
  onRuntimeSeverityChanged();
}

void GraphicShapeElement::setVisible(bool visible)
{
  if (!executeMode_) {
    designModeVisible_ = visible;
    QWidget::setVisible(visible);
    return;
  }
  /* A composite showing its children must not show one that its own
   * dynamic attribute hides. */
  QWidget::setVisible(visible && designModeVisible_
      && (runtimeVisible_ || paintOnlyVisibility_));
}

/* MEDM's graphics GC uses butt caps and the X default dash list of 4 pixels
 * on and 4 off, whatever the line width. Qt's DashLine scales its dashes
 * with the width, and its square caps extend each dash, and each end of a
 * wide line, by half the width. A solid line one pixel wide or thinner
 * keeps Qt's caps, which draw its last pixel as X does. */
QPen GraphicShapeElement::medmLinePen(const QColor &color, int width,
    RectangleLineStyle style)
{
  QPen pen(color);
  pen.setWidth(width);
  if (style == RectangleLineStyle::kDash) {
    const qreal unit = std::max(1, width);
    pen.setDashPattern({4.0 / unit, 4.0 / unit});
    pen.setCapStyle(Qt::FlatCap);
  } else if (width > 1) {
    pen.setCapStyle(Qt::FlatCap);
  }
  return pen;
}

QColor GraphicShapeElement::defaultForegroundColor() const
{
  if (const QWidget *parent = parentWidget()) {
    return parent->palette().color(QPalette::WindowText);
  }
  if (qApp) {
    return qApp->palette().color(QPalette::WindowText);
  }
  return QColor(Qt::black);
}

QColor GraphicShapeElement::effectiveForegroundColor() const
{
  const QColor baseColor = color_.isValid()
      ? color_
      : defaultForegroundColor();
  if (!executeMode_) {
    return baseColor;
  }

  /* MEDM draws a graphic whose color and visibility are both static as a
   * static graphic (isStaticDynamic), even while its channel is
   * disconnected. */
  if (!runtimeConnected_ && (colorMode_ != TextColorMode::kStatic
          || visibilityMode_ != TextVisibilityMode::kStatic)) {
    return QColor(255, 255, 255);
  }

  switch (colorMode_) {
  case TextColorMode::kAlarm:
    return MedmColors::alarmColorForSeverity(runtimeSeverity_);
  case TextColorMode::kDiscrete:
  case TextColorMode::kStatic:
  default:
    return baseColor;
  }
}

void GraphicShapeElement::applyRuntimeVisibility()
{
  const bool visible = executeMode_
      ? (designModeVisible_ && (runtimeVisible_ || paintOnlyVisibility_))
      : designModeVisible_;
  if (isHidden() == visible) {
    QWidget::setVisible(visible);
  }
}

void GraphicShapeElement::updateExecuteState()
{
  applyRuntimeVisibility();
  onExecuteStateApplied();
}

void GraphicShapeElement::updateCosmeticOutlinePadding(
    bool wasCosmetic, bool isCosmetic)
{
  if (wasCosmetic == isCosmetic
      || !property("_adlOriginalGeometry").isValid()) {
    return;
  }
  const int delta = isCosmetic ? 1 : -1;
  QWidget::resize(std::max(1, width() + delta),
      std::max(1, height() + delta));
}

void GraphicShapeElement::drawSelectionOutline(QPainter &painter,
    const QRect &rect) const
{
  QPen pen(Qt::black);
  pen.setStyle(Qt::DashLine);
  pen.setWidth(1);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(rect);
}

void GraphicShapeElement::onExecuteStateApplied()
{
  /* Coalesce connection and visibility repaints on the opaque ancestor so a
   * mass disconnect/reconnect does not trigger O(N^2) sibling walks. */
  if (executeMode_) {
    UpdateCoordinator::instance().requestParentUpdate(this, true);
  } else {
    update();
  }
}

void GraphicShapeElement::onRuntimeSeverityChanged()
{
  if (executeMode_ && colorMode_ == TextColorMode::kAlarm) {
    UpdateCoordinator::instance().requestParentUpdate(this, true);
  }
}

short GraphicShapeElement::normalizeRuntimeSeverity(short severity) const
{
  if (severity < 0) {
    return 0;
  }
  return std::min<short>(severity, 3);
}
