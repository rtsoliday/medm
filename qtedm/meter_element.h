#pragma once

#include <QColor>
#include <QFont>
#include <QPixmap>
#include <QRectF>
#include <QRegion>
#include <QString>
#include <QWidget>

#include "monitor_properties.h"
#include "text_properties.h"

class MeterElement : public QWidget
{
  friend class DisplayWindow;

public:
  explicit MeterElement(QWidget *parent = nullptr);

  void setSelected(bool selected);
  bool isSelected() const;

  QColor foregroundColor() const;
  void setForegroundColor(const QColor &color);

  QColor backgroundColor() const;
  void setBackgroundColor(const QColor &color);

  TextColorMode colorMode() const;
  void setColorMode(TextColorMode mode);

  MeterLabel label() const;
  void setLabel(MeterLabel label);

  const PvLimits &limits() const;
  void setLimits(const PvLimits &limits);
  double displayLowLimit() const;
  double displayHighLimit() const;
  bool hasExplicitLimitsBlock() const;
  void setHasExplicitLimitsBlock(bool hasBlock);
  bool hasExplicitLimitsData() const;
  void setHasExplicitLimitsData(bool hasData);
  bool hasExplicitLowLimitData() const;
  void setHasExplicitLowLimitData(bool hasData);
  bool hasExplicitHighLimitData() const;
  void setHasExplicitHighLimitData(bool hasData);
  bool hasExplicitPrecisionData() const;
  void setHasExplicitPrecisionData(bool hasData);

  QString channel() const;
  void setChannel(const QString &channel);

  void setExecuteMode(bool execute);
  bool isExecuteMode() const;
  void setRuntimeConnected(bool connected);
  void setRuntimeSeverity(short severity);
  void setRuntimeValue(double value);
  /* The channel has no usable reading (NaN or infinity). The element stops
   * showing the last good one, which would look like live data. */
  void clearRuntimeValue();
  void setRuntimeLimits(double low, double high);
  void setRuntimePrecision(int precision);
  void clearRuntimeState();

protected:
  void paintEvent(QPaintEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void changeEvent(QEvent *event) override;

private:
  QColor effectiveForeground() const;
  QColor effectiveBackground() const;
  double effectiveLowLimit() const;
  double effectiveHighLimit() const;
  int effectivePrecision() const;
  double currentValue() const;
  double defaultSampleValue() const;
  double meterEpsilon() const;
  QString formatValue(double value) const;
  void paintSelectionOverlay(QPainter &painter);
  void paintDial(QPainter &painter, const QRectF &dialRect) const;
  void paintTicks(QPainter &painter, const QRectF &dialRect) const;
  void paintNeedle(QPainter &painter, const QRectF &dialRect) const;
  void paintLabels(QPainter &painter, const QRectF &dialRect,
      const QRectF &limitsRect, const QRectF &valueRect,
      const QRectF &channelRect, bool paintStatic, bool paintReadback) const;
  void invalidateStaticCache();
  void ensureStaticCache();
  QRegion dynamicRegion() const;
  double normalizedSampleValue() const;
  QString formattedSampleValue() const;

  bool selected_ = false;
  QColor foregroundColor_;
  QColor backgroundColor_;
  TextColorMode colorMode_ = TextColorMode::kStatic;
  MeterLabel label_ = MeterLabel::kOutline;
  PvLimits limits_{};
  bool hasExplicitLimitsBlock_ = false;
  bool hasExplicitLimitsData_ = false;
  bool hasExplicitLowLimitData_ = false;
  bool hasExplicitHighLimitData_ = false;
  bool hasExplicitPrecisionData_ = false;
  QString channel_;
  bool executeMode_ = false;
  bool runtimeConnected_ = false;
  bool runtimeLimitsValid_ = false;
  bool hasRuntimeValue_ = false;
  double runtimeLow_ = 0.0;
  double runtimeHigh_ = 1.0;
  int runtimePrecision_ = -1;
  double runtimeValue_ = 0.0;
  short runtimeSeverity_ = 0;
  QPixmap staticCache_;
  QFont cachedLabelFont_;
  QRectF cachedDialRect_;
  QRectF cachedLimitsRect_;
  QRectF cachedReadbackRect_;
  QRectF cachedChannelRect_;
  QSize cachedLogicalSize_;
  qreal cachedDevicePixelRatio_ = 0.0;
  bool staticCacheDirty_ = true;
};
