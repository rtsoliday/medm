#include "text_monitor_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <QByteArray>
#include <QDebug>

#include "channel_access_context.h"
#include "text_monitor_element.h"
#include "text_format_utils.h"
#include "pv_channel_manager.h"
#include "startup_timing.h"

#include <cvtFast.h>
#include <db_access.h>

namespace {
using TextFormatUtils::kMaxTextField;
constexpr short kInvalidAlarmSeverity = 3;
using TextFormatUtils::kMaxPrecision;
using TextFormatUtils::kPi;
using TextFormatUtils::clampPrecision;
using TextFormatUtils::localCvtDoubleToExpNotationString;
using TextFormatUtils::makeSexagesimal;
using TextFormatUtils::saturatedLongFromDouble;
using TextFormatUtils::formatHex;
using TextFormatUtils::formatNonFinite;
using TextFormatUtils::formatOctal;

} // namespace

TextMonitorRuntime::TextMonitorRuntime(TextMonitorElement *element)
  : QObject(element)
  , element_(element)
{
  if (element_) {
    channelName_ = element_->channel(0).trimmed();
  }
}

TextMonitorRuntime::~TextMonitorRuntime()
{
  stop();
}

void TextMonitorRuntime::start()
{
  if (started_ || !element_) {
    return;
  }

  const QString initialChannel = element_->channel(0).trimmed();
  const bool needsCa = parsePvName(initialChannel).protocol == PvProtocol::kCa;
  if (needsCa) {
    ChannelAccessContext::instance().ensureInitializedForProtocol(PvProtocol::kCa);
    if (!ChannelAccessContext::instance().isInitialized()) {
      qWarning() << "Channel Access context not available";
      return;
    }
  }

  started_ = true;
  resetRuntimeState();

  if (channelName_.isEmpty()) {
    return;
  }

  /* TextMonitor needs specific DBR types for proper display:
   * - DBR_TIME_STRING for string PVs
   * - DBR_TIME_ENUM for enum PVs (to get string representation)
   * - DBR_TIME_CHAR for char arrays (waveform strings)
   * - DBR_TIME_DOUBLE for numeric PVs
   *
   * We start with DBR_TIME_DOUBLE and will resubscribe if needed
   * once we know the native field type. Different DBR types create
   * different shared channels per the user's requirements. */
  subscribe(DBR_TIME_DOUBLE, 0);
}

void TextMonitorRuntime::subscribe(chtype type, long count)
{
  subscription_.reset();
  subscription_ = PvChannelManager::instance().subscribe(
      channelName_, type, count,
      [this](const SharedChannelData &data) {
        handleChannelData(data);
      },
      [this](bool conn, const SharedChannelData &data) {
        handleChannelConnection(conn, data);
      },
      [this](bool canRead, bool) {
        if (!connected_) {
          return;
        }
        readAccess_.setReadable(element_, canRead);
        if (!canRead) {
          hasNumericValue_ = false;
          hasStringValue_ = false;
          lastStringValue_.clear();
          if (element_) {
            element_->setRuntimeText(QString());
          }
        }
      });
}

void TextMonitorRuntime::stop()
{
  if (!started_) {
    return;
  }
  started_ = false;
  subscription_.reset();
  resetRuntimeState();
}

void TextMonitorRuntime::resetRuntimeState()
{
  readAccess_.reset();
  connected_ = false;
  valueKind_ = ValueKind::kNone;
  hasNumericValue_ = false;
  hasStringValue_ = false;
  lastEnumValue_ = 0;
  lastSeverity_ = 0;
  channelPrecision_ = -1;
  controlInfoApplied_ = false;
  lastLopr_ = 0.0;
  lastHopr_ = 0.0;
  nativeFieldType_ = -1;
  elementCount_ = 1;
  enumStrings_.clear();
  initialUpdateTracked_ = false;
  if (element_) {
    element_->setRuntimeConnected(false);
    element_->setRuntimeSeverity(0);
    element_->setRuntimeText(QString());
  }
}

chtype TextMonitorRuntime::determineSubscriptionType(short nativeFieldType,
    long elementCount) const
{
  switch (nativeFieldType) {
  case DBR_STRING:
    return DBR_TIME_STRING;
  case DBR_ENUM:
    return DBR_TIME_ENUM;
  case DBR_CHAR:
    return elementCount > 1 ? DBR_TIME_CHAR : DBR_TIME_DOUBLE;
  default:
    return DBR_TIME_DOUBLE;
  }
}

void TextMonitorRuntime::handleChannelConnection(bool connected,
    const SharedChannelData &data)
{
  if (!started_) {
    return;
  }

  connected_ = connected;

  if (connected) {
    /* Check if we need to resubscribe with a different DBR type.
     * This happens when native field type is STRING, ENUM, or CHAR
     * and we initially subscribed with DBR_TIME_DOUBLE.
     * Do this in the connection callback so we don't depend on
     * the value callback which may fail for incompatible conversions. */
    if (nativeFieldType_ < 0 && data.nativeFieldType >= 0) {
      nativeFieldType_ = data.nativeFieldType;
      elementCount_ = data.nativeElementCount;

      chtype neededType = determineSubscriptionType(nativeFieldType_,
          elementCount_);
      if (neededType != DBR_TIME_DOUBLE) {
        subscribe(neededType, neededType == DBR_TIME_CHAR ? elementCount_ : 1);
        return;  /* Wait for new subscription */
      }
    }

    if (element_) {
      if (data.hasControlInfo) {
        const double low = std::min(data.lopr, data.hopr);
        double high = std::max(data.lopr, data.hopr);
        if (std::isfinite(low) && std::isfinite(high)) {
          if (high == low) {
            high = low + 1.0;
          }
          element_->setRuntimeLimits(low, high);
        }
      }
      element_->setRuntimeConnected(true);
    }
  } else {
    readAccess_.reset();
    hasNumericValue_ = false;
    hasStringValue_ = false;
    nativeFieldType_ = -1;
    if (element_) {
      element_->setRuntimeConnected(false);
      element_->setRuntimeSeverity(kInvalidAlarmSeverity);
      element_->setRuntimeText(QString());
    }
  }
}

void TextMonitorRuntime::handleChannelData(const SharedChannelData &data)
{
  if (!started_) {
    return;
  }

  if (!readAccess_.acceptSample(data)) {
    return;
  }
  /* Update native type info if not already set (for cases where value
   * arrives before or concurrently with connection callback). */
  if (nativeFieldType_ < 0 && data.nativeFieldType >= 0) {
    nativeFieldType_ = data.nativeFieldType;
    elementCount_ = data.nativeElementCount;
  }

  /* Determine value kind based on native field type */
  switch (nativeFieldType_) {
  case DBR_STRING:
    valueKind_ = ValueKind::kString;
    break;
  case DBR_ENUM:
    valueKind_ = ValueKind::kEnum;
    break;
  case DBR_CHAR:
    valueKind_ = elementCount_ > 1 ? ValueKind::kCharArray
                                   : ValueKind::kNumeric;
    break;
  default:
    valueKind_ = ValueKind::kNumeric;
    break;
  }

  /* Extract values from shared data */
  const bool prevConnected = connected_;
  const short prevSeverity = lastSeverity_;
  const double prevNumericValue = lastNumericValue_;
  const bool prevHasNumeric = hasNumericValue_;
  const short prevPrecision = channelPrecision_;
  lastSeverity_ = data.severity;

  if (data.isString) {
    lastStringValue_ = data.stringValue;
    hasStringValue_ = true;
  }

  if (data.isCharArray) {
    lastStringValue_ = formatCharArray(data.charArrayValue);
    hasStringValue_ = true;
    lastNumericValue_ = data.numericValue;
    hasNumericValue_ = true;
  }

  if (data.isEnum) {
    lastEnumValue_ = data.enumValue;
    lastNumericValue_ = data.numericValue;
    hasNumericValue_ = true;
  }

  if (data.isNumeric && !data.isEnum && !data.isCharArray) {
    lastNumericValue_ = data.numericValue;
    hasNumericValue_ = true;
  }

  /* Copy control info only when it changes */
  if (data.hasControlInfo) {
    if (channelPrecision_ != data.precision) {
      channelPrecision_ = data.precision;
    }
    if (valueKind_ == ValueKind::kEnum && enumStrings_ != data.enumStrings) {
      enumStrings_ = data.enumStrings;
    }
    if (!controlInfoApplied_ || lastLopr_ != data.lopr || lastHopr_ != data.hopr) {
      lastLopr_ = data.lopr;
      lastHopr_ = data.hopr;
      controlInfoApplied_ = true;
      const double low = std::min(data.lopr, data.hopr);
      double high = std::max(data.lopr, data.hopr);
      if (element_ && std::isfinite(low) && std::isfinite(high)) {
        if (high == low) {
          high = low + 1.0;
        }
        element_->setRuntimeLimits(low, high);
      }
    }
  }

  const bool unchangedNumeric = prevConnected && connected_
      && valueKind_ == ValueKind::kNumeric
      && prevHasNumeric && hasNumericValue_
      && lastNumericValue_ == prevNumericValue
      && lastSeverity_ == prevSeverity
      && channelPrecision_ == prevPrecision
      && initialUpdateTracked_;
  if (!unchangedNumeric) {
    updateElementDisplay();
  }

  if (!initialUpdateTracked_) {
    auto &tracker = StartupUiSettlingTracker::instance();
    if (tracker.enabled()) {
      tracker.recordInitialUpdateQueued();
      tracker.recordInitialUpdateApplied();
    }
    initialUpdateTracked_ = true;
  }
}

void TextMonitorRuntime::updateElementDisplay()
{
  if (!element_) {
    return;
  }

  if (!connected_) {
    element_->setRuntimeConnected(false);
    element_->setRuntimeSeverity(kInvalidAlarmSeverity);
    element_->setRuntimeText(QString());
    return;
  }

  QString displayText;
  switch (valueKind_) {
  case ValueKind::kString:
    displayText = lastStringValue_;
    break;
  case ValueKind::kCharArray:
    if (element_->format() == TextMonitorFormat::kString) {
      /* For char arrays in STRING format, always show the string value
       * even if empty (all null bytes). Don't fall back to numeric. */
      displayText = lastStringValue_;
    } else if (hasNumericValue_) {
      displayText = formatNumeric(lastNumericValue_, resolvedPrecision());
    }
    break;
  case ValueKind::kEnum:
    /* As MEDM's text update: a channel with states shows its state's
     * string even when that string is empty, and nothing for a value
     * outside its states. Only a channel with no states (or none received
     * yet) shows the number. */
    if (!enumStrings_.isEmpty()) {
      int index = static_cast<int>(lastEnumValue_);
      if (index >= 0 && index < enumStrings_.size()) {
        displayText = enumStrings_.at(index);
      }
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

  element_->setRuntimeConnected(true);
  element_->setRuntimeSeverity(lastSeverity_);
  element_->setRuntimeText(displayText);
}

int TextMonitorRuntime::resolvedPrecision() const
{
  if (!element_) {
    return 0;
  }
  if (element_->precisionSource() == PvLimitSource::kChannel
      && channelPrecision_ >= 0) {
    return clampPrecision(channelPrecision_);
  }
  return clampPrecision(element_->precisionDefault());
}

QString TextMonitorRuntime::formatNumeric(double value, int precision) const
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
    return formatHex(saturatedLongFromDouble(value));
  case TextMonitorFormat::kOctal:
    return formatOctal(saturatedLongFromDouble(value));
  case TextMonitorFormat::kSexagesimal: {
    return makeSexagesimal(value, epicsPrecision);
  }
  case TextMonitorFormat::kSexagesimalHms: {
    return makeSexagesimal(value * 12.0 / kPi, epicsPrecision);
  }
  case TextMonitorFormat::kSexagesimalDms: {
    return makeSexagesimal(value * 180.0 / kPi, epicsPrecision);
  }
  }

  return QString::fromLatin1(buffer);
}

QString TextMonitorRuntime::formatEnumValue(short value) const
{
  if (!enumStrings_.isEmpty()) {
    int index = static_cast<int>(value);
    if (index >= 0 && index < enumStrings_.size()) {
      return enumStrings_.at(index);
    }
  }
  return QString::number(static_cast<int>(value));
}

QString TextMonitorRuntime::formatCharArray(const QByteArray &bytes) const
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
