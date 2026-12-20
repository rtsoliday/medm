#include "graphic_element_runtime_base.h"

#include "medm_calc.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>

#include <QDebug>
#include <QPointer>

#include <db_access.h>
#include <epicsStdlib.h>

#include "channel_access_context.h"
#include "image_element.h"
#include "runtime_utils.h"
#include "pv_channel_manager.h"
#include "startup_timing.h"
#include "update_coordinator.h"

/* Implementation of ElementCalcChannelTraits for ImageElement.
 * Images need channels if they have a calc expression for frame selection. */
bool ElementCalcChannelTraits<ImageElement>::needsChannelsForCalc(
    const ImageElement *element)
{
  return element && !element->calc().trimmed().isEmpty();
}

namespace {
using RuntimeUtils::kInvalidSeverity;
using RuntimeUtils::kVisibilityEpsilon;
using RuntimeUtils::kCalcInputCount;

/* The number a text channel's value stands for, as the IOC converts it for
 * a numeric request: the text when all of it is a number, and otherwise 0,
 * the value MEDM gives every text channel. */
double numberFromChannelText(const QString &text)
{
  const QByteArray bytes = text.toLatin1();
  double value = 0.0;
  if (bytes.isEmpty()
      || epicsParseDouble(bytes.constData(), &value, nullptr) != 0) {
    return 0.0;
  }
  return value;
}

} // namespace

template <typename ElementType, size_t ChannelCount>
GraphicElementRuntimeBase<ElementType, ChannelCount>::GraphicElementRuntimeBase(
    ElementType *element)
  : QObject(element)
  , element_(element)
{
  for (int i = 0; i < static_cast<int>(channels_.size()); ++i) {
    channels_[i].index = i;
  }
}

template <typename ElementType, size_t ChannelCount>
GraphicElementRuntimeBase<ElementType, ChannelCount>::~GraphicElementRuntimeBase()
{
  stop();
  UpdateCoordinator::instance().cancelAction(this);
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::start()
{
  if (started_ || !element_) {
    return;
  }

  bool needsCa = false;
  for (int i = 0; i < static_cast<int>(channels_.size()); ++i) {
    const QString channelName = element_->channel(i).trimmed();
    if (channelName.isEmpty()) {
      continue;
    }
    if (parsePvName(channelName).protocol == PvProtocol::kCa) {
      needsCa = true;
      break;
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

  resetState();
  started_ = true;

  /* Check if any channel is specified (mimic MEDM behavior).
   * Keep whitespace-only channels as explicitly configured so they
   * render disconnected/white in execute mode (for example, chan=" "). */
  bool hasChannel = false;
  for (int i = 0; i < static_cast<int>(channels_.size()); ++i) {
    if (!element_->channel(i).isEmpty()) {
      hasChannel = true;
      break;
    }
  }

  /* Channels are needed if a channel is specified AND
   * (color mode is dynamic OR visibility mode is dynamic OR
   *  element has a calc expression that needs channel values).
   *
   * MEDM parity: polygons with configured PVs should still track
   * connection state even when color/visibility modes are static,
   * so disconnected polygons render white. */
  channelsNeeded_ = hasChannel
      && (((ElementDynamicColorTraits<ElementType>::kSupportsDynamicColor
                && element_->colorMode() != TextColorMode::kStatic))
          || (element_->visibilityMode() != TextVisibilityMode::kStatic)
          || ElementCalcChannelTraits<ElementType>::needsChannelsForCalc(element_)
          || std::is_same_v<ElementType, PolygonElement>);
  layeringNeeded_ = channelsNeeded_;
  if (!layeringNeeded_ && hasChannel
      && ElementLayeringTraits<ElementType>::kLayerOnAnyChannel) {
    layeringNeeded_ = true;
  }

  if (element_->visibilityMode() == TextVisibilityMode::kCalc) {
    const QString calcExpr = element_->visibilityCalc().trimmed();
    if (!calcExpr.isEmpty()) {
      /* Normalize expression: convert == to = and != to # for MEDM calc engine */
      QString normalized = RuntimeUtils::normalizeCalcExpression(calcExpr);
      QByteArray infix = normalized.toLatin1();
      calcPostfix_.resize(QTEDM_CALC_POSTFIX_CAPACITY);
      calcPostfix_.fill('\0');
      short error = 0;
      long status = qtedmPostfix(infix.data(), calcPostfix_.data(),
          calcPostfix_.size(), &error);
      if (status == 0) {
        calcValid_ = true;
      } else {
        calcValid_ = false;
        qWarning() << "Invalid visibility calc expression for" << elementTypeName() << ":"
                   << calcExpr << "(error" << error << ')';
      }
    }
  }

  initializeChannels();
  onBeforeFirstEvaluation();
  evaluateState();
  onStart();
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::stop()
{
  if (!started_) {
    return;
  }

  onStop();
  started_ = false;
  cleanupChannels();
  resetState();
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::resetState()
{
  readAccess_.reset();
  calcPostfix_.clear();
  calcValid_ = false;
  channelsNeeded_ = true;
  layeringNeeded_ = true;
  initialUpdateReported_ = false;

  for (auto &channel : channels_) {
    channel.name.clear();
    channel.subscription.reset();
    channel.subscribedAsString = false;
    channel.connected = false;
    channel.hasValue = false;
    channel.hasControlInfo = false;
    channel.value = 0.0;
    channel.severity = 0;
    channel.status = 0;
    channel.hopr = 0.0;
    channel.lopr = 0.0;
    channel.precision = -1;
    channel.elementCount = 1;
  }

  if (element_) {
    element_->setRuntimeConnected(false);
    element_->setRuntimeSeverity(0);
  }
  applyRuntimeVisibility(true);
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::initializeChannels()
{
  if (!element_) {
    return;
  }
  if (!channelsNeeded_) {
    for (auto &channel : channels_) {
      channel.name.clear();
    }
    return;
  }

  for (auto &channel : channels_) {
    const QString configuredName = element_->channel(channel.index);
    channel.name = configuredName;
    if (channel.name.isEmpty()) {
      continue;
    }
    if (configuredName.trimmed().isEmpty()) {
      /* Preserve whitespace-only channels as configured but disconnected. */
      continue;
    }
    /* Graphic elements use double for visibility calc */
    subscribeChannel(channel, false);
  }
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::subscribeChannel(
    ChannelRuntime &channel, bool asString)
{
  const int idx = channel.index;
  /* Drop the old subscription first, and set the type before subscribing:
   * a channel another element already uses can call back at once. */
  channel.subscription.reset();
  channel.subscribedAsString = asString;
  channel.subscription = PvChannelManager::instance().subscribe(
      channel.name.trimmed(),
      asString ? DBR_TIME_STRING : DBR_TIME_DOUBLE,
      1,                /* Single element for visibility/color logic */
      [this, idx](const SharedChannelData &data) {
        handleChannelData(idx, data);
      },
      [this, idx](bool connected, const SharedChannelData &data) {
        handleChannelConnection(idx, connected, data);
      },
      [this, idx](bool canRead, bool) {
        auto &input = channels_[idx];
        if (!input.connected) {
          return;
        }
        readAccess_.setReadable(element_, canRead, idx);
        if (!canRead) {
          input.hasValue = false;
          input.value = 0.0;
          evaluateState();
        }
      },
      ChannelDeliveryMode::kRealtime);
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::cleanupChannels()
{
  for (auto &channel : channels_) {
    if (channel.connected) {
      onChannelDisconnected(channel.index);
    }
    channel.subscription.reset();
  }
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::handleChannelConnection(
    int channelIndex, bool connected, const SharedChannelData &data)
{
  if (!started_ || channelIndex < 0
      || channelIndex >= static_cast<int>(channels_.size())) {
    return;
  }

  ChannelRuntime &channel = channels_[channelIndex];

  /* A Channel Access server cannot convert text such as "hello" to the
   * number a graphic asks for, so no value and no alarm state ever came
   * and an alarm graphic stayed white as if disconnected. Subscribe to a
   * text channel as text, as MEDM does with every channel's native type;
   * the new subscription then reports its own connection. */
  if (connected && data.nativeFieldType >= 0) {
    const bool wantString = data.nativeFieldType == DBF_STRING
        && PvChannelManager::instance().usesChannelAccess(
            channel.name.trimmed());
    if (wantString != channel.subscribedAsString) {
      subscribeChannel(channel, wantString);
      return;
    }
  }

  if (connected) {
    channel.connected = true;
    channel.hasValue = false;
    channel.value = 0.0;
    channel.severity = 0;
    channel.status = 0;
    onChannelConnected(channelIndex);
  } else {
    readAccess_.clear(channelIndex);
    channel.connected = false;
    channel.hasValue = false;
    channel.value = 0.0;
    channel.severity = 0;
    channel.status = 0;
    onChannelDisconnected(channelIndex);
  }

  evaluateState();
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::handleChannelData(
    int channelIndex, const SharedChannelData &data)
{
  if (!started_ || channelIndex < 0
      || channelIndex >= static_cast<int>(channels_.size())) {
    return;
  }

  ChannelRuntime &channel = channels_[channelIndex];

  if (!readAccess_.acceptSample(data, channelIndex)) {
    return;
  }
  /* Extract numeric value from shared data */
  channel.value = channel.subscribedAsString
      ? numberFromChannelText(data.stringValue)
      : data.numericValue;
  channel.severity = data.severity;
  channel.status = data.status;
  channel.hasValue = data.hasValue;
  channel.elementCount = data.nativeElementCount;

  /* Copy control info if available */
  if (data.hasControlInfo) {
    channel.hopr = data.hopr;
    channel.lopr = data.lopr;
    channel.precision = data.precision;
    channel.hasControlInfo = true;
  }

  deferVisibility_ = true;
  evaluateState();
  deferVisibility_ = false;

  if (!initialUpdateReported_ && channel.hasValue) {
    auto &tracker = StartupUiSettlingTracker::instance();
    if (tracker.enabled()) {
      tracker.recordInitialUpdateQueued();
      tracker.recordInitialUpdateApplied();
    }
    initialUpdateReported_ = true;
  }
}

template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::evaluateState()
{
  if (!element_) {
    return;
  }

  bool anyChannels = false;
  bool ready = true;
  for (const auto &channel : channels_) {
    if (channel.name.isEmpty()) {
      continue;
    }
    anyChannels = true;
    /* A successful connection does not establish a normal alarm state.
     * Keep an alarm graphic white until its primary value arrives, even
     * if metadata or another channel gets here first after a reconnect. */
    if (!channel.connected || (channel.index == 0 && !channel.hasValue
            && element_->colorMode() == TextColorMode::kAlarm)) {
      ready = false;
      break;
    }
  }

  if (!anyChannels) {
    element_->setRuntimeConnected(true);
    element_->setRuntimeSeverity(0);
    applyRuntimeVisibility(true);
    return;
  }

  if (!ready || readAccess_.denied()) {
    element_->setRuntimeConnected(false);
    element_->setRuntimeSeverity(kInvalidSeverity);
    applyRuntimeVisibility(true);
    return;
  }

  ChannelRuntime &primary = channels_.front();
  element_->setRuntimeConnected(true);
  element_->setRuntimeSeverity(primary.severity);

  bool visible = true;
  switch (element_->visibilityMode()) {
  case TextVisibilityMode::kStatic:
    visible = true;
    break;
  case TextVisibilityMode::kIfNotZero:
    visible = std::fabs(primary.value) > kVisibilityEpsilon;
    break;
  case TextVisibilityMode::kIfZero:
    visible = std::fabs(primary.value) <= kVisibilityEpsilon;
    break;
  case TextVisibilityMode::kCalc: {
    double result = 0.0;
    if (calcValid_ && evaluateCalcExpression(result)) {
      visible = std::fabs(result) > kVisibilityEpsilon;
    } else {
      visible = false;
    }
    break;
  }
  }

  applyRuntimeVisibility(visible);
  onStateEvaluated();
}

/* A value that toggles an element's visibility made Qt repaint the display
 * after every batch of Channel Access events: thousands of status graphics
 * changing at a few hertz kept the GUI thread busy. Value-driven changes go
 * to the repaint tick instead, as MEDM redraws them at its 10 Hz update. */
template <typename ElementType, size_t ChannelCount>
void GraphicElementRuntimeBase<ElementType, ChannelCount>::applyRuntimeVisibility(
    bool visible)
{
  if (!element_) {
    return;
  }
  const int requested = visible ? 1 : 0;
  if (deferVisibility_) {
    if (requested == requestedVisible_) {
      return;
    }
    requestedVisible_ = requested;
    QPointer<ElementType> element(element_);
    UpdateCoordinator::instance().deferAction(this, [element, visible]() {
      if (element) {
        element->setRuntimeVisible(visible);
      }
    });
    return;
  }
  UpdateCoordinator::instance().cancelAction(this);
  requestedVisible_ = requested;
  element_->setRuntimeVisible(visible);
}

template <typename ElementType, size_t ChannelCount>
bool GraphicElementRuntimeBase<ElementType, ChannelCount>::evaluateCalcExpression(
    double &result) const
{
  if (!calcValid_ || calcPostfix_.isEmpty()) {
    return false;
  }

  double args[kCalcInputCount] = {0.0};
  args[0] = channels_[0].value;
  args[1] = channels_[1].value;
  args[2] = channels_[2].value;
  args[3] = channels_[3].value;
  args[4] = 0.0;
  args[5] = 0.0;

  const ChannelRuntime &primary = channels_[0];
  args[6] = static_cast<double>(std::max<long>(primary.elementCount, 1));
  args[7] = primary.hopr;
  args[8] = static_cast<double>(primary.status);
  args[9] = static_cast<double>(primary.severity);
  args[10] = static_cast<double>(primary.precision >= 0 ? primary.precision : 0);
  args[11] = primary.lopr;

  long status = calcPerform(args, &result,
      const_cast<char *>(calcPostfix_.constData()));
  return status == 0;
}

/* Explicit template instantiations for the element types that use this base class.
 * This allows the implementation to remain in the .cc file while still being
 * accessible to derived classes. */
#include "rectangle_element.h"
#include "oval_element.h"
#include "arc_element.h"
#include "line_element.h"
#include "polygon_element.h"
#include "polyline_element.h"
#include "image_element.h"
#include "text_element.h"

template class GraphicElementRuntimeBase<RectangleElement, 5>;
template class GraphicElementRuntimeBase<OvalElement, 5>;
template class GraphicElementRuntimeBase<ArcElement, 5>;
template class GraphicElementRuntimeBase<LineElement, 5>;
template class GraphicElementRuntimeBase<PolygonElement, 5>;
template class GraphicElementRuntimeBase<PolylineElement, 5>;
template class GraphicElementRuntimeBase<ImageElement, 5>;
template class GraphicElementRuntimeBase<TextElement, 5>;
