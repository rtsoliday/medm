#include "legacy_fonts.h"

#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QFontDatabase>
#include <QFontInfo>
#include <QHash>
#include <QSharedPointer>
#include <QStringList>
#include <QTemporaryFile>
#include <QtGlobal>

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
#include "resources/fonts/adobe_helvetica_24_otb.h"
#include "resources/fonts/adobe_helvetica_bold_24_otb.h"
#include "resources/fonts/adobe_times_18_otb.h"
#include "resources/fonts/misc_fixed_10_otb.h"
#include "resources/fonts/misc_fixed_10x20_otb.h"
#include "resources/fonts/misc_fixed_13_otb.h"
#include "resources/fonts/misc_fixed_7x13_otb.h"
#include "resources/fonts/misc_fixed_7x14_otb.h"
#include "resources/fonts/misc_fixed_8_otb.h"
#include "resources/fonts/misc_fixed_9_otb.h"
#include "resources/fonts/misc_fixed_9x15_otb.h"
#include "resources/fonts/sony_fixed_12x24_otb.h"
#include "resources/fonts/sony_fixed_8x16_otb.h"
#endif

#include "resources/fonts/bitstream_charter_bold_otf.h"

namespace {

using LegacyFonts::WidgetDMAliasMode;

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)

QFont loadSystemFont(const char *family, int pixelSize,
    QFont::StyleHint styleHint, bool fixedPitch, QFont::Weight weight,
    int stretch = 100)
{
  QFont font(QString::fromLatin1(family));

  font.setStyleHint(styleHint, fixedPitch ? QFont::PreferMatch
                                          : QFont::PreferDefault);
  font.setStyleStrategy(QFont::PreferDefault);
  font.setFixedPitch(fixedPitch);
  font.setPixelSize(pixelSize);
  font.setWeight(weight);
  font.setBold(weight >= QFont::DemiBold);
  if (stretch != 100) {
    font.setStretch(stretch);
  }

  const QFontInfo info(font);
  if (info.family() != QString::fromLatin1(family)) {
    const QFontDatabase::SystemFont fallback =
        fixedPitch ? QFontDatabase::FixedFont : QFontDatabase::GeneralFont;
    font = QFontDatabase::systemFont(fallback);
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    font.setBold(weight >= QFont::DemiBold);
    font.setFixedPitch(fixedPitch);
    font.setStyleHint(styleHint, QFont::PreferDefault);
    if (stretch != 100) {
      font.setStretch(stretch);
    }
  }

  return font;
}

#endif

QFont loadEmbeddedFont(const unsigned char *data, std::size_t size,
    int pixelSize, QFont::StyleHint styleHint, bool fixedPitch,
    QFont::Weight weight, QFont::StyleStrategy strategy)
{
  using CacheKey = quintptr;
  static QHash<CacheKey, int> fontIds;
  static QHash<CacheKey, QSharedPointer<QTemporaryFile>> fontFiles;

  const CacheKey key = reinterpret_cast<CacheKey>(data);
  int fontId = -2;

  if (fontIds.contains(key)) {
    fontId = fontIds.value(key);
  } else {
    const QByteArray bytes(reinterpret_cast<const char *>(data),
        static_cast<int>(size));
    fontId = QFontDatabase::addApplicationFontFromData(bytes);
    /*
     * Qt's CoreText backend can reject an otherwise valid OpenType font when
     * it is registered from an in-memory buffer. Retain a private temporary
     * file for the process lifetime and retry through the file-backed API.
     */
    if (fontId == -1) {
      QString suffix = QStringLiteral(".font");
      if (bytes.startsWith("OTTO")) {
        suffix = QStringLiteral(".otf");
      } else if (bytes.size() >= 4
          && static_cast<unsigned char>(bytes.at(0)) == 0
          && static_cast<unsigned char>(bytes.at(1)) == 1
          && static_cast<unsigned char>(bytes.at(2)) == 0
          && static_cast<unsigned char>(bytes.at(3)) == 0) {
        suffix = QStringLiteral(".ttf");
      }
      auto file = QSharedPointer<QTemporaryFile>::create(
          QDir::tempPath() + QStringLiteral("/qtedm-font-XXXXXX") + suffix);
      if (file->open()
          && file->write(bytes) == bytes.size()
          && file->flush()) {
        fontId = QFontDatabase::addApplicationFont(file->fileName());
        if (fontId != -1) {
          fontFiles.insert(key, file);
        } else {
          qWarning() << "Unable to register temporary QtEDM font"
                     << file->fileName();
        }
      }
    }
    fontIds.insert(key, fontId);
  }

  QFont font;
  bool loadedFamily = false;
  if (fontId != -1) {
    const QStringList families = QFontDatabase::applicationFontFamilies(
        fontId);
    if (!families.isEmpty()) {
      font = QFont(families.first());
      loadedFamily = true;
    } else {
      qWarning() << "Registered QtEDM font has no available family"
                 << fontId;
    }
  }

  if (!loadedFamily) {
    const QFontDatabase::SystemFont fallback =
        styleHint == QFont::TypeWriter ? QFontDatabase::FixedFont
                                       : QFontDatabase::GeneralFont;
    font = QFontDatabase::systemFont(fallback);
  }

  font.setStyleHint(styleHint, strategy);
  font.setStyleStrategy(strategy);
  font.setFixedPitch(fixedPitch);
  font.setPixelSize(pixelSize);
  font.setWeight(weight);
  font.setBold(weight >= QFont::DemiBold);
  return font;
}

QFont loadBitstreamCharterBold(int pixelSize)
{
  return loadEmbeddedFont(kBitstreamCharterBoldFontData,
      kBitstreamCharterBoldFontSize, pixelSize, QFont::Serif, false,
      QFont::Bold, QFont::PreferDefault);
}

int resolvedPointSize(const QFont &font)
{
  const QFontInfo info(font);
  if (info.pointSize() > 0) {
    return info.pointSize();
  }
  if (info.pointSizeF() > 0.0) {
    return static_cast<int>(info.pointSizeF() + 0.5);
  }
  return 0;
}

int resolvedPixelSize(const QFont &font)
{
  const QFontInfo info(font);
  if (info.pixelSize() > 0) {
    return info.pixelSize();
  }
  return 0;
}

bool isBitstreamCharterXLFD(const QString &key, int *pixelSize)
{
  if (!key.startsWith(QStringLiteral("-bitstream-charter-bold-r-normal--"))) {
    return false;
  }

  const QStringList parts = key.split('-', Qt::KeepEmptyParts);
  if (parts.size() < 15) {
    return false;
  }

  if (parts.at(1) != QLatin1String("bitstream") ||
      parts.at(2) != QLatin1String("charter") ||
      parts.at(3) != QLatin1String("bold") ||
      parts.at(4) != QLatin1String("r") ||
      parts.at(5) != QLatin1String("normal")) {
    return false;
  }

  bool ok = false;
  const int value = parts.at(7).toInt(&ok);
  if (!ok || value <= 0) {
    return false;
  }

  if (pixelSize) {
    *pixelSize = value;
  }
  return true;
}

struct WidgetDMAliasEntry {
  const char *alias;
  const char *fixedKey;
  int pixelSize;
};

const WidgetDMAliasEntry kWidgetDMAliasEntries[] = {
    {"widgetDM_4", "miscFixed8", 4},
    {"widgetDM_6", "miscFixed8", 6},
    {"widgetDM_8", "miscFixed9", 8},
    {"widgetDM_10", "miscFixed10", 10},
    {"widgetDM_12", "miscFixed7x13", 12},
    {"widgetDM_14", "miscFixed7x14", 14},
    {"widgetDM_16", "miscFixed9x15", 16},
    {"widgetDM_18", "sonyFixed8x16", 18},
    {"widgetDM_20", "miscFixed10x20", 20},
    {"widgetDM_22", "sonyFixed12x24", 22},
    {"widgetDM_24", "sonyFixed12x24", 24},
    {"widgetDM_30", "adobeTimes18", 30},
    {"widgetDM_36", "adobeHelvetica24", 36},
    {"widgetDM_40", "adobeHelveticaBold24", 40},
    {"widgetDM_48", "adobeHelveticaBold24", 48},
    {"widgetDM_60", "adobeHelveticaBold24", 60},
};

WidgetDMAliasMode gAliasMode = WidgetDMAliasMode::kFixed;

void applyWidgetDMAliasMode(QHash<QString, QFont> &fonts,
    WidgetDMAliasMode mode)
{
  for (const WidgetDMAliasEntry &entry : kWidgetDMAliasEntries) {
    const QString aliasKey = QString::fromLatin1(entry.alias);
    fonts.remove(aliasKey);

    QFont font;
    if (mode == WidgetDMAliasMode::kFixed) {
      const QString baseKey = QString::fromLatin1(entry.fixedKey);
      font = fonts.value(baseKey);
    } else {
      font = loadBitstreamCharterBold(entry.pixelSize);
      if (font.family().isEmpty()) {
        const QString baseKey = QString::fromLatin1(entry.fixedKey);
        font = fonts.value(baseKey);
      }
    }

    if (!font.family().isEmpty()) {
      fonts.insert(aliasKey, font);
    }
  }
}

bool smallestAliasFontAtLeast(int size, QFont *font)
{
  QFont bestFont;
  int bestPixelSize = 0;

  for (const WidgetDMAliasEntry &entry : kWidgetDMAliasEntries) {
    const QFont candidate =
        LegacyFonts::font(QString::fromLatin1(entry.alias));
    if (candidate.family().isEmpty()) {
      continue;
    }
    const int candidatePixelSize = resolvedPixelSize(candidate);
    if (candidatePixelSize < size) {
      continue;
    }
    if (bestPixelSize == 0 || candidatePixelSize < bestPixelSize) {
      bestFont = candidate;
      bestPixelSize = candidatePixelSize;
    }
  }

  if (bestPixelSize <= 0 || !font) {
    return false;
  }
  *font = bestFont;
  return true;
}

QFont scalableFallbackFont(const QFont &basis, int size)
{
  QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
  if (font.family().isEmpty()) {
    font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  }
  if (font.family().isEmpty()) {
    font = basis;
  }

  font.setFixedPitch(basis.fixedPitch());
  font.setStyleHint(basis.fixedPitch() ? QFont::TypeWriter
                                       : basis.styleHint(),
      QFont::PreferOutline);
  font.setStyleStrategy(QFont::PreferOutline);
  font.setWeight(basis.weight());
  font.setBold(basis.bold());
  font.setItalic(basis.italic());
  font.setUnderline(basis.underline());
  font.setStrikeOut(basis.strikeOut());
  font.setPixelSize(size);
  return font;
}

QHash<QString, QFont> &fontCache()
{
  static QHash<QString, QFont> fonts;
  return fonts;
}

const QStringList &baseFontKeys()
{
  static const QStringList keys = {
      QStringLiteral("miscFixed8"),
      QStringLiteral("miscFixed9"),
      QStringLiteral("miscFixed10"),
      QStringLiteral("miscFixed13"),
      QStringLiteral("miscFixed7x13"),
      QStringLiteral("miscFixed7x14"),
      QStringLiteral("miscFixed9x15"),
      QStringLiteral("sonyFixed8x16"),
      QStringLiteral("miscFixed10x20"),
      QStringLiteral("sonyFixed12x24"),
      QStringLiteral("adobeTimes18"),
      QStringLiteral("adobeHelvetica24"),
      QStringLiteral("adobeHelveticaBold24"),
  };
  return keys;
}

QFont loadBaseFont(const QString &key)
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
  struct FontSpec {
    const char *key;
    const char *family;
    int pixelSize;
    QFont::StyleHint styleHint;
    bool fixedPitch;
    QFont::Weight weight;
    int stretch;
  };
  static const FontSpec fontSpecs[] = {
      {"miscFixed8", "Courier New", 8, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"miscFixed9", "Courier New", 9, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"miscFixed10", "Courier New", 10, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"miscFixed13", "Courier New", 13, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"miscFixed7x13", "Courier New", 13, QFont::TypeWriter, true,
       QFont::Normal, 90},
      {"miscFixed7x14", "Courier New", 14, QFont::TypeWriter, true,
       QFont::Normal, 90},
      {"miscFixed9x15", "Courier New", 15, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"sonyFixed8x16", "Courier New", 16, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"miscFixed10x20", "Courier New", 20, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"sonyFixed12x24", "Courier New", 24, QFont::TypeWriter, true,
       QFont::Normal, 100},
      {"adobeTimes18", "Times New Roman", 25, QFont::Serif, false,
       QFont::Normal, 100},
      {"adobeHelvetica24", "Arial", 34, QFont::SansSerif, false,
       QFont::Normal, 100},
      {"adobeHelveticaBold24", "Arial", 34, QFont::SansSerif, false,
       QFont::Bold, 100},
  };
  for (const FontSpec &spec : fontSpecs) {
    if (key == QLatin1String(spec.key)) {
      return loadSystemFont(spec.family, spec.pixelSize, spec.styleHint,
          spec.fixedPitch, spec.weight, spec.stretch);
    }
  }
#else
  struct FontSpec {
    const char *key;
    const unsigned char *data;
    std::size_t size;
    int pixelSize;
    QFont::StyleHint styleHint;
    bool fixedPitch;
    QFont::Weight weight;
  };
  static const FontSpec fontSpecs[] = {
      {"miscFixed8", kMiscFixed8FontData, kMiscFixed8FontSize, 8,
       QFont::TypeWriter, true, QFont::Normal},
      {"miscFixed9", kMiscFixed9FontData, kMiscFixed9FontSize, 9,
       QFont::TypeWriter, true, QFont::Normal},
      {"miscFixed10", kMiscFixed10FontData, kMiscFixed10FontSize, 10,
       QFont::TypeWriter, true, QFont::Normal},
      {"miscFixed13", kMiscFixed13FontData, kMiscFixed13FontSize, 13,
       QFont::TypeWriter, true, QFont::Normal},
      {"miscFixed7x13", kMiscFixed7x13FontData, kMiscFixed7x13FontSize, 13,
       QFont::TypeWriter, true, QFont::Normal},
      {"miscFixed7x14", kMiscFixed7x14FontData, kMiscFixed7x14FontSize, 14,
       QFont::TypeWriter, true, QFont::Normal},
      {"miscFixed9x15", kMiscFixed9x15FontData, kMiscFixed9x15FontSize, 15,
       QFont::TypeWriter, true, QFont::Normal},
      {"sonyFixed8x16", kSonyFixed8x16FontData, kSonyFixed8x16FontSize, 16,
       QFont::TypeWriter, true, QFont::Normal},
      {"miscFixed10x20", kMiscFixed10x20FontData, kMiscFixed10x20FontSize,
       20, QFont::TypeWriter, true, QFont::Normal},
      {"sonyFixed12x24", kSonyFixed12x24FontData, kSonyFixed12x24FontSize,
       24, QFont::TypeWriter, true, QFont::Normal},
      {"adobeTimes18", kAdobeTimes18FontData, kAdobeTimes18FontSize, 25,
       QFont::Serif, false, QFont::Normal},
      {"adobeHelvetica24", kAdobeHelvetica24FontData,
       kAdobeHelvetica24FontSize, 34, QFont::SansSerif, false,
       QFont::Normal},
      {"adobeHelveticaBold24", kAdobeHelveticaBold24FontData,
       kAdobeHelveticaBold24FontSize, 34, QFont::SansSerif, false,
       QFont::Bold},
  };
  for (const FontSpec &spec : fontSpecs) {
    if (key == QLatin1String(spec.key)) {
      return loadEmbeddedFont(spec.data, spec.size, spec.pixelSize,
          spec.styleHint, spec.fixedPitch, spec.weight,
          QFont::PreferBitmap);
    }
  }
#endif
  return QFont();
}

} // namespace

namespace LegacyFonts {

const QHash<QString, QFont> &all()
{
  QHash<QString, QFont> &fonts = fontCache();
  for (const QString &key : baseFontKeys()) {
    font(key);
  }
  applyWidgetDMAliasMode(fonts, gAliasMode);
  return fonts;
}

QFont font(const QString &key)
{
  QHash<QString, QFont> &fonts = fontCache();
  const auto it = fonts.constFind(key);
  if (it != fonts.constEnd()) {
    return it.value();
  }

  if (baseFontKeys().contains(key)) {
    const QFont base = loadBaseFont(key);
    fonts.insert(key, base);
    return base;
  }

  for (const WidgetDMAliasEntry &entry : kWidgetDMAliasEntries) {
    if (key != QLatin1String(entry.alias)) {
      continue;
    }
    const QFont alias = gAliasMode == WidgetDMAliasMode::kScalable
        ? loadBitstreamCharterBold(entry.pixelSize)
        : font(QString::fromLatin1(entry.fixedKey));
    fonts.insert(key, alias);
    return alias;
  }

  int pixelSize = 0;
  if (isBitstreamCharterXLFD(key, &pixelSize)) {
    const QFont charter = loadBitstreamCharterBold(pixelSize);
    if (!charter.family().isEmpty()) {
      fonts.insert(key, charter);
      return charter;
    }
  }

  return QFont();
}

QFont fontOrDefault(const QString &key, const QFont &fallback)
{
  const QFont candidate = font(key);
  if (!candidate.family().isEmpty()) {
    return candidate;
  }
  return fallback;
}

QFont fontForLegacySize(const QFont &basis, int size)
{
  if (size <= 0) {
    return basis;
  }

  QFont alias;
  if (smallestAliasFontAtLeast(size, &alias)) {
    return alias;
  }

  QFont requested = basis;
  if (basis.pixelSize() > 0 || resolvedPixelSize(basis) > 0) {
    requested.setPixelSize(size);
    if (resolvedPixelSize(requested) >= size) {
      return requested;
    }
  }

  requested = basis;
  requested.setPointSize(size);
  if (resolvedPointSize(requested) >= size) {
    return requested;
  }

  return scalableFallbackFont(basis, size);
}

void setWidgetDMAliasMode(WidgetDMAliasMode mode)
{
  if (gAliasMode == mode) {
    return;
  }

  QHash<QString, QFont> &fonts = fontCache();
  for (const WidgetDMAliasEntry &entry : kWidgetDMAliasEntries) {
    fonts.remove(QString::fromLatin1(entry.alias));
  }
  gAliasMode = mode;
}

WidgetDMAliasMode widgetDMAliasMode()
{
  return gAliasMode;
}

} // namespace LegacyFonts
