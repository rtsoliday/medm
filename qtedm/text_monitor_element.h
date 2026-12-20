#pragma once

#include <array>
#include <optional>

#include <QColor>
#include <QFontMetrics>
#include <QGlyphRun>
#include <QLabel>
#include <QString>

#include "monitor_properties.h"
#include "text_properties.h"

class QEvent;
class QResizeEvent;
class QPaintEvent;
struct TextMonitorAsciiGlyphTable;

class TextMonitorElement : public QLabel
{
  friend class DisplayWindow;

public:
  explicit TextMonitorElement(QWidget *parent = nullptr);

  void setSelected(bool selected);
  bool isSelected() const;

  QColor foregroundColor() const;
  void setForegroundColor(const QColor &color);

  QColor backgroundColor() const;
  void setBackgroundColor(const QColor &color);

  Qt::Alignment textAlignment() const;
  void setTextAlignment(Qt::Alignment alignment);

  TextColorMode colorMode() const;
  void setColorMode(TextColorMode mode);

  TextMonitorFormat format() const;
  void setFormat(TextMonitorFormat format);

  int precision() const;
  void setPrecision(int precision);

  PvLimitSource precisionSource() const;
  void setPrecisionSource(PvLimitSource source);
  int precisionDefault() const;
  void setPrecisionDefault(int precision);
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

  QString channel(int index) const;
  void setChannel(int index, const QString &value);

  void setExecuteMode(bool execute);
  bool isExecuteMode() const;

  QString text() const;

  void setRuntimeText(const QString &text);
  void setRuleText(const QString &text);
  void clearRuleText();
  void setRuntimeConnected(bool connected);
  void setRuntimeSeverity(short severity);
  void setRuntimeLimits(double low, double high);

protected:
  void changeEvent(QEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void paintEvent(QPaintEvent *event) override;

private:
  void setDisplayedText(const QString &text);
  void updateSelectionVisual();
  void applyPaletteColors();
  void updateFontForGeometry();
  void updateActiveFontForRuntimeText();
  void rebuildCachedGlyphRun() const;
  QRect changedTextRect(const QString &oldText,
      const TextMonitorAsciiGlyphTable *oldTable) const;
  QColor defaultForegroundColor() const;
  QColor defaultBackgroundColor() const;
  QColor effectiveForegroundColor() const;
  QColor effectiveBackgroundColor() const;

  bool selected_ = false;
  QColor foregroundColor_;
  QColor backgroundColor_;
  Qt::Alignment alignment_ = Qt::AlignLeft | Qt::AlignTop;
  TextColorMode colorMode_ = TextColorMode::kStatic;
  TextMonitorFormat format_ = TextMonitorFormat::kDecimal;
  PvLimits limits_{};
  std::array<QString, 5> channels_{};
  bool hasExplicitLimitsBlock_ = false;
  bool hasExplicitLimitsData_ = false;
  bool hasExplicitLowLimitData_ = false;
  bool hasExplicitHighLimitData_ = false;
  bool hasExplicitPrecisionData_ = false;
  bool executeMode_ = false;
  bool runtimeConnected_ = false;
  bool runtimeLimitsValid_ = false;
  double runtimeLow_ = 0.0;
  double runtimeHigh_ = 1.0;
  short runtimeSeverity_ = 0;
  QString designModeText_;
  QString runtimeText_;
  std::optional<QString> liveTextDuringRule_;
  QFont baseFontForExecuteMode_;  /* Stored base font calculated from "9.876543" */
  std::optional<QFontMetrics> baseFontMetrics_;
  int baseFontIndex_ = -1;
  int baseFontAscent_ = 0;
  int baseFontHeight_ = 0;
  const TextMonitorAsciiGlyphTable *baseGlyphTable_ = nullptr;
  QFont activeFont_;
  int activeFontAscent_ = 0;
  int activeFontHeight_ = 0;
  const TextMonitorAsciiGlyphTable *activeGlyphTable_ = nullptr;
  mutable int runtimeTextWidth_ = 0;
  mutable bool runtimeTextWidthValid_ = false;
  mutable QGlyphRun cachedGlyphRun_;
  mutable const TextMonitorAsciiGlyphTable *cachedGlyphRunTable_ = nullptr;
  mutable QVector<quint32> cachedGlyphIndexes_;
  mutable QVector<QPointF> cachedGlyphPositions_;
  mutable bool cachedGlyphRunValid_ = false;
  mutable bool cachedGlyphRunDirty_ = true;
};
