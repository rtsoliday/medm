#include "text_font_utils.h"

#include <algorithm>
#include <array>

#include <QFont>
#include <QFontMetrics>
#include <QFontInfo>
#include <QHash>

#include "legacy_fonts.h"

namespace {

const std::array<QString, 16> &textFontAliases()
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
  return kAliases;
}

} // namespace

QFont medmCompatibleTextFont(const QString &text, const QSize &availableSize)
{
  if (availableSize.width() <= 0 || availableSize.height() <= 0) {
    return QFont();
  }

  /* Apply MEDM's text entry constraint formula:
   * Don't allow height of font to exceed 90% - 4 pixels of text entry widget
   * (includes nominal 2*shadowThickness=2 shadow)
   */
  const int heightConstraint = static_cast<int>(0.90 * availableSize.height()) - 4;
  if (heightConstraint <= 0) {
    return QFont();
  }

  QString sample = text;
  if (sample.trimmed().isEmpty()) {
    sample = QStringLiteral("Ag");
  }

  QFont chosen;
  bool found = false;

  for (const QString &alias : textFontAliases()) {
    const QFont font = LegacyFonts::font(alias);
    if (font.family().isEmpty()) {
      continue;
    }

    const QFontMetrics metrics(font);
    const int fontHeight = metrics.ascent() + metrics.descent();
    if (fontHeight > heightConstraint) {
      continue;
    }

    chosen = font;
    found = true;
  }

  if (found) {
    return chosen;
  }

  for (const QString &alias : textFontAliases()) {
    const QFont fallback = LegacyFonts::font(alias);
    if (!fallback.family().isEmpty()) {
      return fallback;
    }
  }

  return QFont();
}

QFont medmMessageButtonFont(int heightConstraint)
{
  /* Mimics MEDM's messageButtonFontListIndex() algorithm:
   * Search from LARGEST font down to smallest, return first font
   * where (ascent + descent) fits within heightConstraint.
   * 
   * This matches medmMessageButton.c:
   *   for(i = MAX_FONTS-1; i >= 0; i--) {
   *     if(heightConstraint >= (fontTable[i]->ascent + fontTable[i]->descent))
   *       return(i);
   *   }
   */
  if (heightConstraint <= 0) {
    return QFont();
  }

  const auto &aliases = textFontAliases();
  const int nFonts = static_cast<int>(aliases.size());

  /* Search from largest (index 15) down to smallest (index 0) */
  for (int i = nFonts - 1; i >= 0; --i) {
    const QFont font = LegacyFonts::font(aliases[i]);
    if (font.family().isEmpty()) {
      continue;
    }

    const QFontMetrics metrics(font);
    const int fontHeight = metrics.ascent() + metrics.descent();

    if (heightConstraint >= fontHeight) {
      return font;
    }
  }

  /* Fallback to smallest font if nothing fits */
  const QFont fallback = LegacyFonts::font(aliases[0]);
  if (!fallback.family().isEmpty()) {
    return fallback;
  }

  return QFont();
}

QFont medmTextFieldFont(int height)
{
  /* Mimics MEDM's textFieldFontListIndex() algorithm:
   * Don't allow height of font to exceed 90% - 4 pixels of textField widget
   * (includes nominal 2*shadowThickness=2 shadow).
   * 
   * This matches medmTextEntry.c:
   *   for(i = MAX_FONTS-1; i >= 0; i--) {
   *     if( ((int)(.90*height) - 4) >=
   *       (fontTable[i]->ascent + fontTable[i]->descent))
   *       return(i);
   *   }
   */
  const int heightConstraint = static_cast<int>(0.90 * height) - 4;
  if (heightConstraint <= 0) {
    return QFont();
  }

  const auto &aliases = textFontAliases();
  const int nFonts = static_cast<int>(aliases.size());

  /* Search from largest (index 15) down to smallest (index 0) */
  for (int i = nFonts - 1; i >= 0; --i) {
    const QFont font = LegacyFonts::font(aliases[i]);
    if (font.family().isEmpty()) {
      continue;
    }

    const QFontMetrics metrics(font);
    const int fontHeight = metrics.ascent() + metrics.descent();

    if (heightConstraint >= fontHeight) {
      return font;
    }
  }

  /* Fallback to smallest font if nothing fits */
  const QFont fallback = LegacyFonts::font(aliases[0]);
  if (!fallback.family().isEmpty()) {
    return fallback;
  }

  return QFont();
}

QFont medmSliderLabelFont(MeterLabel label, BarDirection direction,
    const QSize &widgetSize)
{
  const int width = widgetSize.width();
  const int height = widgetSize.height();
  if (width <= 0 || height <= 0) {
    return QFont();
  }

  const bool vertical = direction == BarDirection::kUp
      || direction == BarDirection::kDown;

  double constraintFactor = 0.0;
  if (vertical) {
    switch (label) {
    case MeterLabel::kNone:
    case MeterLabel::kNoDecorations:
      constraintFactor = 0.30;
      break;
    case MeterLabel::kOutline:
    case MeterLabel::kLimits:
      constraintFactor = 0.20;
      break;
    case MeterLabel::kChannel:
      constraintFactor = 0.10;
      break;
    }
  } else {
    switch (label) {
    case MeterLabel::kChannel:
      constraintFactor = 0.32;
      break;
    case MeterLabel::kNone:
    case MeterLabel::kNoDecorations:
    case MeterLabel::kOutline:
    case MeterLabel::kLimits:
      constraintFactor = 0.45;
      break;
    }
  }

  if (constraintFactor <= 0.0) {
    return QFont();
  }

  const int measurement = vertical ? width : height;
  const int constraint = static_cast<int>(constraintFactor * measurement);
  if (constraint <= 0) {
    return QFont();
  }

  const auto &aliases = textFontAliases();
  for (int i = static_cast<int>(aliases.size()) - 1; i >= 0; --i) {
    const QFont font = LegacyFonts::font(aliases[static_cast<std::size_t>(i)]);
    if (font.family().isEmpty()) {
      continue;
    }

    const QFontMetrics metrics(font);
    if (vertical) {
      int widthMetric = metrics.maxWidth();
      if (widthMetric <= 0) {
        widthMetric = metrics.horizontalAdvance(QStringLiteral("8"));
      }
      if (widthMetric <= constraint) {
        return font;
      }
    } else {
      const int heightMetric = metrics.ascent() + metrics.descent();
      if (heightMetric <= constraint) {
        return font;
      }
    }
  }

  for (const QString &alias : aliases) {
    const QFont fallback = LegacyFonts::font(alias);
    if (!fallback.family().isEmpty()) {
      return fallback;
    }
  }

  return QFont();
}

QFont medmTextMonitorFont(const QString &text, const QSize &availableSize)
{
  if (availableSize.width() <= 0 || availableSize.height() <= 0) {
    return QFont();
  }

  /* Text Monitor widgets in MEDM use FULL HEIGHT with no constraint formula.
   * This matches executeMonitors.c behavior:
   *   dmGetBestFontWithInfo(fontTable, MAX_FONTS, DUMMY_TEXT_FIELD,
   *       dlTextUpdate->object.height, dlTextUpdate->object.width, ...)
   * 
   * MEDM uses a binary search algorithm that finds the CLOSEST font,
   * not necessarily one that fits within the height. This can select
   * a font slightly larger than the widget height.
   */
  /* The embedded Times and Helvetica fonts carry the X server's ascent and
   * descent (resources/fonts/README.md), so the search needs no per-height
   * adjustments to choose MEDM's font. */
  const int heightConstraint = availableSize.height();

  QString sample = text;
  if (sample.trimmed().isEmpty()) {
    sample = QStringLiteral("Ag");
  }

  const auto &aliases = textFontAliases();
  const int nFonts = static_cast<int>(aliases.size());

  /* Binary search algorithm matching MEDM's dmGetBestFontWithInfo */
  int i = nFonts / 2;
  int upper = nFonts - 1;
  int lower = 0;
  int count = 0;

  while ((i > 0) && (i < nFonts) && ((upper - lower) > 2) && (count < nFonts / 2)) {
    count++;
    const QFont font = LegacyFonts::font(aliases[i]);
    if (font.family().isEmpty()) {
      break;
    }

    const QFontMetrics metrics(font);
    const int fontHeight = metrics.ascent() + metrics.descent();

    if (fontHeight > heightConstraint) {
      upper = i;
      i = upper - (upper - lower) / 2;
    } else if (fontHeight < heightConstraint) {
      lower = i;
      i = lower + (upper - lower) / 2;
    } else {
      /* Exact match */
      break;
    }
  }

  if (i < 0) {
    i = 0;
  }
  if (i >= nFonts) {
    i = nFonts - 1;
  }

  /* Return the selected font */
  const QFont chosen = LegacyFonts::font(aliases[i]);
  if (!chosen.family().isEmpty()) {
    return chosen;
  }

  for (const QString &alias : textFontAliases()) {
    const QFont fallback = LegacyFonts::font(alias);
    if (!fallback.family().isEmpty()) {
      return fallback;
    }
  }

  return QFont();
}


static QFont shrinkFontToWidth(const QFont &baseFont, const QString &text,
    int maxWidth, bool acceptExactFit)
{
  if (maxWidth <= 0 || text.isEmpty()) {
    return baseFont;
  }

  QFontMetrics metrics(baseFont);
  int textWidth = metrics.horizontalAdvance(text);

  /* If text fits, use the base font */
  if (textWidth <= maxWidth) {
    return baseFont;
  }

  /* Text is too wide - find the base font index in our alias list */
  int baseIndex = -1;
  const auto &aliases = textFontAliases();
  for (int i = 0; i < static_cast<int>(aliases.size()); ++i) {
    const QFont font = LegacyFonts::font(aliases[i]);
    if (font == baseFont) {
      baseIndex = i;
      break;
    }
  }

  if (baseIndex < 0) {
    /* Base font not in our list, return it unchanged */
    return baseFont;
  }

  /* Walk down through smaller fonts until text fits */
  for (int i = baseIndex - 1; i >= 0; --i) {
    const QFont smallerFont = LegacyFonts::font(aliases[i]);
    if (smallerFont.family().isEmpty()) {
      continue;
    }

    const QFontMetrics smallerMetrics(smallerFont);
    textWidth = smallerMetrics.horizontalAdvance(text);
    if (textWidth < maxWidth || (acceptExactFit && textWidth == maxWidth)) {
      return smallerFont;
    }
  }

  /* Even smallest font is too wide, return it anyway */
  return LegacyFonts::font(aliases[0]);
}

QFont medmTextMonitorFontWithWidthCheck(const QFont &baseFont, const QString &text,
    int maxWidth)
{
  /* This matches MEDM's medmTextUpdate.c textUpdateDraw (line 396-404):
   *   if((int)dlTextUpdate->object.width  < textWidth) {
   *     switch(dlTextUpdate->align) {
   *     case HORIZ_CENTER:
   *     case HORIZ_RIGHT:
   *       while(i > 0) {
   *         i--;
   *         textWidth = XTextWidth(fontTable[i],textField,strLen);
   *         if((int)dlTextUpdate->object.width > textWidth) break;
   *       }
   *     }
   *   }
   * The base font is kept when the text exactly fills the width, but a
   * smaller font is taken only when the text is narrower than the width. */
  return shrinkFontToWidth(baseFont, text, maxWidth, false);
}

QFont fitTextFontToWidth(const QFont &baseFont, const QString &text,
    int maxWidth)
{
  return shrinkFontToWidth(baseFont, text, maxWidth, true);
}

QFont medmIndicatorFont(int widgetHeight)
{
  /* INDICATOR_FONT_DIVISOR in medmWidget.h: a bar's font is an eighth of
   * its height, chosen by dmGetBestFontWithInfo (utils.c) from the fonts'
   * ascent plus descent. */
  const int preferredHeight = widgetHeight / 8;
  /* Bars and indicators ask for their font on every repaint, and the
   * search below loads and measures several fonts, so the answer is kept
   * for each height. Copies of a kept font share its loaded font data. */
  static QHash<int, QFont> cache;
  static LegacyFonts::WidgetDMAliasMode cacheMode
      = LegacyFonts::widgetDMAliasMode();
  if (cacheMode != LegacyFonts::widgetDMAliasMode()) {
    cacheMode = LegacyFonts::widgetDMAliasMode();
    cache.clear();
  }
  const auto cached = cache.constFind(preferredHeight);
  if (cached != cache.constEnd()) {
    return cached.value();
  }
  const auto &aliases = textFontAliases();
  const int nFonts = static_cast<int>(aliases.size());
  const auto fontHeight = [&aliases](int index) {
    const QFontMetrics metrics(LegacyFonts::font(aliases[index]));
    return metrics.ascent() + metrics.descent();
  };

  int i = nFonts / 2;
  int upper = nFonts - 1;
  int lower = 0;
  int count = 0;
  while (i > 0 && i < nFonts && upper - lower > 2 && count < nFonts / 2) {
    ++count;
    const int height = fontHeight(i);
    if (height > preferredHeight) {
      upper = i;
      i = upper - (upper - lower) / 2;
    } else if (height < preferredHeight) {
      lower = i;
      i = lower + (upper - lower) / 2;
    }
  }
  i = std::clamp(i, 0, nFonts - 1);
  const QFont font = LegacyFonts::font(aliases[i]);
  cache.insert(preferredHeight, font);
  return font;
}

int medmFontMaxAscent(const QFont &font)
{
  static QHash<QString, int> cache;
  const QString key = font.key();
  const auto cached = cache.constFind(key);
  if (cached != cache.constEnd()) {
    return cached.value();
  }
  /* X takes max_bounds over every glyph of the font. The character-cell
   * fonts give every glyph the whole cell, so theirs is the font ascent;
   * only the proportional fonts have taller glyphs. Characters the font
   * lacks are skipped: Qt would measure a fallback font's glyph. */
  const QFontMetrics metrics(font);
  int maxAscent = metrics.ascent();
  if (font.fixedPitch() || QFontInfo(font).fixedPitch()) {
    cache.insert(key, maxAscent);
    return maxAscent;
  }
  for (int code = 0x21; code <= 0xff; ++code) {
    if (code >= 0x7f && code < 0xa1) {
      continue;
    }
    const QChar ch(code);
    if (!metrics.inFont(ch)) {
      continue;
    }
    maxAscent = std::max(maxAscent, -metrics.boundingRect(ch).top());
  }
  cache.insert(key, maxAscent);
  return maxAscent;
}
