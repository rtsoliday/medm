#include "single_channel_monitor_runtime_base.h"

#include "medm_calc.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <QByteArray>
#include <QDebug>

#include <db_access.h>

#include "bar_monitor_element.h"
#include "led_monitor_element.h"
#include "meter_element.h"
#include "scale_monitor_element.h"
#include "thermometer_element.h"
#include "channel_access_context.h"
#include "pv_channel_manager.h"
#include "runtime_utils.h"
#include "soft_pv_registry.h"
#include "startup_timing.h"
#include "statistics_tracker.h"
#include "update_coordinator.h"

namespace {
using RuntimeUtils::kInvalidSeverity;
using RuntimeUtils::kVisibilityEpsilon;
using RuntimeUtils::kCalcInputCount;

} // namespace

template <typename ElementType>
SingleChannelMonitorRuntimeBase<ElementType>::SingleChannelMonitorRuntimeBase(ElementType *element)
  : QObject(element)
  , element_(element)
{
  if (element_) {
    channelName_ = element_->channel().trimmed();
  }
  for (int i = 0; i < static_cast<int>(visibilityChannels_.size()); ++i) {
    visibilityChannels_[static_cast<std::size_t>(i)].index = i;
  }
}

template <typename ElementType>
SingleChannelMonitorRuntimeBase<ElementType>::~SingleChannelMonitorRuntimeBase()
{
  stop();
  UpdateCoordinator::instance().cancelAction(this);
}

template <typename ElementType>
bool SingleChannelMonitorRuntimeBase<ElementType>::hasConfiguredVisibilityChannels() const
{
  if constexpr (!ElementTraits::HasVisibilityInterface<ElementType>::value) {
    return false;
  }

  for (const auto &channel : visibilityChannels_) {
    if (!channel.name.isEmpty()) {
      return true;
    }
  }
  return false;
}

template <typename ElementType>
bool SingleChannelMonitorRuntimeBase<ElementType>::allVisibilityChannelsConnected() const
{
  if constexpr (!ElementTraits::HasVisibilityInterface<ElementType>::value) {
    return true;
  }

  for (const auto &channel : visibilityChannels_) {
    if (!channel.name.isEmpty() && !channel.connected) {
      return false;
    }
  }
  return true;
}

template <typename ElementType>
bool SingleChannelMonitorRuntimeBase<ElementType>::evaluateVisibility()
{
  if constexpr (!ElementTraits::HasVisibilityInterface<ElementType>::value) {
    return true;
  } else {
    if (!element_ || !connected_) {
      return true;
    }

    const bool anyVisibilityChannels = hasConfiguredVisibilityChannels();
    if (anyVisibilityChannels && !allVisibilityChannelsConnected()) {
      return true;
    }

    switch (element_->visibilityMode()) {
    case TextVisibilityMode::kStatic:
      return true;
    case TextVisibilityMode::kIfNotZero: {
      double primaryValue = 0.0;
      if (anyVisibilityChannels) {
        const auto &primary = visibilityChannels_.front();
        if (primary.hasValue && std::isfinite(primary.value)) {
          primaryValue = primary.value;
        }
      } else if (hasLastValue_ && std::isfinite(lastValue_)) {
        primaryValue = lastValue_;
      }
      return std::fabs(primaryValue) > kVisibilityEpsilon;
    }
    case TextVisibilityMode::kIfZero: {
      double primaryValue = 0.0;
      if (anyVisibilityChannels) {
        const auto &primary = visibilityChannels_.front();
        if (primary.hasValue && std::isfinite(primary.value)) {
          primaryValue = primary.value;
        }
      } else if (hasLastValue_ && std::isfinite(lastValue_)) {
        primaryValue = lastValue_;
      }
      return std::fabs(primaryValue) <= kVisibilityEpsilon;
    }
    case TextVisibilityMode::kCalc: {
      if (!visibilityCalcValid_ || visibilityCalcPostfix_.isEmpty()) {
        return false;
      }
      std::array<double, kCalcInputCount> args{};
      if (anyVisibilityChannels) {
        for (int i = 0; i < static_cast<int>(visibilityChannels_.size()); ++i) {
          const auto &channel = visibilityChannels_[static_cast<std::size_t>(i)];
          if (channel.hasValue && std::isfinite(channel.value)) {
            args[static_cast<std::size_t>(i)] = channel.value;
          }
        }
      } else if (hasLastValue_ && std::isfinite(lastValue_)) {
        args[0] = lastValue_;
      }
      RuntimeUtils::appendNullTerminator(visibilityCalcPostfix_);
      double result = 0.0;
      const long status = calcPerform(args.data(), &result,
          visibilityCalcPostfix_.data());
      return (status == 0) && std::isfinite(result)
          && std::fabs(result) > kVisibilityEpsilon;
    }
    }
  }

  return true;
}

template <typename ElementType>
void SingleChannelMonitorRuntimeBase<ElementType>::updateRuntimeVisibility(
    bool fromValue)
{
  if constexpr (!ElementTraits::HasVisibilityInterface<ElementType>::value) {
    Q_UNUSED(fromValue);
    return;
  } else {
    const bool visible = readAccess_.denied() || evaluateVisibility();
    const int requested = visible ? 1 : 0;
    if (fromValue) {
      if (requested == requestedVisible_) {
        return;
      }
      requestedVisible_ = requested;
      QPointer<ElementType> element = element_;
      UpdateCoordinator::instance().deferAction(this, [element, visible]() {
        if (element) {
          element->setRuntimeVisible(visible);
        }
      });
      return;
    }
    UpdateCoordinator::instance().cancelAction(this);
    requestedVisible_ = requested;
    invokeOnElement([visible](ElementType *element) {
      element->setRuntimeVisible(visible);
    });
  }
}

template <typename ElementType>
void SingleChannelMonitorRuntimeBase<ElementType>::start()
{
  if (started_ || !element_) {
    return;
  }

  auto needsCaContextFor = [](const QString &channelName) {
    const ParsedPvName parsed = parsePvName(channelName);
    return parsed.protocol == PvProtocol::kCa
        && !SoftPvRegistry::instance().isRegistered(parsed.pvName);
  };

  const QString initialChannel = element_->channel().trimmed();
  bool needsCa = !initialChannel.isEmpty() && needsCaContextFor(initialChannel);
  if constexpr (ElementTraits::HasVisibilityInterface<ElementType>::value) {
    if (!needsCa) {
      for (int i = 0; i < 5; ++i) {
        const QString visibilityChannel = element_->channel(i).trimmed();
        if (!visibilityChannel.isEmpty()
            && needsCaContextFor(visibilityChannel)) {
          needsCa = true;
          break;
        }
      }
    }
  }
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
  if (!channelName_.isEmpty()) {
    /* Use SharedChannelManager for connection sharing.
     * These monitors all use DBR_TIME_DOUBLE with element count 1. */
    auto &mgr = PvChannelManager::instance();
    subscription_ = mgr.subscribe(
        channelName_,
        DBR_TIME_DOUBLE,
        1,  /* Single element */
        [this](const SharedChannelData &data) { handleChannelData(data); },
        [this](bool connected, const SharedChannelData &data) {
          handleChannelConnection(connected, data);
        },
        [this](bool canRead, bool) {
          if (!connected_) {
            return;
          }
          readAccess_.setReadable(element_, canRead);
          if (!canRead) {
            hasLastValue_ = false;
            updateRuntimeVisibility();
          }
        });
  }

  if constexpr (ElementTraits::HasVisibilityInterface<ElementType>::value) {
    visibilityCalcPostfix_.clear();
    visibilityCalcValid_ = false;

    const TextVisibilityMode mode = element_->visibilityMode();
    if (mode == TextVisibilityMode::kCalc) {
      const QString calcExpr = element_->visibilityCalc().trimmed();
      if (!calcExpr.isEmpty()) {
        const QString normalized = RuntimeUtils::normalizeCalcExpression(calcExpr);
        QByteArray infix = normalized.toLatin1();
        visibilityCalcPostfix_.resize(QTEDM_CALC_POSTFIX_CAPACITY);
        visibilityCalcPostfix_.fill('\0');
        short error = 0;
        long status = qtedmPostfix(infix.data(), visibilityCalcPostfix_.data(),
            visibilityCalcPostfix_.size(), &error);
        if (status == 0) {
          visibilityCalcValid_ = true;
        } else {
          qWarning() << "Invalid visibility calc expression for thermometer:"
                     << calcExpr << "(error" << error << ')';
        }
      }
    }

    auto &mgr = PvChannelManager::instance();
    for (auto &channel : visibilityChannels_) {
      channel.name = element_->channel(channel.index);
      channel.subscription.reset();
      channel.connected = false;
      channel.hasValue = false;
      channel.value = 0.0;
      if (channel.name.isEmpty()) {
        continue;
      }
      const QString subscribeName = channel.name.trimmed();
      if (subscribeName.isEmpty()) {
        continue;
      }
      const int idx = channel.index;
      channel.subscription = mgr.subscribe(
          subscribeName,
          DBR_TIME_DOUBLE,
          1,
          [this, idx](const SharedChannelData &data) {
            if (!readAccess_.acceptSample(data, idx + 1)) {
              return;
            }
            auto &channelRef = visibilityChannels_[static_cast<std::size_t>(idx)];
            channelRef.hasValue = data.hasValue;
            channelRef.value = data.numericValue;
            updateRuntimeVisibility(true);
          },
          [this, idx](bool channelConnected, const SharedChannelData &) {
            auto &channelRef = visibilityChannels_[static_cast<std::size_t>(idx)];
            channelRef.connected = channelConnected;
            if (!channelConnected) {
              readAccess_.clear(idx + 1);
            }
            channelRef.hasValue = false;
            channelRef.value = 0.0;
            updateRuntimeVisibility();
          },
          [this, idx](bool canRead, bool) {
            auto &input = visibilityChannels_[idx];
            if (!input.connected) {
              return;
            }
            /* Input zero is the monitor's own value. */
            readAccess_.setReadable(element_, canRead, idx + 1);
            if (!canRead) {
              input.hasValue = false;
              input.value = 0.0;
              updateRuntimeVisibility();
            }
          },
          ChannelDeliveryMode::kRealtime);
    }
  }
}

template <typename ElementType>
void SingleChannelMonitorRuntimeBase<ElementType>::stop()
{
  if (!started_) {
    return;
  }

  started_ = false;
  StatisticsTracker::instance().registerDisplayObjectStopped();

  /* SubscriptionHandle automatically unsubscribes on reset */
  subscription_.reset();
  if constexpr (ElementTraits::HasVisibilityInterface<ElementType>::value) {
    for (auto &channel : visibilityChannels_) {
      channel.subscription.reset();
    }
  }

  resetRuntimeState();
}

template <typename ElementType>
void SingleChannelMonitorRuntimeBase<ElementType>::resetRuntimeState()
{
  readAccess_.reset();
  connected_ = false;
  lastValue_ = 0.0;
  hasLastValue_ = false;
  lastSeverity_ = kInvalidSeverity;
  hasControlInfo_ = false;
  initialUpdateTracked_ = false;
  visibilityCalcPostfix_.clear();
  visibilityCalcValid_ = false;
  if constexpr (ElementTraits::HasVisibilityInterface<ElementType>::value) {
    for (auto &channel : visibilityChannels_) {
      channel.name.clear();
      channel.subscription.reset();
      channel.connected = false;
      channel.hasValue = false;
      channel.value = 0.0;
    }
  }

  UpdateCoordinator::instance().cancelAction(this);
  requestedVisible_ = 1;
  invokeOnElement([](ElementType *element) {
    element->clearRuntimeState();
    element->setRuntimeConnected(false);
    element->setRuntimeSeverity(kInvalidSeverity);
    if constexpr (ElementTraits::HasVisibilityInterface<ElementType>::value) {
      element->setRuntimeVisible(true);
    }
  });
}

template <typename ElementType>
void SingleChannelMonitorRuntimeBase<ElementType>::handleChannelConnection(
    bool connected, const SharedChannelData &data)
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
    hasLastValue_ = false;
    lastValue_ = 0.0;
    short initialSeverity = kInvalidSeverity;
    if (data.hasValue) {
      initialSeverity = std::clamp<short>(data.severity, 0, kInvalidSeverity);
    }
    lastSeverity_ = initialSeverity;

    invokeOnElement([initialSeverity](ElementType *element) {
      element->setRuntimeConnected(true);
      element->setRuntimeSeverity(initialSeverity);
    });
    updateRuntimeVisibility();
  } else {
    readAccess_.clear();
    const bool wasConnected = connected_;
    connected_ = false;
    if (wasConnected) {
      stats.registerChannelDisconnected();
    }
    hasLastValue_ = false;
    hasControlInfo_ = false;
    UpdateCoordinator::instance().cancelAction(this);
    requestedVisible_ = 1;
    invokeOnElement([](ElementType *element) {
      element->setRuntimeConnected(false);
      element->setRuntimeSeverity(kInvalidSeverity);
      if constexpr (ElementTraits::HasVisibilityInterface<ElementType>::value) {
        element->setRuntimeVisible(true);
      }
    });
  }
}

template <typename ElementType>
void SingleChannelMonitorRuntimeBase<ElementType>::handleChannelData(const SharedChannelData &data)
{
  if (!started_) {
    return;
  }

  if (!readAccess_.acceptSample(data)) {
    return;
  }
  const double numericValue = data.numericValue;
  const short severity = data.severity;

  {
    auto &stats = StatisticsTracker::instance();
    stats.registerUpdateRequest(true);
    stats.registerUpdateExecuted();
  }

  bool controlInfoApplied = false;
  /* Apply limits from control info if available and not yet done */
  if (!hasControlInfo_ && (data.hasControlInfo || data.lopr != 0.0 || data.hopr != 0.0)) {
    hasControlInfo_ = true;
    const double low = std::min(data.lopr, data.hopr);
    double high = std::max(data.lopr, data.hopr);
    const int precision = data.precision;

    if (high == low) {
      high = low + 1.0;
    }

    /* Only apply if we got reasonable limits */
    if (std::isfinite(low) && std::isfinite(high)) {
      invokeOnElement([low, high, precision](ElementType *element) {
        element->setRuntimeLimits(low, high);
        element->setRuntimePrecision(precision);
      });
      controlInfoApplied = true;
    }
  }

  if (severity != lastSeverity_) {
    lastSeverity_ = severity;
    invokeOnElement([severity](ElementType *element) {
      element->setRuntimeSeverity(severity);
    });
  }

  if (!std::isfinite(numericValue)) {
    /* NaN or infinity is not a reading. Keeping the last good value on
     * screen would show stale data as live, so the element is told it has
     * none. The next finite value is then always delivered. */
    if (hasLastValue_) {
      hasLastValue_ = false;
      invokeOnElement([](ElementType *element) {
        element->clearRuntimeValue();
      });
    }
    return;
  }

  if (controlInfoApplied) {
    hasLastValue_ = false;
  }
  /* Any change counts. A fixed threshold here hid real changes in small
   * values such as ion chamber currents; each element decides for itself
   * what is too small to redraw, relative to its own range. */
  if (!hasLastValue_ || numericValue != lastValue_) {
    lastValue_ = numericValue;
    hasLastValue_ = true;
    if (!initialUpdateTracked_) {
      auto &tracker = StartupUiSettlingTracker::instance();
      if (tracker.enabled()) {
        tracker.recordInitialUpdateQueued();
      }
    }
    invokeOnElement([numericValue](ElementType *element) {
      element->setRuntimeValue(numericValue);
    });
    if (!initialUpdateTracked_) {
      auto &tracker = StartupUiSettlingTracker::instance();
      if (tracker.enabled()) {
        tracker.recordInitialUpdateApplied();
      }
      initialUpdateTracked_ = true;
    }
  }

  updateRuntimeVisibility(true);
}

// Explicit template instantiations
template class SingleChannelMonitorRuntimeBase<BarMonitorElement>;
template class SingleChannelMonitorRuntimeBase<LedMonitorElement>;
template class SingleChannelMonitorRuntimeBase<MeterElement>;
template class SingleChannelMonitorRuntimeBase<ScaleMonitorElement>;
template class SingleChannelMonitorRuntimeBase<ThermometerElement>;
