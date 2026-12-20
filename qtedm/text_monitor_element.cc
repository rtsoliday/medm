#include "text_monitor_element.h"

#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QEvent>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QRawFont>
#include <QResizeEvent>

#include "legacy_fonts.h"
#include "text_font_utils.h"
#include "pv_name_utils.h"
#include "update_coordinator.h"

/* Pre-shaped printable ASCII glyph lookup table per font, bypassing Qt's
 * HarfBuzz QTextEngine shaping on high-rate execute-mode text monitors. */
struct TextMonitorAsciiGlyphTable
{
  bool valid = false;
  QFont font;
  QRawFont rawFont;
  int ascent = 0;
  int height = 0;
  /* Farthest any glyph's ink reaches past its advance box, in pixels,
   * with room for antialiasing and a fractional pen position. */
  int inkMargin = 0;
  std::array<quint32, 128> glyphIds{};
  std::array<qreal, 128> advances{};
};

namespace {

const TextMonitorAsciiGlyphTable *asciiGlyphTableForFont(const QFont &font)
{
  static QHash<QString, TextMonitorAsciiGlyphTable> cache;
  const QString key = font.key();
  auto it = cache.constFind(key);
  if (it != cache.constEnd()) {
    return &it.value();
  }

  TextMonitorAsciiGlyphTable table;
  table.font = font;
  QRawFont raw = QRawFont::fromFont(font);
  if (raw.isValid()) {
    QString ascii;
    ascii.reserve(95);
    for (int ch = 0x20; ch <= 0x7e; ++ch) {
      ascii.append(QLatin1Char(static_cast<char>(ch)));
    }
    const QVector<quint32> glyphs = raw.glyphIndexesForString(ascii);
    if (glyphs.size() == 95) {
      const QVector<QPointF> advs = raw.advancesForGlyphIndexes(glyphs);
      if (advs.size() == 95) {
        bool allGood = true;
        qreal sumAll = 0.0;
        for (int i = 0; i < 95; ++i) {
          if (glyphs[i] == 0) {
            allGood = false;
            break;
          }
          table.glyphIds[static_cast<std::size_t>(0x20 + i)] = glyphs[i];
          table.advances[static_cast<std::size_t>(0x20 + i)] = advs[i].x();
          sumAll += advs[i].x();
        }
        /* Only enable the direct glyph path if summed advances match
         * QFontMetrics (no kerning or shaping discrepancies). */
        const QFontMetrics fm(font);
        const QString probe = QStringLiteral("AVTa-0123456789.eE+:");
        qreal probeSum = 0.0;
        for (QChar c : probe) {
          probeSum += table.advances[static_cast<std::size_t>(c.unicode())];
        }
        if (allGood
            && std::abs(sumAll - fm.horizontalAdvance(ascii)) < 0.5
            && std::abs(probeSum - fm.horizontalAdvance(probe)) < 0.5) {
          qreal overhang = 0.0;
          for (int i = 0; i < 95; ++i) {
            const QRectF ink = raw.boundingRect(glyphs[i]);
            if (ink.isEmpty()) {
              continue;
            }
            overhang = std::max(overhang, -ink.left());
            overhang = std::max(overhang, ink.right() - advs[i].x());
          }
          table.rawFont = raw;
          table.ascent = fm.ascent();
          table.height = fm.ascent() + fm.descent();
          table.inkMargin = static_cast<int>(std::ceil(overhang)) + 2;
          table.valid = true;
        }
      }
    }
  }
  return &cache.insert(key, std::move(table)).value();
}

const std::array<const TextMonitorAsciiGlyphTable *, 16> &medmFontGlyphTables()
{
  static const std::array<QString, 16> kAliases = {
      QStringLiteral("widgetDM_4"), QStringLiteral("widgetDM_6"),
      QStringLiteral("widgetDM_8"), QStringLiteral("widgetDM_10"),
      QStringLiteral("widgetDM_12"), QStringLiteral("widgetDM_14"),
      QStringLiteral("widgetDM_16"), QStringLiteral("widgetDM_18"),
      QStringLiteral("widgetDM_20"), QStringLiteral("widgetDM_22"),
      QStringLiteral("widgetDM_24"), QStringLiteral("widgetDM_30"),
      QStringLiteral("widgetDM_36"), QStringLiteral("widgetDM_40"),
      QStringLiteral("widgetDM_48"), QStringLiteral("widgetDM_60"),
  };
  static bool initialized = false;
  static LegacyFonts::WidgetDMAliasMode cachedMode =
      LegacyFonts::WidgetDMAliasMode::kFixed;
  static std::array<const TextMonitorAsciiGlyphTable *, 16> tables{};
  const LegacyFonts::WidgetDMAliasMode mode = LegacyFonts::widgetDMAliasMode();
  if (!initialized || cachedMode != mode) {
    for (std::size_t i = 0; i < kAliases.size(); ++i) {
      const QFont f = LegacyFonts::font(kAliases[i]);
      tables[i] = f.family().isEmpty() ? nullptr : asciiGlyphTableForFont(f);
    }
    cachedMode = mode;
    initialized = true;
  }
  return tables;
}

int medmFontIndexFor(const QFont &font)
{
  const auto &tables = medmFontGlyphTables();
  for (int i = 0; i < static_cast<int>(tables.size()); ++i) {
    if (tables[static_cast<std::size_t>(i)]
        && tables[static_cast<std::size_t>(i)]->font == font) {
      return i;
    }
  }
  return -1;
}

bool fastAsciiWidth(const TextMonitorAsciiGlyphTable *table,
    const QString &text, int *widthOut)
{
  if (!table || !table->valid) {
    return false;
  }
  const int len = text.size();
  const QChar *chars = text.constData();
  qreal penX = 0.0;
  for (int i = 0; i < len; ++i) {
    const ushort u = chars[i].unicode();
    if (u < 0x20 || u > 0x7e) {
      return false;
    }
    penX += table->advances[u];
  }
  *widthOut = static_cast<int>(std::lround(penX));
  return true;
}

/* Advance of text[0, count) summed as rebuildCachedGlyphRun() sums it, so
 * the result is exactly the pen position of the glyph that follows. */
bool asciiAdvance(const TextMonitorAsciiGlyphTable *table,
    const QString &text, int count, qreal *advanceOut)
{
  const QChar *chars = text.constData();
  qreal penX = 0.0;
  for (int i = 0; i < count; ++i) {
    const ushort u = chars[i].unicode();
    if (u < 0x20 || u > 0x7e) {
      return false;
    }
    penX += table->advances[u];
  }
  *advanceOut = penX;
  return true;
}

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

} // namespace

TextMonitorElement::TextMonitorElement(QWidget *parent)
  : QLabel(parent)
{
  /* A channel's string is shown as typed. Qt::AutoText rendered one that
   * looked like markup, such as "<b>OK", as rich text. */
  setTextFormat(Qt::PlainText);
  setAutoFillBackground(true);
  setWordWrap(false);
  // Reduce margins to match MEDM text positioning and maximize text space
  // Top margin 0 for vertical alignment, left/right 1 for minimal padding
  setContentsMargins(0, 0, 1, 1);
  setAttribute(Qt::WA_TransparentForMouseEvents);
  setTextAlignment(Qt::AlignLeft | Qt::AlignTop);
  setForegroundColor(defaultForegroundColor());
  setBackgroundColor(defaultBackgroundColor());
  updateSelectionVisual();
  applyPaletteColors();
}

void TextMonitorElement::setSelected(bool selected)
{
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  updateSelectionVisual();
  update();
}

bool TextMonitorElement::isSelected() const
{
  return selected_;
}

QColor TextMonitorElement::foregroundColor() const
{
  return foregroundColor_;
}

void TextMonitorElement::setForegroundColor(const QColor &color)
{
  QColor effective = color.isValid() ? color : defaultForegroundColor();
  if (foregroundColor_ == effective) {
    return;
  }
  foregroundColor_ = effective;
  if (executeMode_) {
    UpdateCoordinator::instance().requestParentUpdate(this);
  } else {
    applyPaletteColors();
    update();
  }
}

QColor TextMonitorElement::backgroundColor() const
{
  return backgroundColor_;
}

void TextMonitorElement::setBackgroundColor(const QColor &color)
{
  QColor effective = color.isValid() ? color : defaultBackgroundColor();
  if (backgroundColor_ == effective) {
    return;
  }
  backgroundColor_ = effective;
  if (executeMode_) {
    UpdateCoordinator::instance().requestParentUpdate(this);
  } else {
    applyPaletteColors();
    update();
  }
}

Qt::Alignment TextMonitorElement::textAlignment() const
{
  return alignment_;
}

void TextMonitorElement::setTextAlignment(Qt::Alignment alignment)
{
  Qt::Alignment effective = alignment;
  if (!(effective & Qt::AlignHorizontal_Mask)) {
    effective |= Qt::AlignLeft;
  }
  effective &= ~Qt::AlignVertical_Mask;
  effective |= Qt::AlignTop;
  if (alignment_ == effective) {
    QLabel::setAlignment(alignment_);
    return;
  }
  alignment_ = effective;
  QLabel::setAlignment(alignment_);
}

TextColorMode TextMonitorElement::colorMode() const
{
  return colorMode_;
}

void TextMonitorElement::setColorMode(TextColorMode mode)
{
  colorMode_ = mode;
}

TextMonitorFormat TextMonitorElement::format() const
{
  return format_;
}

void TextMonitorElement::setFormat(TextMonitorFormat format)
{
  format_ = format;
}

int TextMonitorElement::precision() const
{
  if (limits_.precisionSource == PvLimitSource::kDefault) {
    return limits_.precisionDefault;
  }
  return -1;
}

void TextMonitorElement::setPrecision(int precision)
{
  if (precision < 0) {
    if (limits_.precisionSource != PvLimitSource::kChannel) {
      limits_.precisionSource = PvLimitSource::kChannel;
    }
    return;
  }

  const int clamped = std::clamp(precision, 0, 17);
  limits_.precisionDefault = clamped;
  limits_.precisionSource = PvLimitSource::kDefault;
}

PvLimitSource TextMonitorElement::precisionSource() const
{
  return limits_.precisionSource;
}

void TextMonitorElement::setPrecisionSource(PvLimitSource source)
{
  switch (source) {
  case PvLimitSource::kChannel:
    limits_.precisionSource = PvLimitSource::kChannel;
    break;
  case PvLimitSource::kDefault:
    limits_.precisionSource = PvLimitSource::kDefault;
    break;
  case PvLimitSource::kUser:
    limits_.precisionSource = PvLimitSource::kDefault;
    break;
  }
}

int TextMonitorElement::precisionDefault() const
{
  return limits_.precisionDefault;
}

void TextMonitorElement::setPrecisionDefault(int precision)
{
  limits_.precisionDefault = std::clamp(precision, 0, 17);
}

const PvLimits &TextMonitorElement::limits() const
{
  return limits_;
}

void TextMonitorElement::setLimits(const PvLimits &limits)
{
  limits_ = limits;
  limits_.precisionDefault = std::clamp(limits_.precisionDefault, 0, 17);
  if (limits_.precisionSource == PvLimitSource::kUser) {
    limits_.precisionSource = PvLimitSource::kDefault;
  }
}

double TextMonitorElement::displayLowLimit() const
{
  if (executeMode_ && limits_.lowSource == PvLimitSource::kChannel
      && runtimeLimitsValid_) {
    return runtimeLow_;
  }
  return limits_.lowDefault;
}

double TextMonitorElement::displayHighLimit() const
{
  if (executeMode_ && limits_.highSource == PvLimitSource::kChannel
      && runtimeLimitsValid_) {
    return runtimeHigh_;
  }
  return limits_.highDefault;
}

bool TextMonitorElement::hasExplicitLimitsBlock() const
{
  return hasExplicitLimitsBlock_;
}

void TextMonitorElement::setHasExplicitLimitsBlock(bool hasBlock)
{
  hasExplicitLimitsBlock_ = hasBlock;
}

bool TextMonitorElement::hasExplicitLimitsData() const
{
  return hasExplicitLimitsData_;
}

void TextMonitorElement::setHasExplicitLimitsData(bool hasData)
{
  hasExplicitLimitsData_ = hasData;
}

bool TextMonitorElement::hasExplicitLowLimitData() const
{
  return hasExplicitLowLimitData_;
}

void TextMonitorElement::setHasExplicitLowLimitData(bool hasData)
{
  hasExplicitLowLimitData_ = hasData;
}

bool TextMonitorElement::hasExplicitHighLimitData() const
{
  return hasExplicitHighLimitData_;
}

void TextMonitorElement::setHasExplicitHighLimitData(bool hasData)
{
  hasExplicitHighLimitData_ = hasData;
}

bool TextMonitorElement::hasExplicitPrecisionData() const
{
  return hasExplicitPrecisionData_;
}

void TextMonitorElement::setHasExplicitPrecisionData(bool hasData)
{
  hasExplicitPrecisionData_ = hasData;
}

QString TextMonitorElement::channel(int index) const
{
  if (index < 0 || index >= static_cast<int>(channels_.size())) {
    return QString();
  }
  return channels_[index];
}

void TextMonitorElement::setChannel(int index, const QString &value)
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

void TextMonitorElement::setExecuteMode(bool execute)
{
  if (executeMode_ == execute) {
    return;
  }
  executeMode_ = execute;
  liveTextDuringRule_.reset();
  /* Parent repaints skip autoFillBackground children. In execute mode we paint
   * the background directly so dense text updates batch on the parent instead
   * of triggering per-child sibling walks. */
  setAutoFillBackground(!executeMode_ || !parentWidget());
  if (executeMode_) {
    designModeText_ = QLabel::text();
    runtimeText_.clear();
    runtimeTextWidth_ = 0;
    runtimeTextWidthValid_ = false;
    cachedGlyphRunValid_ = false;
    cachedGlyphRunDirty_ = true;
    QLabel::setText(QString());
    runtimeConnected_ = false;
    runtimeLimitsValid_ = false;
    runtimeLow_ = limits_.lowDefault;
    runtimeHigh_ = limits_.highDefault;
    runtimeSeverity_ = 0;
    updateFontForGeometry();
    UpdateCoordinator::instance().requestParentUpdate(this, true);
  } else {
    runtimeText_.clear();
    runtimeTextWidth_ = 0;
    runtimeTextWidthValid_ = false;
    cachedGlyphRunValid_ = false;
    cachedGlyphRunDirty_ = true;
    QLabel::setText(designModeText_);
    designModeText_.clear();
    runtimeConnected_ = false;
    runtimeLimitsValid_ = false;
    runtimeLow_ = limits_.lowDefault;
    runtimeHigh_ = limits_.highDefault;
    runtimeSeverity_ = 0;
    applyPaletteColors();
    updateFontForGeometry();
    update();
  }
}

bool TextMonitorElement::isExecuteMode() const
{
  return executeMode_;
}

QString TextMonitorElement::text() const
{
  return executeMode_ ? runtimeText_ : QLabel::text();
}

void TextMonitorElement::setRuntimeText(const QString &text)
{
  if (!executeMode_) {
    return;
  }
  if (liveTextDuringRule_) {
    liveTextDuringRule_ = text;
    return;
  }
  setDisplayedText(text);
}

void TextMonitorElement::setRuleText(const QString &text)
{
  if (!executeMode_) {
    return;
  }
  /* Preserve the current PV text even if the override is an empty string.
   * Further samples update it until the rule releases the display. */
  if (!liveTextDuringRule_) {
    liveTextDuringRule_ = runtimeText_;
  }
  setDisplayedText(text);
}

void TextMonitorElement::clearRuleText()
{
  if (liveTextDuringRule_) {
    setDisplayedText(*liveTextDuringRule_);
    liveTextDuringRule_.reset();
  }
}

void TextMonitorElement::setDisplayedText(const QString &text)
{
  if (runtimeText_ == text) {
    return;
  }
  /* On a remote display every repainted pixel crosses the network, and a
   * new value usually differs from the last in a digit or two. */
  UpdateCoordinator &coordinator = UpdateCoordinator::instance();
  const bool remote = coordinator.remoteDisplay();
  const QString oldText = remote ? runtimeText_ : QString();
  const TextMonitorAsciiGlyphTable *oldTable = activeGlyphTable_;
  runtimeText_ = text;
  runtimeTextWidthValid_ = false;
  cachedGlyphRunDirty_ = true;
  updateActiveFontForRuntimeText();
  if (remote) {
    coordinator.requestParentUpdateRect(this,
        changedTextRect(oldText, oldTable));
  } else {
    coordinator.requestParentUpdate(this);
  }
}

/* The part of the widget where painting runtimeText_ differs from painting
 * oldText, as paintEvent() places the glyphs; the whole widget when that
 * cannot be told. Leading characters stay put when the text starts at the
 * same x, and trailing ones when they start at the same pen position. */
QRect TextMonitorElement::changedTextRect(const QString &oldText,
    const TextMonitorAsciiGlyphTable *oldTable) const
{
  const QRect whole = rect();
  const TextMonitorAsciiGlyphTable *table = activeGlyphTable_;
  if (!runtimeConnected_ || !table || !table->valid || table != oldTable
      || oldText.isEmpty() || runtimeText_.isEmpty()) {
    return whole;
  }
  const int oldSize = oldText.size();
  const int newSize = runtimeText_.size();
  qreal oldAdvance = 0.0;
  qreal newAdvance = 0.0;
  if (!asciiAdvance(table, oldText, oldSize, &oldAdvance)
      || !asciiAdvance(table, runtimeText_, newSize, &newAdvance)) {
    return whole;
  }

  const QRect cr = contentsRect();
  const Qt::Alignment hAlign = alignment_ & Qt::AlignHorizontal_Mask;
  auto originFor = [&](qreal advance) {
    const int textWidth = static_cast<int>(std::lround(advance));
    if (hAlign == Qt::AlignHCenter) {
      return cr.left() + (cr.width() - textWidth) / 2;
    }
    if (hAlign == Qt::AlignRight) {
      return cr.left() + cr.width() - textWidth;
    }
    return cr.left();
  };
  const int oldX = originFor(oldAdvance);
  const int newX = originFor(newAdvance);
  qreal left = std::min(oldX, newX);
  qreal right = std::max(oldX + oldAdvance, newX + newAdvance);

  const int shortest = std::min(oldSize, newSize);
  int prefix = 0;
  if (oldX == newX) {
    while (prefix < shortest && oldText.at(prefix) == runtimeText_.at(prefix)) {
      ++prefix;
    }
    qreal prefixAdvance = 0.0;
    asciiAdvance(table, runtimeText_, prefix, &prefixAdvance);
    left = newX + prefixAdvance;
  }
  int suffix = 0;
  while (suffix < shortest - prefix
      && oldText.at(oldSize - 1 - suffix)
          == runtimeText_.at(newSize - 1 - suffix)) {
    ++suffix;
  }
  if (suffix > 0) {
    qreal oldStart = 0.0;
    qreal newStart = 0.0;
    asciiAdvance(table, oldText, oldSize - suffix, &oldStart);
    asciiAdvance(table, runtimeText_, newSize - suffix, &newStart);
    if (oldX + oldStart == newX + newStart) {
      right = newX + newStart;
    }
  }
  if (right <= left) {
    return whole;
  }
  /* A glyph's ink can reach past its advance box. */
  const int margin = table->inkMargin;
  const int x0 = static_cast<int>(std::floor(left)) - margin;
  const int x1 = static_cast<int>(std::ceil(right)) + margin;
  return QRect(x0, 0, x1 - x0, height()).intersected(whole);
}

void TextMonitorElement::setRuntimeConnected(bool connected)
{
  if (runtimeConnected_ == connected) {
    return;
  }
  runtimeConnected_ = connected;
  if (!runtimeConnected_) {
    runtimeLimitsValid_ = false;
    runtimeLow_ = limits_.lowDefault;
    runtimeHigh_ = limits_.highDefault;
  }
  if (executeMode_) {
    UpdateCoordinator::instance().requestParentUpdate(this, true);
  }
}

void TextMonitorElement::setRuntimeSeverity(short severity)
{
  if (severity < 0) {
    severity = 0;
  }
  if (runtimeSeverity_ == severity) {
    return;
  }
  runtimeSeverity_ = severity;
  if (executeMode_ && colorMode_ == TextColorMode::kAlarm) {
    UpdateCoordinator::instance().requestParentUpdate(this, true);
  }
}

void TextMonitorElement::setRuntimeLimits(double low, double high)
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
}

void TextMonitorElement::changeEvent(QEvent *event)
{
  QLabel::changeEvent(event);
  if (event && event->type() == QEvent::ParentChange && executeMode_) {
    setAutoFillBackground(!parentWidget());
  }
}

void TextMonitorElement::resizeEvent(QResizeEvent *event)
{
  QLabel::resizeEvent(event);
  updateFontForGeometry();
}

void TextMonitorElement::paintEvent(QPaintEvent *event)
{
  if (!executeMode_) {
    QLabel::paintEvent(event);
    if (!selected_) {
      return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    QPen pen(Qt::black);
    pen.setStyle(Qt::DashLine);
    pen.setWidth(1);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
    return;
  }

  Q_UNUSED(event);
  QPainter painter(this);
  painter.fillRect(rect(), effectiveBackgroundColor());

  if (runtimeConnected_ && !runtimeText_.isEmpty()) {
    const QRect cr = contentsRect();
    if (cachedGlyphRunDirty_) {
      rebuildCachedGlyphRun();
    }
    if (cachedGlyphRunValid_) {
      int x = cr.left();
      const Qt::Alignment hAlign = alignment_ & Qt::AlignHorizontal_Mask;
      if (hAlign == Qt::AlignHCenter) {
        x = cr.left() + (cr.width() - runtimeTextWidth_) / 2;
      } else if (hAlign == Qt::AlignRight) {
        x = cr.left() + cr.width() - runtimeTextWidth_;
      }
      painter.setPen(effectiveForegroundColor());
      if (x < cr.left() || x + runtimeTextWidth_ > cr.right() + 1
          || activeFontHeight_ > cr.height()) {
        painter.setClipRect(cr);
      }
      painter.drawGlyphRun(QPointF(x, cr.top() + activeFontAscent_),
          cachedGlyphRun_);
    } else {
      const QFont &drawFont = activeFont_.family().isEmpty()
          ? font() : activeFont_;
      painter.setFont(drawFont);
      painter.setPen(effectiveForegroundColor());
      if (!runtimeText_.contains(QLatin1Char('\n'))) {
        int x = cr.left();
        const Qt::Alignment hAlign = alignment_ & Qt::AlignHorizontal_Mask;
        if (hAlign == Qt::AlignHCenter || hAlign == Qt::AlignRight) {
          if (!runtimeTextWidthValid_) {
            const QFontMetrics metrics(drawFont);
            runtimeTextWidth_ = metrics.horizontalAdvance(runtimeText_);
            runtimeTextWidthValid_ = true;
          }
          if (hAlign == Qt::AlignHCenter) {
            x = cr.left() + (cr.width() - runtimeTextWidth_) / 2;
          } else {
            x = cr.left() + cr.width() - runtimeTextWidth_;
          }
        }
        const int ascent = activeFontAscent_ > 0
            ? activeFontAscent_ : painter.fontMetrics().ascent();
        painter.setClipRect(cr);
        painter.drawText(x, cr.top() + ascent, runtimeText_);
      } else {
        painter.drawText(cr, alignment_, runtimeText_);
      }
    }
  }

  if (!selected_) {
    return;
  }

  painter.setClipping(false);
  painter.setRenderHint(QPainter::Antialiasing, false);
  QPen pen(Qt::black);
  pen.setStyle(Qt::DashLine);
  pen.setWidth(1);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

void TextMonitorElement::updateSelectionVisual()
{
  applyPaletteColors();
}

void TextMonitorElement::applyPaletteColors()
{
  QPalette pal = palette();
  const QColor fg = effectiveForegroundColor();
  const QColor bg = effectiveBackgroundColor();
  pal.setColor(QPalette::WindowText, fg);
  pal.setColor(QPalette::Text, fg);
  pal.setColor(QPalette::ButtonText, fg);
  pal.setColor(QPalette::Window, bg);
  pal.setColor(QPalette::Base, bg);
  setPalette(pal);
}

void TextMonitorElement::updateFontForGeometry()
{
  // Use full widget size, not contentsRect(), to match MEDM behavior
  // MEDM uses dlTextUpdate->object.height directly in executeMonitors.c
  const QSize available(width(), height());
  if (available.isEmpty()) {
    return;
  }

  /* Text Monitor behavior matches MEDM's medmTextUpdate.c:
   * 1. In Edit mode: use actual text for font sizing (line 154)
   * 2. In Execute mode: ALWAYS use DUMMY_TEXT_FIELD ("9.876543") for base font,
   *    store it, and apply it (line 118-121)
   * 3. Runtime text updates will use the stored base font and may shrink from there
   *    (handled in setRuntimeText for center/right alignment) (line 394-405) */
  QString sampleText;
  if (executeMode_) {
    /* Execute mode: calculate and store base font from DUMMY_TEXT_FIELD */
    sampleText = QStringLiteral("9.876543");  /* DUMMY_TEXT_FIELD from medmWidget.h */
    const QFont baseFont = medmTextMonitorFont(sampleText, available);
    if (!baseFont.family().isEmpty()) {
      baseFontForExecuteMode_ = baseFont;
      baseFontMetrics_.emplace(baseFont);
      baseFontIndex_ = medmFontIndexFor(baseFont);
      baseFontAscent_ = baseFontMetrics_->ascent();
      baseFontHeight_ = baseFontMetrics_->ascent() + baseFontMetrics_->descent();
      baseGlyphTable_ = (baseFontIndex_ >= 0)
          ? medmFontGlyphTables()[static_cast<std::size_t>(baseFontIndex_)]
          : asciiGlyphTableForFont(baseFont);
      activeFont_ = baseFont;
      activeFontAscent_ = baseFontAscent_;
      activeFontHeight_ = baseFontHeight_;
      activeGlyphTable_ = baseGlyphTable_;
      runtimeTextWidthValid_ = false;
      cachedGlyphRunDirty_ = true;
      if (font() != baseFont) {
        QLabel::setFont(baseFont);
      }
      updateActiveFontForRuntimeText();
    }
  } else {
    /* Edit mode uses actual text */
    sampleText = QLabel::text();
    const QFont newFont = medmTextMonitorFont(sampleText, available);
    if (!newFont.family().isEmpty() && font() != newFont) {
      QLabel::setFont(newFont);
    }
  }
}

void TextMonitorElement::updateActiveFontForRuntimeText()
{
  if (baseFontForExecuteMode_.family().isEmpty()) {
    return;
  }
  /* MEDM's medmTextUpdate.c textUpdateDraw() (line 394-405):
   * - Always starts with the stored base font (ptu->fontIndex)
   * - For HORIZ_CENTER and HORIZ_RIGHT: shrinks font until text fits
   * - For HORIZ_LEFT: just clips the text */
  if (!(alignment_ & (Qt::AlignHCenter | Qt::AlignRight))) {
    activeFont_ = baseFontForExecuteMode_;
    activeFontAscent_ = baseFontAscent_;
    activeFontHeight_ = baseFontHeight_;
    activeGlyphTable_ = baseGlyphTable_;
    return;
  }
  if (runtimeText_.isEmpty() || width() <= 0) {
    activeFont_ = baseFontForExecuteMode_;
    activeFontAscent_ = baseFontAscent_;
    activeFontHeight_ = baseFontHeight_;
    activeGlyphTable_ = baseGlyphTable_;
    runtimeTextWidth_ = 0;
    runtimeTextWidthValid_ = true;
    return;
  }
  int baseWidth = 0;
  if (!fastAsciiWidth(baseGlyphTable_, runtimeText_, &baseWidth)) {
    if (!baseFontMetrics_.has_value()) {
      baseFontMetrics_.emplace(baseFontForExecuteMode_);
      baseFontAscent_ = baseFontMetrics_->ascent();
      baseFontHeight_ = baseFontMetrics_->ascent() + baseFontMetrics_->descent();
    }
    baseWidth = baseFontMetrics_->horizontalAdvance(runtimeText_);
  }
  if (baseWidth <= width()) {
    activeFont_ = baseFontForExecuteMode_;
    activeFontAscent_ = baseFontAscent_;
    activeFontHeight_ = baseFontHeight_;
    activeGlyphTable_ = baseGlyphTable_;
    runtimeTextWidth_ = baseWidth;
    runtimeTextWidthValid_ = true;
    return;
  }
  /* Fast path: walk the pre-cached MEDM font glyph tables down from
   * baseFontIndex_ - 1 using the exact MEDM < width() shrink rule. */
  if (baseFontIndex_ >= 0) {
    const auto &tables = medmFontGlyphTables();
    const int maxW = width();
    bool asciiOk = true;
    for (int i = baseFontIndex_ - 1; i >= 0; --i) {
      const TextMonitorAsciiGlyphTable *t =
          tables[static_cast<std::size_t>(i)];
      if (!t || !t->valid) {
        asciiOk = false;
        break;
      }
      int w = 0;
      if (!fastAsciiWidth(t, runtimeText_, &w)) {
        asciiOk = false;
        break;
      }
      if (w < maxW) {
        activeFont_ = t->font;
        activeGlyphTable_ = t;
        activeFontAscent_ = t->ascent;
        activeFontHeight_ = t->height;
        runtimeTextWidth_ = w;
        runtimeTextWidthValid_ = true;
        cachedGlyphRunDirty_ = true;
        return;
      }
    }
    if (asciiOk && tables[0] && tables[0]->valid) {
      int w = 0;
      if (fastAsciiWidth(tables[0], runtimeText_, &w)) {
        activeFont_ = tables[0]->font;
        activeGlyphTable_ = tables[0];
        activeFontAscent_ = tables[0]->ascent;
        activeFontHeight_ = tables[0]->height;
        runtimeTextWidth_ = w;
        runtimeTextWidthValid_ = true;
        cachedGlyphRunDirty_ = true;
        return;
      }
    }
  }
  const QFont shrunk = medmTextMonitorFontWithWidthCheck(
      baseFontForExecuteMode_, runtimeText_, width());
  activeFont_ = shrunk;
  activeGlyphTable_ = asciiGlyphTableForFont(shrunk);
  if (activeGlyphTable_ && activeGlyphTable_->valid) {
    activeFontAscent_ = activeGlyphTable_->ascent;
    activeFontHeight_ = activeGlyphTable_->height;
    int shrunkWidth = 0;
    if (fastAsciiWidth(activeGlyphTable_, runtimeText_, &shrunkWidth)) {
      runtimeTextWidth_ = shrunkWidth;
      runtimeTextWidthValid_ = true;
      cachedGlyphRunDirty_ = true;
      return;
    }
  }
  const QFontMetrics shrunkMetrics(shrunk);
  activeFontAscent_ = shrunkMetrics.ascent();
  activeFontHeight_ = shrunkMetrics.ascent() + shrunkMetrics.descent();
  runtimeTextWidth_ = shrunkMetrics.horizontalAdvance(runtimeText_);
  runtimeTextWidthValid_ = true;
  cachedGlyphRunDirty_ = true;
}

void TextMonitorElement::rebuildCachedGlyphRun() const
{
  cachedGlyphRunDirty_ = false;
  cachedGlyphRunValid_ = false;
  if (runtimeText_.isEmpty()) {
    return;
  }
  const TextMonitorAsciiGlyphTable *table = activeGlyphTable_;
  if (!table) {
    const QFont &drawFont = activeFont_.family().isEmpty()
        ? font() : activeFont_;
    table = asciiGlyphTableForFont(drawFont);
  }
  if (!table || !table->valid) {
    return;
  }
  const int len = runtimeText_.size();
  const QChar *chars = runtimeText_.constData();
  cachedGlyphIndexes_.resize(len);
  cachedGlyphPositions_.resize(len);
  qreal penX = 0.0;
  for (int i = 0; i < len; ++i) {
    const ushort u = chars[i].unicode();
    if (u < 0x20 || u > 0x7e) {
      return;
    }
    cachedGlyphIndexes_[i] = table->glyphIds[u];
    cachedGlyphPositions_[i] = QPointF(penX, 0.0);
    penX += table->advances[u];
  }
  if (cachedGlyphRunTable_ != table) {
    cachedGlyphRun_.setRawFont(table->rawFont);
    cachedGlyphRunTable_ = table;
  }
  cachedGlyphRun_.setGlyphIndexes(cachedGlyphIndexes_);
  cachedGlyphRun_.setPositions(cachedGlyphPositions_);
  runtimeTextWidth_ = static_cast<int>(std::lround(penX));
  runtimeTextWidthValid_ = true;
  cachedGlyphRunValid_ = true;
}

QColor TextMonitorElement::effectiveForegroundColor() const
{
  if (!executeMode_) {
    return foregroundColor_.isValid() ? foregroundColor_
        : defaultForegroundColor();
  }

  switch (colorMode_) {
  case TextColorMode::kAlarm:
    if (!runtimeConnected_) {
      return QColor(204, 204, 204);
    }
    return alarmColorForSeverity(runtimeSeverity_);
  case TextColorMode::kDiscrete:
  case TextColorMode::kStatic:
  default:
    if (foregroundColor_.isValid()) {
      return foregroundColor_;
    }
    return defaultForegroundColor();
  }
}

QColor TextMonitorElement::effectiveBackgroundColor() const
{
  if (executeMode_ && !runtimeConnected_) {
    return QColor(Qt::white);
  }
  if (backgroundColor_.isValid()) {
    return backgroundColor_;
  }
  return defaultBackgroundColor();
}

QColor TextMonitorElement::defaultForegroundColor() const
{
  if (const QWidget *parent = parentWidget()) {
    return parent->palette().color(QPalette::WindowText);
  }
  if (qApp) {
    return qApp->palette().color(QPalette::WindowText);
  }
  return QColor(Qt::black);
}

QColor TextMonitorElement::defaultBackgroundColor() const
{
  if (const QWidget *parent = parentWidget()) {
    return parent->palette().color(QPalette::Window);
  }
  if (qApp) {
    return qApp->palette().color(QPalette::Window);
  }
  return QColor(Qt::white);
}
