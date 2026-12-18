#include "line_element.h"

#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPolygon>

LineElement::LineElement(QWidget *parent)
  : GraphicShapeElement(parent)
{
  setAutoFillBackground(false);
  setAttribute(Qt::WA_TransparentForMouseEvents);
  setAttribute(Qt::WA_NoSystemBackground, true);
  setForegroundColor(defaultForegroundColor());
  setLineStyle(RectangleLineStyle::kSolid);
  setLineWidth(1);
  setColorMode(TextColorMode::kStatic);
  setVisibilityMode(TextVisibilityMode::kStatic);
  update();
}

RectangleLineStyle LineElement::lineStyle() const
{
  return lineStyle_;
}

void LineElement::setLineStyle(RectangleLineStyle style)
{
  if (lineStyle_ == style) {
    return;
  }
  lineStyle_ = style;
  update();
}

int LineElement::lineWidth() const
{
  return lineWidth_;
}

void LineElement::setLineWidth(int width)
{
  const int clamped = std::max(1, width);
  if (lineWidth_ == clamped) {
    return;
  }
  const QVector<QPoint> points = hasEndpoints_
      ? absolutePoints() : QVector<QPoint>();
  lineWidth_ = clamped;
  if (!points.isEmpty()) {
    setAbsolutePoints(points);
  } else {
    update();
  }
}

void LineElement::setLocalEndpoints(const QPoint &start, const QPoint &end)
{
  hasEndpoints_ = true;
  const QSize currentSize = size();
  if (currentSize.isEmpty()) {
    startRatio_ = QPointF(0.0, 0.0);
    endRatio_ = QPointF(1.0, 1.0);
    update();
    return;
  }

  const QPoint clampedStart = clampToSize(start, currentSize);
  const QPoint clampedEnd = clampToSize(end, currentSize);

  startRatio_ = ratioForPoint(clampedStart, currentSize);
  endRatio_ = ratioForPoint(clampedEnd, currentSize);
  update();
}

void LineElement::setAbsolutePoints(const QVector<QPoint> &points)
{
  if (points.size() != 2) {
    return;
  }
  const int halfWidth = lineWidth_ / 2;
  const QRect bounds = QPolygon(points).boundingRect().adjusted(
      -halfWidth, -halfWidth, halfWidth, halfWidth);
  QWidget::setGeometry(bounds);
  setLocalEndpoints(points.first() - bounds.topLeft(),
      points.last() - bounds.topLeft());
}

QVector<QPoint> LineElement::absolutePoints() const
{
  QVector<QPoint> points;
  points.reserve(2);
  const QPoint topLeft = geometry().topLeft();
  points.append(topLeft + pointFromRatio(startRatio_));
  points.append(topLeft + pointFromRatio(endRatio_));
  return points;
}

void LineElement::paintEvent(QPaintEvent *event)
{
  Q_UNUSED(event);

  const QPoint startPoint = pointFromRatio(startRatio_);
  const QPoint endPoint = pointFromRatio(endRatio_);
  /* MEDM's butt-capped X line of zero length (an ADL polyline whose two
   * points are the same, as under MpsMain's "MPS READY") draws nothing;
   * Qt drew a stray dot. The selection outline still shows. */
  if (startPoint == endPoint && !isSelected()) {
    return;
  }

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, false);

  const QColor effectiveColor = effectiveForegroundColor();
  QPen pen = medmLinePen(effectiveColor, lineWidth_, lineStyle_);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);

  if (startPoint != endPoint) {
    painter.drawLine(startPoint, endPoint);
  }

  if (isSelected()) {
    drawSelectionOutline(painter, rect().adjusted(0, 0, -1, -1));
  }
}

QPoint LineElement::clampToSize(const QPoint &point, const QSize &size) const
{
  const int x = std::clamp(point.x(), 0, std::max(0, size.width() - 1));
  const int y = std::clamp(point.y(), 0, std::max(0, size.height() - 1));
  return QPoint(x, y);
}

QPointF LineElement::ratioForPoint(const QPoint &point, const QSize &size) const
{
  const double denomX = size.width() <= 1 ? 1.0 : static_cast<double>(size.width() - 1);
  const double denomY = size.height() <= 1 ? 1.0 : static_cast<double>(size.height() - 1);
  const double rx = denomX == 0.0 ? 0.0 : point.x() / denomX;
  const double ry = denomY == 0.0 ? 0.0 : point.y() / denomY;
  return QPointF(std::clamp(rx, 0.0, 1.0), std::clamp(ry, 0.0, 1.0));
}

QPoint LineElement::pointFromRatio(const QPointF &ratio) const
{
  const double denomX = width() <= 1 ? 1.0 : static_cast<double>(width() - 1);
  const double denomY = height() <= 1 ? 1.0 : static_cast<double>(height() - 1);
  const int x = static_cast<int>(std::round(std::clamp(ratio.x(), 0.0, 1.0) * denomX));
  const int y = static_cast<int>(std::round(std::clamp(ratio.y(), 0.0, 1.0) * denomY));
  return QPoint(x, y);
}
