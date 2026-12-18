#include "pva_bridge.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include <db_access.h>

#include "pvaSDDS.h"

namespace {

using SharedDoubleVector = epics::pvData::shared_vector<const double>;

struct PvaBridgeChannelImpl
{
  std::string rawName;
  std::string pvName;
  long requestedType = 0;
  long elementCount = 0;
  bool monitoringPaused = false;
  PVA_OVERALL *pva = nullptr;
  PvaBridgeData cachedData;
};

static void updateAccess(PvaBridgeChannelImpl *channel)
{
  if (!channel || !channel->pva) {
    return;
  }

  channel->cachedData.canRead = HaveReadAccess(channel->pva, 0);
  channel->cachedData.canWrite = HaveWriteAccess(channel->pva, 0);
}

static void updateCachedData(PvaBridgeChannelImpl *channel, bool updatesPaused)
{
  if (!channel || !channel->pva) {
    return;
  }

  if (channel->cachedData.connected) {
    ExtractPVAUnits(channel->pva);
    ExtractPVAControlInfo(channel->pva);
  }

  PvaBridgeData data;
  data.connected = channel->cachedData.connected;
  data.canRead = channel->cachedData.canRead;
  data.canWrite = channel->cachedData.canWrite;
  data.severity = channel->pva->pvaData[0].alarmSeverity;
  data.status = 0;
  data.hasControlInfo = false;
  data.hasUnits = false;
  data.hasPrecision = false;
  data.hasValue = false;
  data.isNumeric = false;
  data.isString = false;
  data.isEnum = false;
  data.isCharArray = false;
  data.isArray = false;
  data.numericValue = 0.0;
  data.enumValue = 0;
  data.arrayValues.clear();
  data.sharedArrayData.reset();
  data.sharedArraySize = 0;
  data.stringValue.clear();
  data.enumStrings.clear();
  data.host = GetRemoteAddress(channel->pva, 0);
  data.nativeDataType = GetNativeDataType(channel->pva, 0);

  const PVA_DATA_ALL_READINGS &reading = channel->pva->pvaData[0];
  const PVA_DATA *source = nullptr;
  long elementCount = 0;

  if (reading.numMonitorReadings > 0) {
    source = reading.monitorData;
    elementCount = reading.numMonitorElements;
  } else if (reading.numGetReadings > 0) {
    source = reading.getData;
    elementCount = reading.numGetElements;
  }

  if (source && reading.numeric
      && (elementCount == 0 || source[0].values)) {
    /* An empty waveform is a value update even when its data pointer is null. */
    data.isNumeric = true;
    const size_t arraySize = elementCount > 0
        ? static_cast<size_t>(elementCount)
        : 0u;
    if (elementCount > 0) {
      data.numericValue = source[0].values[0];
      data.isNumeric = true;
      data.hasValue = true;
    }
    if (elementCount != 1) {
      data.isArray = true;
      data.hasValue = true;
      if (elementCount > 1000 && updatesPaused) {
        data.arrayValues.clear();
      } else if (reading.monitorOpaqueVector != nullptr) {
        auto *srcVec = static_cast<SharedDoubleVector *>(
            reading.monitorOpaqueVector);
        auto *keptVec = new SharedDoubleVector(*srcVec);
        data.sharedArrayData = std::shared_ptr<const double>(keptVec->data(),
            [keptVec](const double *) { delete keptVec; });
        data.sharedArraySize = arraySize;
      } else {
        data.arrayValues.resize(static_cast<int>(arraySize));
        if (arraySize > 0) {
          std::memcpy(data.arrayValues.data(), source[0].values,
              arraySize * sizeof(double));
        }
      }
    }
  }

  if (source && reading.nonnumeric && source[0].stringValues) {
    if (elementCount > 0) {
      const char *text = source[0].stringValues[0];
      data.stringValue = text ? text : "";
    }
    data.isString = true;
    data.hasValue = true;
  }

  if (IsEnumFieldType(channel->pva, 0)) {
    char **choices = nullptr;
    const uint32_t count = GetEnumChoices(channel->pva, 0, &choices);
    if (count > 0 && choices) {
      data.enumStrings.reserve(static_cast<size_t>(count));
      for (uint32_t i = 0; i < count; ++i) {
        std::string choice = choices[i] ? choices[i] : "";
        if (choice.size() > 1 && choice.front() == '{'
            && choice.back() == '}') {
          choice = choice.substr(1, choice.size() - 2);
        }
        data.enumStrings.push_back(choice);
        free(choices[i]);
      }
      free(choices);
      data.isEnum = true;
      data.enumValue = static_cast<unsigned int>(data.numericValue);
    }
  }

  data.units = GetUnits(channel->pva, 0);
  data.hasUnits = !data.units.empty();

  if (reading.hasDisplayLimits) {
    pvaBridgeSetLimits(&data, reading.displayLimitLow,
        reading.displayLimitHigh);
  } else if (reading.hasControlLimits) {
    pvaBridgeSetLimits(&data, reading.controlLimitLow,
        reading.controlLimitHigh);
  }
  /* As in MEDM, the display limits of an enum span its states. */
  if (data.isEnum && !data.enumStrings.empty()) {
    data.displayLow = 0.0;
    data.displayHigh =
        static_cast<double>(data.enumStrings.size()) - 1.0;
  }

  if (reading.hasPrecision) {
    data.precision = static_cast<short>(reading.displayPrecision);
    data.hasPrecision = true;
  }

  if (IsEnumFieldType(channel->pva, 0)) {
    data.nativeFieldType = DBF_ENUM;
  } else if (reading.nonnumeric) {
    data.nativeFieldType = DBF_STRING;
  } else {
    data.nativeFieldType = DBF_DOUBLE;
  }

  if (elementCount <= 0) {
    elementCount = 1;
  }
  data.nativeElementCount = static_cast<long>(GetElementCount(channel->pva, 0));
  if (data.nativeElementCount <= 0) {
    data.nativeElementCount = elementCount;
  }

  channel->cachedData = std::move(data);
}

} // namespace

/* Widgets range over ordered, never equal limits. A plot ranges over
 * the limits as sent and autoscales when they give no range, as it
 * does for a Channel Access channel, so keep those too. */
void pvaBridgeSetLimits(PvaBridgeData *data, double low, double high)
{
  if (!data) {
    return;
  }
  data->displayLow = low;
  data->displayHigh = high;
  data->lopr = std::min(low, high);
  data->hopr = std::max(low, high);
  if (data->hopr == data->lopr) {
    data->hopr = data->lopr + 1.0;
  }
  data->hasControlInfo = true;
}

struct PvaBridgeChannel
{
  PvaBridgeChannelImpl impl;
};

PvaBridgeChannel *pvaBridgeCreateChannel(const std::string &rawName,
    const std::string &pvName, long requestedType, long elementCount,
    double connectTimeoutSeconds)
{
  std::unique_ptr<PvaBridgeChannel> channel(new PvaBridgeChannel);
  channel->impl.rawName = rawName;
  channel->impl.pvName = pvName;
  channel->impl.requestedType = requestedType;
  channel->impl.elementCount = elementCount;
  channel->impl.pva = new PVA_OVERALL();

  allocPVA(channel->impl.pva, 1);
  /* A display needs only the latest get, including after reconnects. */
  channel->impl.pva->limitGetReadings = true;
  channel->impl.pva->includeAlarmSeverity = true;

  epics::pvData::shared_vector<std::string> names(1);
  names[0] = pvName;
  channel->impl.pva->pvaChannelNames = freeze(names);

  epics::pvData::shared_vector<std::string> providers(1);
  providers[0] = "pva";
  channel->impl.pva->pvaProvider = freeze(providers);

  ConnectPVA(channel->impl.pva, connectTimeoutSeconds);
  if (channel->impl.pva->isConnected.size() > 0
      && channel->impl.pva->isConnected[0]) {
    GetPVAValues(channel->impl.pva);
    MonitorPVAValues(channel->impl.pva);
    channel->impl.cachedData.connected = true;
  }
  updateAccess(&channel->impl);
  updateCachedData(&channel->impl, false);

  return channel.release();
}

void pvaBridgeDestroyChannel(PvaBridgeChannel *channel)
{
  if (!channel) {
    return;
  }

  if (channel->impl.pva) {
    freePVA(channel->impl.pva);
    delete channel->impl.pva;
    channel->impl.pva = nullptr;
  }
  delete channel;
}

bool pvaBridgeRefresh(PvaBridgeChannel *channel, bool updatesPaused)
{
  if (!channel || !channel->impl.pva) {
    return false;
  }

  if (channel->impl.pva->isConnected.size() > 0) {
    channel->impl.cachedData.connected = channel->impl.pva->isConnected[0];
  }
  updateAccess(&channel->impl);
  updateCachedData(&channel->impl, updatesPaused);
  return true;
}

int pvaBridgePoll(PvaBridgeChannel *channel, bool *connectionChanged,
    bool updatesPaused)
{
  if (connectionChanged) {
    *connectionChanged = false;
  }
  if (!channel || !channel->impl.pva) {
    return 0;
  }

  const bool wasConnected = channel->impl.cachedData.connected;
  const int events = PollMonitoredPVA(channel->impl.pva);

  if (channel->impl.pva->isConnected.size() > 0) {
    channel->impl.cachedData.connected = channel->impl.pva->isConnected[0];
  }

  if (channel->impl.cachedData.connected != wasConnected) {
    if (connectionChanged) {
      *connectionChanged = true;
    }
    updateAccess(&channel->impl);
    updateCachedData(&channel->impl, updatesPaused);
  } else if (events > 0) {
    updateCachedData(&channel->impl, updatesPaused);
  }

  return events;
}

void pvaBridgeSetMonitoringPaused(PvaBridgeChannel *channel, bool paused)
{
  if (!channel || !channel->impl.pva || channel->impl.monitoringPaused == paused) {
    return;
  }

  if (paused) {
    PausePVAMonitoring(channel->impl.pva);
  } else {
    ResumePVAMonitoring(channel->impl.pva);
  }
  channel->impl.monitoringPaused = paused;
}

bool pvaBridgeGetData(const PvaBridgeChannel *channel, PvaBridgeData *data)
{
  if (!channel || !data) {
    return false;
  }

  *data = channel->impl.cachedData;
  return true;
}

const PvaBridgeData *pvaBridgeData(const PvaBridgeChannel *channel)
{
  return channel ? &channel->impl.cachedData : nullptr;
}

bool pvaBridgePutDouble(PvaBridgeChannel *channel, double value)
{
  if (!channel || !channel->impl.pva || !channel->impl.cachedData.connected) {
    return false;
  }

  if (PrepPut(channel->impl.pva, 0, value) != 0) {
    return false;
  }
  return PutPVAValues(channel->impl.pva) == 0;
}

bool pvaBridgePutString(PvaBridgeChannel *channel, const std::string &value)
{
  if (!channel || !channel->impl.pva || !channel->impl.cachedData.connected) {
    return false;
  }

  std::vector<char> bytes(value.begin(), value.end());
  bytes.push_back('\0');
  if (PrepPut(channel->impl.pva, 0, bytes.data()) != 0) {
    return false;
  }
  return PutPVAValues(channel->impl.pva) == 0;
}

bool pvaBridgePutDoubleArray(PvaBridgeChannel *channel,
    const double *values, size_t count)
{
  if (!channel || !channel->impl.pva || !channel->impl.cachedData.connected
      || !values) {
    return false;
  }

  if (PrepPut(channel->impl.pva, 0, const_cast<double *>(values),
          static_cast<long>(count)) != 0) {
    return false;
  }
  return PutPVAValues(channel->impl.pva) == 0;
}
