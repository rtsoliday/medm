#include "text_entry_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

#include <QByteArray>
#include <QDebug>
#include <QMessageBox>

#include <cvtFast.h>
#include <db_access.h>

#include "audit_logger.h"
#include "channel_access_context.h"
#include "pv_channel_manager.h"
#include "runtime_utils.h"
#include "startup_timing.h"
#include "statistics_tracker.h"
#include "text_entry_element.h"
#include "text_format_utils.h"

namespace {

/* MEDM tells the operator when it refuses an entry (its "Invalid value"
 * warning); a refusal that only reached stderr looked like a lost write.
 * The box is not modal, so updates keep running behind it. */
void showInvalidValueWarning(QWidget *anchor, const QString &channel,
    const QString &text)
{
  QWidget *parent = anchor ? anchor->window() : nullptr;
  auto *box = new QMessageBox(parent);
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setIcon(QMessageBox::Warning);
  box->setWindowTitle(QStringLiteral("Invalid Value"));
  box->setTextFormat(Qt::PlainText);
  box->setText(QStringLiteral("Invalid value:\n  Name: %1\n  Value: \"%2\"")
      .arg(channel, text));
  box->setStandardButtons(QMessageBox::Ok);
  box->setModal(false);
  box->show();
}

using RuntimeUtils::kInvalidSeverity;
using RuntimeUtils::isNumericFieldType;
using TextFormatUtils::formatHex;
using TextFormatUtils::formatNonFinite;
using TextFormatUtils::formatOctal;
using TextFormatUtils::kMaxTextField;
using TextFormatUtils::kPi;
using TextFormatUtils::localCvtDoubleToExpNotationString;
using TextFormatUtils::makeSexagesimal;
using TextFormatUtils::saturatedLongFromDouble;

bool parseSexagesimalField(const char *text, char delimiter, int &sign,
    const char *&next, double &value)
{
  sign = 0;
  value = 0.0;
  next = text;

  while (*next == ' ' || *next == '\t') {
    ++next;
  }

  if (*next == '+' || *next == '-') {
    sign = (*next == '-') ? -1 : 1;
    ++next;
    while (*next == ' ' || *next == '\t') {
      ++next;
    }
    if (*next == '+' || *next == '-') {
      return false;
    }
  }

  if (*next == delimiter) {
    ++next;
    while (*next == ' ' || *next == '\t') {
      ++next;
    }
    return true;
  }

  char *end = nullptr;
  value = std::strtod(next, &end);
  if (end == next) {
    return false;
  }
  value = std::abs(value);
  next = end;

  while (*next == ' ' || *next == '\t') {
    ++next;
  }
  if (*next == delimiter) {
    ++next;
    while (*next == ' ' || *next == '\t') {
      ++next;
    }
  }

  return true;
}

} // namespace

TextEntryRuntime::TextEntryRuntime(TextEntryElement *element)
  : QObject(element)
  , element_(element)
{
  if (element_) {
    channelName_ = element_->channel().trimmed();
  }
}

TextEntryRuntime::~TextEntryRuntime()
{
  stop();
}

void TextEntryRuntime::start()
{
  if (started_ || !element_) {
    return;
  }

  const QString initialChannel = element_->channel().trimmed();
  const bool needsCa = parsePvName(initialChannel).protocol == PvProtocol::kCa;
  if (needsCa) {
    ChannelAccessContext &context = ChannelAccessContext::instance();
    context.ensureInitializedForProtocol(PvProtocol::kCa);
    if (!context.isInitialized()) {
      qWarning() << "Channel Access context not available";
      return;
    }
  }

  resetRuntimeState();
  started_ = true;
  StatisticsTracker::instance().registerDisplayObjectStarted();

  channelName_ = element_->channel().trimmed();
  element_->setActivationCallback([this](const QString &text) {
    handleActivation(text);
  });

  if (channelName_.isEmpty()) {
    return;
  }

  requestedType_ = DBR_TIME_DOUBLE;
  requestedCount_ = 0;

  auto &mgr = PvChannelManager::instance();
  subscription_ = mgr.subscribe(
      channelName_,
      requestedType_,
      requestedCount_,
      [this](const SharedChannelData &data) { handleChannelData(data); },
      [this](bool connected, const SharedChannelData &data) {
        handleChannelConnection(connected, data);
      },
      [this](bool canRead, bool canWrite) { handleAccessRights(canRead, canWrite); });
}

void TextEntryRuntime::stop()
{
  if (!started_) {
    return;
  }

  started_ = false;
  StatisticsTracker::instance().registerDisplayObjectStopped();
  subscription_.reset();
  if (element_) {
    element_->setActivationCallback(std::function<void(const QString &)>());
  }
  resetRuntimeState();
}

void TextEntryRuntime::resetRuntimeState()
{
  connected_ = false;
  fieldType_ = -1;
  elementCount_ = 1;
  valueKind_ = ValueKind::kNone;
  lastNumericValue_ = 0.0;
  hasNumericValue_ = false;
  lastStringValue_.clear();
  hasStringValue_ = false;
  lastEnumValue_ = 0;
  lastSeverity_ = 0;
  enumStrings_.clear();
  channelPrecision_ = -1;
  controlLow_ = 0.0;
  controlHigh_ = 0.0;
  hasControlLimits_ = false;
  lastWriteAccess_ = false;
  initialUpdateTracked_ = false;

  invokeOnElement([](TextEntryElement *element) {
    element->clearRuntimeState();
  });
}

void TextEntryRuntime::resubscribe(int requestedType, long elementCount)
{
  if (!started_) {
    return;
  }

  requestedType_ = requestedType;
  requestedCount_ = elementCount;
  subscription_.reset();

  auto &mgr = PvChannelManager::instance();
  subscription_ = mgr.subscribe(
      channelName_,
      requestedType_,
      requestedCount_,
      [this](const SharedChannelData &data) { handleChannelData(data); },
      [this](bool connected, const SharedChannelData &data) {
        handleChannelConnection(connected, data);
      },
      [this](bool canRead, bool canWrite) { handleAccessRights(canRead, canWrite); });
}

void TextEntryRuntime::handleChannelConnection(bool connected,
    const SharedChannelData &data)
{
  if (!started_) {
    return;
  }

  auto &stats = StatisticsTracker::instance();

  if (connected) {
    const bool wasConnected = connected_;
    connected_ = true;
    if (!wasConnected) {
      stats.registerChannelConnected();
    }

    fieldType_ = data.nativeFieldType;
    elementCount_ = std::max<long>(data.nativeElementCount, 1);

    int desiredType = DBR_TIME_DOUBLE;
    long desiredCount = 1;
    switch (fieldType_) {
    case DBR_STRING:
      valueKind_ = ValueKind::kString;
      desiredType = DBR_TIME_STRING;
      desiredCount = 1;
      break;
    case DBR_ENUM:
      valueKind_ = ValueKind::kEnum;
      desiredType = DBR_TIME_ENUM;
      desiredCount = 1;
      break;
    case DBR_CHAR:
      if (elementCount_ > 1) {
        valueKind_ = ValueKind::kCharArray;
      } else {
        valueKind_ = ValueKind::kNumeric;
      }
      desiredType = DBR_TIME_CHAR;
      desiredCount = elementCount_;
      break;
    default:
      valueKind_ = ValueKind::kNumeric;
      desiredType = DBR_TIME_DOUBLE;
      desiredCount = 1;
      break;
    }

    if (valueKind_ == ValueKind::kNumeric && !isNumericFieldType(fieldType_)) {
      valueKind_ = ValueKind::kString;
    }

    if (desiredType != requestedType_ || desiredCount != requestedCount_) {
      resubscribe(desiredType, desiredCount);
      return;
    }

    enumStrings_ = data.enumStrings;
    if (data.hasPrecision) {
      channelPrecision_ = data.precision;
    }
    if (data.hasControlInfo) {
      controlLow_ = data.lopr;
      controlHigh_ = data.hopr;
      hasControlLimits_ = std::isfinite(controlLow_)
          && std::isfinite(controlHigh_);
      const double low = controlLow_;
      const double high = controlHigh_;
      const int precision = data.precision;
      invokeOnElement([low, high, precision](TextEntryElement *element) {
        element->setRuntimeLimits(low, high);
        element->setRuntimePrecision(precision);
      });
    }

    invokeOnElement([](TextEntryElement *element) {
      element->setRuntimeConnected(true);
    });
  } else {
    const bool wasConnected = connected_;
    connected_ = false;
    if (wasConnected) {
      stats.registerChannelDisconnected();
    }
    lastWriteAccess_ = false;
    hasNumericValue_ = false;
    hasStringValue_ = false;
    invokeOnElement([](TextEntryElement *element) {
      element->setRuntimeConnected(false);
      element->setRuntimeWriteAccess(false);
      element->setRuntimeSeverity(kInvalidSeverity);
      element->setRuntimeText(QString());
    });
  }
}

void TextEntryRuntime::handleChannelData(const SharedChannelData &data)
{
  if (!started_) {
    return;
  }

  if (data.isString) {
    lastStringValue_ = data.stringValue;
    hasStringValue_ = true;
    hasNumericValue_ = false;
    lastSeverity_ = data.severity;
  } else if (data.isEnum) {
    lastEnumValue_ = static_cast<short>(data.enumValue);
    lastNumericValue_ = data.numericValue;
    hasNumericValue_ = true;
    hasStringValue_ = false;
    lastSeverity_ = data.severity;
  } else if (data.isCharArray) {
    lastStringValue_ = formatCharArray(data.charArrayValue);
    hasStringValue_ = !lastStringValue_.isEmpty();
    hasNumericValue_ = data.isNumeric;
    if (hasNumericValue_) {
      lastNumericValue_ = data.numericValue;
    }
    lastSeverity_ = data.severity;
  } else if (data.isNumeric) {
    lastNumericValue_ = data.numericValue;
    hasNumericValue_ = true;
    hasStringValue_ = false;
    lastSeverity_ = data.severity;
  } else {
    return;
  }

  if (!data.enumStrings.isEmpty() && enumStrings_ != data.enumStrings) {
    enumStrings_ = data.enumStrings;
  }

  if (data.hasControlInfo) {
    channelPrecision_ = data.precision;
    controlLow_ = data.lopr;
    controlHigh_ = data.hopr;
    hasControlLimits_ = std::isfinite(controlLow_)
        && std::isfinite(controlHigh_);
    const double low = controlLow_;
    const double high = controlHigh_;
    const int precision = data.precision;
    invokeOnElement([low, high, precision](TextEntryElement *element) {
      element->setRuntimeLimits(low, high);
      element->setRuntimePrecision(precision);
    });
  }

  auto &stats = StatisticsTracker::instance();
  stats.registerUpdateRequest(true);
  stats.registerUpdateExecuted();

  if (!initialUpdateTracked_) {
    auto &tracker = StartupUiSettlingTracker::instance();
    if (tracker.enabled()) {
      tracker.recordInitialUpdateQueued();
    }
  }

  updateElementDisplay();
}

void TextEntryRuntime::handleAccessRights(bool /*canRead*/, bool canWrite)
{
  if (!started_) {
    return;
  }
  if (canWrite == lastWriteAccess_) {
    return;
  }
  lastWriteAccess_ = canWrite;
  invokeOnElement([canWrite](TextEntryElement *element) {
    element->setRuntimeWriteAccess(canWrite);
  });
}

void TextEntryRuntime::handleActivation(const QString &text)
{
  if (!started_ || !connected_ || !lastWriteAccess_) {
    return;
  }

  const QString rawText = text;
  const QString trimmed = text.trimmed();

  switch (valueKind_) {
  case ValueKind::kString: {
    if (!PvChannelManager::instance().putValue(channelName_, rawText, false)) {
      qWarning() << "Failed to write Text Entry value" << rawText << "to"
                 << channelName_;
      return;
    }
    AuditLogger::instance().logPut(channelName_, rawText,
        QStringLiteral("TextEntry"));
    break;
  }
  case ValueKind::kCharArray: {
    if (element_ && element_->format() == TextMonitorFormat::kString) {
      QByteArray bytes;
      if (!parseCharArrayInput(rawText, bytes)) {
        qWarning() << "Text Entry char array parse failed for" << channelName_
                   << "value" << rawText;
        showInvalidValueWarning(element_, channelName_, rawText);
        return;
      }
      if (!PvChannelManager::instance().putCharArrayValue(channelName_,
          bytes, false)) {
        qWarning() << "Failed to write Text Entry value" << rawText << "to"
                   << channelName_;
        return;
      }
      AuditLogger::instance().logPut(channelName_, rawText,
          QStringLiteral("TextEntry"));
    } else {
      double numeric = 0.0;
      if (!parseNumericInput(trimmed, numeric)) {
        qWarning() << "Text Entry numeric parse failed for" << channelName_
                   << "value" << trimmed;
        showInvalidValueWarning(element_, channelName_, trimmed);
        return;
      }
      if (!PvChannelManager::instance().putValue(channelName_, numeric, false)) {
        qWarning() << "Failed to write Text Entry value" << trimmed << "to"
                   << channelName_;
        return;
      }
      AuditLogger::instance().logPut(channelName_, numeric,
          QStringLiteral("TextEntry"));
    }
    break;
  }
  case ValueKind::kEnum: {
    short enumValue = 0;
    if (!parseEnumInput(trimmed, enumValue)) {
      qWarning() << "Text Entry enum parse failed for" << channelName_
                 << "value" << trimmed;
      showInvalidValueWarning(element_, channelName_, trimmed);
      return;
    }
    if (!PvChannelManager::instance().putValue(channelName_,
        static_cast<dbr_enum_t>(enumValue), false)) {
      qWarning() << "Failed to write Text Entry value" << trimmed << "to"
                 << channelName_;
      return;
    }
    AuditLogger::instance().logPut(channelName_, static_cast<int>(enumValue),
        QStringLiteral("TextEntry"));
    break;
  }
  case ValueKind::kNumeric:
  case ValueKind::kNone:
  default: {
    double numeric = 0.0;
    if (!parseNumericInput(trimmed, numeric)) {
      qWarning() << "Text Entry numeric parse failed for" << channelName_
                 << "value" << trimmed;
      showInvalidValueWarning(element_, channelName_, trimmed);
      return;
    }
    if (!PvChannelManager::instance().putValue(channelName_, numeric, false)) {
      qWarning() << "Failed to write Text Entry value" << trimmed << "to"
                 << channelName_;
      return;
    }
    AuditLogger::instance().logPut(channelName_, numeric,
        QStringLiteral("TextEntry"));
    break;
  }
  }
}

void TextEntryRuntime::updateElementDisplay()
{
  if (!element_) {
    return;
  }
  if (!connected_) {
    invokeOnElement([](TextEntryElement *element) {
      element->setRuntimeConnected(false);
      element->setRuntimeSeverity(kInvalidSeverity);
      element->setRuntimeText(QString());
    });
    return;
  }

  QString displayText;
  switch (valueKind_) {
  case ValueKind::kString:
    displayText = lastStringValue_;
    break;
  case ValueKind::kEnum:
    if (!enumStrings_.isEmpty()) {
      int index = static_cast<int>(lastEnumValue_);
      if (index >= 0 && index < enumStrings_.size()) {
        displayText = enumStrings_.at(index);
      }
    }
    if (displayText.isEmpty() && hasNumericValue_) {
      displayText = formatNumeric(lastNumericValue_, resolvedPrecision());
    }
    break;
  case ValueKind::kCharArray:
    if (element_->format() == TextMonitorFormat::kString) {
      displayText = lastStringValue_;
    } else if (hasNumericValue_) {
      displayText = formatNumeric(lastNumericValue_, resolvedPrecision());
    }
    break;
  case ValueKind::kNumeric:
  case ValueKind::kNone:
  default:
    if (hasNumericValue_) {
      displayText = formatNumeric(lastNumericValue_, resolvedPrecision());
    }
    break;
  }

  const short severity = lastSeverity_;
  const bool needsInitialMark = !initialUpdateTracked_;
  invokeOnElement([displayText, severity, needsInitialMark, this](TextEntryElement *element) {
    element->setRuntimeConnected(true);
    element->setRuntimeSeverity(severity);
    element->setRuntimeText(displayText);
    if (needsInitialMark && !initialUpdateTracked_) {
      auto &tracker = StartupUiSettlingTracker::instance();
      if (tracker.enabled()) {
        tracker.recordInitialUpdateApplied();
      }
      initialUpdateTracked_ = true;
    }
  });
}

int TextEntryRuntime::resolvedPrecision() const
{
  if (!element_) {
    return 0;
  }
  if (element_->precisionSource() == PvLimitSource::kChannel
      && channelPrecision_ >= 0) {
    return std::clamp(channelPrecision_, 0, 17);
  }
  return std::clamp(element_->precisionDefault(), 0, 17);
}

QString TextEntryRuntime::formatNumeric(double value, int precision) const
{
  if (!element_) {
    return QString();
  }
  if (!std::isfinite(value)) {
    return formatNonFinite(value);
  }

  unsigned short epicsPrecision = static_cast<unsigned short>(precision);
  char buffer[kMaxTextField];
  buffer[0] = '\0';

  switch (element_->format()) {
  case TextMonitorFormat::kDecimal:
  case TextMonitorFormat::kString:
    cvtDoubleToString(value, buffer, epicsPrecision);
    break;
  case TextMonitorFormat::kExponential:
    std::snprintf(buffer, sizeof(buffer), "%.*e", epicsPrecision, value);
    break;
  case TextMonitorFormat::kEngineering:
    localCvtDoubleToExpNotationString(value, buffer, epicsPrecision);
    break;
  case TextMonitorFormat::kCompact:
    cvtDoubleToCompactString(value, buffer, epicsPrecision);
    break;
  case TextMonitorFormat::kTruncated:
    cvtLongToString(saturatedLongFromDouble(value), buffer);
    break;
  case TextMonitorFormat::kHexadecimal:
    return formatHex(saturatedLongFromDouble(value, true));
  case TextMonitorFormat::kOctal:
    return formatOctal(saturatedLongFromDouble(value, true));
  case TextMonitorFormat::kSexagesimal:
    return makeSexagesimal(value, epicsPrecision);
  case TextMonitorFormat::kSexagesimalHms:
    return makeSexagesimal(value * 12.0 / kPi, epicsPrecision);
  case TextMonitorFormat::kSexagesimalDms:
    return makeSexagesimal(value * 180.0 / kPi, epicsPrecision);
  }

  return QString::fromLatin1(buffer);
}

QString TextEntryRuntime::formatCharArray(const QByteArray &bytes) const
{
  if (bytes.isEmpty()) {
    return QString();
  }
  int nullIndex = bytes.indexOf('\0');
  if (nullIndex >= 0) {
    return QString::fromLatin1(bytes.constData(), nullIndex);
  }
  return QString::fromLatin1(bytes);
}

bool TextEntryRuntime::parseNumericInput(const QString &text,
    double &value) const
{
  QString trimmed = text.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }

  bool ok = false;
  auto format = element_ ? element_->format() : TextMonitorFormat::kDecimal;

  /* As MEDM's text entry, a short or long channel takes only a whole
   * number (or 0x hexadecimal) in every format but hexadecimal and octal:
   * "2.9" is refused instead of written and truncated to 2 by the IOC. */
  if ((fieldType_ == DBR_SHORT || fieldType_ == DBR_LONG)
      && format != TextMonitorFormat::kHexadecimal
      && format != TextMonitorFormat::kOctal) {
    if (trimmed.size() > 2
        && trimmed.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
      value = TextFormatUtils::integerInputValue(
          trimmed.mid(2).toLongLong(&ok, 16), true);
      return ok;
    }
    const qlonglong integer = trimmed.toLongLong(&ok, 10);
    if (!ok) {
      return false;
    }
    value = TextFormatUtils::integerInputValue(integer, true);
    return true;
  }

  switch (format) {
  case TextMonitorFormat::kHexadecimal:
    value = TextFormatUtils::integerInputValue(trimmed.toLongLong(&ok, 16),
        fieldType_ == DBR_SHORT || fieldType_ == DBR_LONG);
    return ok;
  case TextMonitorFormat::kOctal:
    value = TextFormatUtils::integerInputValue(trimmed.toLongLong(&ok, 8),
        fieldType_ == DBR_SHORT || fieldType_ == DBR_LONG);
    return ok;
  case TextMonitorFormat::kSexagesimal:
    if (!parseSexagesimal(trimmed, value)) {
      return false;
    }
    return std::isfinite(value);
  case TextMonitorFormat::kSexagesimalHms:
    if (!parseSexagesimal(trimmed, value)) {
      return false;
    }
    value *= kPi / 12.0;
    return std::isfinite(value);
  case TextMonitorFormat::kSexagesimalDms:
    if (!parseSexagesimal(trimmed, value)) {
      return false;
    }
    value *= kPi / 180.0;
    return std::isfinite(value);
  case TextMonitorFormat::kTruncated:
  case TextMonitorFormat::kCompact:
  case TextMonitorFormat::kEngineering:
  case TextMonitorFormat::kExponential:
  case TextMonitorFormat::kDecimal:
  case TextMonitorFormat::kString:
  default:
    break;
  }

  value = trimmed.toDouble(&ok);
  if (ok) {
    return std::isfinite(value);
  }

  /* MEDM reads "0x" input as hexadecimal in any format and puts it to a
   * short or long as a DBR_LONG, so 0xfffffffc is -4 there too. */
  if (trimmed.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
    value = TextFormatUtils::integerInputValue(
        trimmed.mid(2).toLongLong(&ok, 16),
        fieldType_ == DBR_SHORT || fieldType_ == DBR_LONG);
    if (ok) {
      return true;
    }
  }

  value = trimmed.toDouble(&ok);
  return ok && std::isfinite(value);
}

bool TextEntryRuntime::parseSexagesimal(const QString &text,
    double &value) const
{
  const QByteArray bytes = text.toLatin1();
  const char *ptr = bytes.constData();
  if (!ptr) {
    return false;
  }

  while (*ptr == ' ' || *ptr == '\t') {
    ++ptr;
  }
  if (*ptr == '\0') {
    return false;
  }

  int sign = 0;
  int newSign = 0;
  double total = 0.0;
  double minutes = 0.0;
  double seconds = 0.0;

  if (!parseSexagesimalField(ptr, ':', sign, ptr, total)) {
    return false;
  }

  if (total == std::floor(total)
      && parseSexagesimalField(ptr, ':', newSign, ptr, minutes)) {
    if ((newSign != 0) && ((sign != 0) || (total != 0.0))) {
      return false;
    }
    if (sign == 0) {
      sign = newSign;
    }
    if (minutes >= 60.0) {
      return false;
    }
    total += minutes / 60.0;

    if (minutes == std::floor(minutes)
        && parseSexagesimalField(ptr, ' ', newSign, ptr, seconds)) {
      if ((newSign != 0) && ((sign != 0) || (total != 0.0))) {
        return false;
      }
      if (sign == 0) {
        sign = newSign;
      }
      if (seconds >= 60.0) {
        return false;
      }
      total += seconds / 3600.0;
    }
  }

  while (*ptr == ' ' || *ptr == '\t') {
    ++ptr;
  }
  if (*ptr != '\0') {
    return false;
  }

  value = (sign < 0) ? -total : total;
  if (hasControlLimits_) {
    const double range = controlHigh_ - controlLow_;
    if (std::abs(range - 24.0) < 1e-12 || std::abs(range - 360.0) < 1e-12) {
      value -= std::floor((value - controlLow_) / range) * range;
    }
  }
  return true;
}

bool TextEntryRuntime::parseEnumInput(const QString &text, short &value) const
{
  QString trimmed = text.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }

  for (int i = 0; i < enumStrings_.size(); ++i) {
    if (trimmed == enumStrings_.at(i)) {
      value = static_cast<short>(i);
      return true;
    }
  }

  bool ok = false;
  qlonglong parsed = 0;
  auto format = element_ ? element_->format() : TextMonitorFormat::kDecimal;
  switch (format) {
  case TextMonitorFormat::kHexadecimal:
    parsed = trimmed.toLongLong(&ok, 16);
    break;
  case TextMonitorFormat::kOctal:
    parsed = trimmed.toLongLong(&ok, 8);
    break;
  default:
    parsed = trimmed.toLongLong(&ok, 10);
    if (!ok && trimmed.startsWith(QStringLiteral("0x"),
            Qt::CaseInsensitive)) {
      parsed = trimmed.mid(2).toLongLong(&ok, 16);
    }
    break;
  }
  if (!ok || parsed < 0
      || parsed > std::numeric_limits<dbr_enum_t>::max()) {
    return false;
  }
  if (!enumStrings_.isEmpty()
      && parsed >= static_cast<qlonglong>(enumStrings_.size())) {
    return false;
  }

  value = static_cast<short>(parsed);
  return true;
}

bool TextEntryRuntime::parseCharArrayInput(const QString &text,
    QByteArray &bytes) const
{
  QByteArray latin = text.toLatin1();
  const int count = static_cast<int>(elementCount_);
  if (count <= 0) {
    return false;
  }
  bytes.resize(count);
  std::memset(bytes.data(), 0, static_cast<size_t>(count));
  const qsizetype copyLen = std::min<qsizetype>(
      static_cast<qsizetype>(count), latin.size());
  std::memcpy(bytes.data(), latin.constData(), static_cast<size_t>(copyLen));
  if (copyLen < count) {
    bytes[static_cast<int>(copyLen)] = '\0';
  }
  return true;
}
