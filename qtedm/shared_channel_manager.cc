#include "shared_channel_manager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <QCoreApplication>
#include <QDebug>
#include <QTimer>

#include "ca_field_utils.h"
#include "channel_access_context.h"
#include "startup_timing.h"
#include "statistics_tracker.h"

namespace {
/* Minimum interval between subscriber notifications per channel (100ms = 10Hz max).
 * This rate limits high-frequency PV updates to reduce CPU load. */
constexpr qint64 kRealtimeNotifyIntervalMs = 100;
/* MEDM redraws changed monitors at 10 Hz. */
constexpr qint64 kPassiveNotifyIntervalMs = 100;
/* A deferred delivery due within this much of a timer tick goes with it,
 * so channels with nearby deadlines share one tick. */
constexpr qint64 kDeferredDeliverySlackMs = 20;
/* Idle time after the last connection change before reporting completion. */
constexpr int kConnectionCompletionIdleMs = 100;
constexpr size_t kMaximumCallbackBytes = 128 * 1024 * 1024;
constexpr size_t kMaximumCallbackPayloadBytes = 64 * 1024 * 1024;
/* Events use this fixed capacity. During overload each active ID may
 * additionally retain its newest value, metadata, disconnect, reconnect and
 * access state. */
constexpr size_t kMaximumCallbackEvents = 4096;
constexpr size_t kCallbackDrainBatch = 64;
constexpr size_t kCallbackDrainMaximum = 4096;
constexpr qint64 kCallbackDrainBudgetMs = 8;
std::atomic<SharedChannelManager *> gSharedChannelManager{nullptr};

size_t callbackPayloadSize(const event_handler_args &args)
{
  if (!args.dbr || args.status != ECA_NORMAL) {
    return 0;
  }
  if (INVALID_DB_REQ(args.type) || args.count <= 0) {
    return kMaximumCallbackPayloadBytes + 1;
  }
  const size_t valueBytes = dbr_value_size[args.type];
  const size_t headerBytes = dbr_size[args.type] - valueBytes;
  if (valueBytes == 0 || static_cast<size_t>(args.count)
      > (kMaximumCallbackPayloadBytes - headerBytes) / valueBytes) {
    return kMaximumCallbackPayloadBytes + 1;
  }
  return headerBytes + static_cast<size_t>(args.count) * valueBytes;
}

void *callbackUserDataForInstanceId(quint64 instanceId)
{
  return reinterpret_cast<void *>(static_cast<quintptr>(instanceId));
}

quint64 channelInstanceIdFromUserData(const void *userData)
{
  return static_cast<quint64>(reinterpret_cast<quintptr>(userData));
}

} // namespace

/* SharedChannelManager implementation */

SharedChannelManager &SharedChannelManager::instance()
{
  static SharedChannelManager manager;
  return manager;
}

SharedChannelManager *SharedChannelManager::instanceIfExists()
{
  return gSharedChannelManager.load(std::memory_order_acquire);
}

SharedChannelManager::SharedChannelManager()
  : QObject(nullptr)
{
  /* Register types for queued connections from CA thread */
  qRegisterMetaType<QByteArray>("QByteArray");
  qRegisterMetaType<quint64>("quint64");

  gSharedChannelManager.store(this, std::memory_order_release);
  acceptingCallbacks_.store(true, std::memory_order_release);
  connectionCompletionTimer_.setSingleShot(true);
  deliveryTimer_.start();
  connect(&connectionCompletionTimer_, &QTimer::timeout,
      this, &SharedChannelManager::reportConnectionCompletion);
  deferredDeliveryTimer_.setSingleShot(true);
  connect(&deferredDeliveryTimer_, &QTimer::timeout,
      this, &SharedChannelManager::processDeferredDeliveries);
  if (QCoreApplication *core = QCoreApplication::instance()) {
    connect(core, &QCoreApplication::aboutToQuit, this,
        &SharedChannelManager::shutdown);
  }
}

SharedChannelManager::~SharedChannelManager()
{
  acceptingCallbacks_.store(false, std::memory_order_release);
  gSharedChannelManager.store(nullptr, std::memory_order_release);
  shutdown();
}

SubscriptionHandle SharedChannelManager::subscribe(
    const QString &pvName,
    chtype requestedType,
    long elementCount,
    ChannelValueCallback valueCallback,
    ChannelConnectionCallback connectionCallback,
    ChannelAccessRightsCallback accessRightsCallback,
    ChannelDeliveryMode deliveryMode)
{
  if (pvName.trimmed().isEmpty() || !valueCallback) {
    return SubscriptionHandle();
  }

  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    qWarning() << "SharedChannelManager: CA context not available";
    return SubscriptionHandle();
  }

  SharedChannelKey key;
  key.pvName = pvName.trimmed();
  key.requestedType = requestedType;
  key.elementCount = elementCount;

  SharedChannel *channel = findOrCreateChannel(key);
  if (!channel) {
    return SubscriptionHandle();
  }

  /* Create subscriber entry */
  quint64 subId = nextSubscriptionId_++;
  Subscriber sub;
  sub.id = subId;
  sub.valueCallback = std::move(valueCallback);
  sub.connectionCallback = std::move(connectionCallback);
  sub.accessRightsCallback = std::move(accessRightsCallback);
  sub.deliveryMode = deliveryMode;

  channel->subscribers.insert(subId, std::move(sub));
  subscriptionToChannel_.insert(subId, channel);

  if (channel->connected) {
    scheduleInitialDelivery(subId);
  }

  return SubscriptionHandle(subId, this);
}

void SharedChannelManager::unsubscribe(quint64 subscriptionId)
{
  auto it = subscriptionToChannel_.find(subscriptionId);
  if (it == subscriptionToChannel_.end()) {
    return;
  }

  SharedChannel *channel = it.value();
  subscriptionToChannel_.erase(it);

  channel->subscribers.remove(subscriptionId);

  /* Destroy channel if no more subscribers */
  destroyChannelIfUnused(channel);
}

void SharedChannelManager::scheduleInitialDelivery(quint64 subscriptionId)
{
  QTimer::singleShot(0, this, [this, subscriptionId]() {
    deliverInitialState(subscriptionId);
  });
}

void SharedChannelManager::deliverInitialState(quint64 subscriptionId)
{
  auto it = subscriptionToChannel_.find(subscriptionId);
  if (it == subscriptionToChannel_.end()) {
    return;
  }

  SharedChannel *channel = it.value();
  if (!channel) {
    return;
  }

  ++channel->dispatchDepth;

  if (channel->connected) {
    if (Subscriber *sub = findSubscriber(channel, subscriptionId)) {
      if (sub->connectionCallback) {
        const SharedChannelData data = channel->cachedData;
        auto callback = sub->connectionCallback;
        callback(true, data);
      }
    }

    if (Subscriber *sub = findSubscriber(channel, subscriptionId)) {
      if (sub->accessRightsCallback) {
        auto callback = sub->accessRightsCallback;
        callback(channel->canRead, channel->canWrite);
      }
    }

    if (channel->cachedData.hasValue) {
      if (Subscriber *sub = findSubscriber(channel, subscriptionId)) {
        if (sub->valueCallback) {
          const SharedChannelData data = channel->cachedData;
          auto callback = sub->valueCallback;
          callback(data);
        }
      }
    }
  }

  --channel->dispatchDepth;
  if (channel->dispatchDepth == 0 && channel->destroyPending) {
    destroyChannelIfUnused(channel);
  }
}

SharedChannelManager::Subscriber *SharedChannelManager::findSubscriber(
    SharedChannel *channel, quint64 subscriptionId)
{
  if (!channel) {
    return nullptr;
  }

  auto it = channel->subscribers.find(subscriptionId);
  return it == channel->subscribers.end() ? nullptr : &it.value();
}

void SharedChannelManager::dispatchConnectionCallbacks(SharedChannel *channel,
    bool connected)
{
  if (!channel) {
    return;
  }

  QList<quint64> subscriberIds;
  subscriberIds.reserve(channel->subscribers.size());
  subscriberIds = channel->subscribers.keys();

  const SharedChannelData data = channel->cachedData;
  ++channel->dispatchDepth;
  for (quint64 subscriberId : subscriberIds) {
    Subscriber *sub = findSubscriber(channel, subscriberId);
    if (!sub || !sub->connectionCallback) {
      continue;
    }
    auto callback = sub->connectionCallback;
    callback(connected, data);
  }
  --channel->dispatchDepth;

  if (channel->dispatchDepth == 0 && channel->destroyPending) {
    destroyChannelIfUnused(channel);
  }
}

void SharedChannelManager::dispatchValueCallbacks(SharedChannel *channel,
    ChannelDeliveryMode deliveryMode)
{
  if (!channel) {
    return;
  }

  QList<quint64> subscriberIds;
  subscriberIds.reserve(channel->subscribers.size());
  subscriberIds = channel->subscribers.keys();

  const SharedChannelData data = channel->cachedData;
  ++channel->dispatchDepth;
  for (quint64 subscriberId : subscriberIds) {
    Subscriber *sub = findSubscriber(channel, subscriberId);
    if (!sub || sub->deliveryMode != deliveryMode || !sub->valueCallback) {
      continue;
    }
    auto callback = sub->valueCallback;
    callback(data);
  }
  --channel->dispatchDepth;

  if (channel->dispatchDepth == 0 && channel->destroyPending) {
    destroyChannelIfUnused(channel);
  }
}

void SharedChannelManager::dispatchAccessRightsCallbacks(SharedChannel *channel,
    bool canRead, bool canWrite)
{
  if (!channel) {
    return;
  }

  QList<quint64> subscriberIds;
  subscriberIds.reserve(channel->subscribers.size());
  subscriberIds = channel->subscribers.keys();

  ++channel->dispatchDepth;
  for (quint64 subscriberId : subscriberIds) {
    Subscriber *sub = findSubscriber(channel, subscriberId);
    if (!sub || !sub->accessRightsCallback) {
      continue;
    }
    auto callback = sub->accessRightsCallback;
    callback(canRead, canWrite);
  }
  --channel->dispatchDepth;

  if (channel->dispatchDepth == 0 && channel->destroyPending) {
    destroyChannelIfUnused(channel);
  }
}

SharedChannelManager::SharedChannel *SharedChannelManager::findOrCreateChannel(
    const SharedChannelKey &key)
{
  auto it = channels_.find(key);
  if (it != channels_.end()) {
    return it.value();
  }

  /* Create new channel */
  auto *channel = new SharedChannel;
  channel->key = key;
  if (nextChannelInstanceId_
      > static_cast<quint64>(std::numeric_limits<quintptr>::max())) {
    qWarning() << "SharedChannelManager: channel instance id overflow";
    delete channel;
    return nullptr;
  }
  channel->instanceId = nextChannelInstanceId_++;
  channel->cachedData.connected = false;

  QByteArray pvBytes = key.pvName.toLatin1();
  {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    callbackChannels_.insert(channel->instanceId);
  }
  int status = ca_create_channel(
      pvBytes.constData(),
      &SharedChannelManager::connectionCallback,
      callbackUserDataForInstanceId(channel->instanceId),
      CA_PRIORITY_DEFAULT,
      &channel->channelId);

  if (status != ECA_NORMAL) {
    qWarning() << "SharedChannelManager: ca_create_channel failed for"
               << key.pvName << ":" << ca_message(status);
    removeCallbackChannel(channel->instanceId);
    delete channel;
    return nullptr;
  }

  /* Store instance id so CA callbacks never touch freed SharedChannel memory. */
  ca_set_puser(channel->channelId,
      callbackUserDataForInstanceId(channel->instanceId));

  /* Register access rights callback */
  ca_replace_access_rights_event(channel->channelId,
      &SharedChannelManager::accessRightsCallback);

  StatisticsTracker::instance().registerChannelCreated();
  channels_.insert(key, channel);
  instanceIdToChannel_.insert(channel->instanceId, channel);
  
  /* With preemptive callbacks, CA processes events on its own thread.
   * We just need to flush periodically to ensure requests are sent. */
  static int channelsCreatedSinceFlush = 0;
  channelsCreatedSinceFlush++;
  if (channelsCreatedSinceFlush >= 100) {
    channelsCreatedSinceFlush = 0;
    ca_flush_io();
  } else {
    scheduleDeferredFlush();
  }

  return channel;
}

void SharedChannelManager::destroyChannelIfUnused(SharedChannel *channel)
{
  if (!channel) {
    return;
  }
  if (!channel->subscribers.isEmpty()) {
    channel->destroyPending = false;
    return;
  }
  if (channel->dispatchDepth > 0) {
    channel->destroyPending = true;
    return;
  }
  channel->destroyPending = false;

  removeCallbackChannel(channel->instanceId);
  /* Remove from hash */
  channels_.remove(channel->key);
  instanceIdToChannel_.remove(channel->instanceId);

  /* Clean up CA resources */
  ChannelAccessContext *context = ChannelAccessContext::instanceIfExists();
  const bool canUseCa = context && context->isInitialized();
  if (channel->subscriptionId) {
    if (canUseCa) {
      ca_clear_subscription(channel->subscriptionId);
    }
    channel->subscriptionId = nullptr;
  }
  if (channel->controlSubscriptionId) {
    if (canUseCa) {
      ca_clear_subscription(channel->controlSubscriptionId);
    }
    channel->controlSubscriptionId = nullptr;
  }
  if (channel->channelId) {
    if (canUseCa) {
      /* Remove access rights callback before clearing channel. */
      ca_replace_access_rights_event(channel->channelId, nullptr);
      ca_set_puser(channel->channelId, nullptr);
      if (channel->connected) {
        StatisticsTracker::instance().registerChannelDisconnected();
        connectedChannelCount_ = std::max(0, connectedChannelCount_ - 1);
      }
      ca_clear_channel(channel->channelId);
      StatisticsTracker::instance().registerChannelDestroyed();
    }
    channel->channelId = nullptr;
  }

  /* Closing a display clears each of its channels: one flush on the next
   * event-loop turn sends all the clears, not a socket write per channel. */
  if (canUseCa) {
    scheduleDeferredFlush();
  }
  delete channel;
}

void SharedChannelManager::subscribeToChannel(SharedChannel *channel)
{
  if (!channel || channel->subscribed || !channel->channelId) {
    return;
  }

  long count = channel->key.elementCount;
  if (count == 0) {
    count = std::max<long>(ca_element_count(channel->channelId), 1);
  }

  int status = ca_create_subscription(
      channel->key.requestedType,
      count,
      channel->channelId,
      DBE_VALUE | DBE_ALARM,
      &SharedChannelManager::valueCallback,
      callbackUserDataForInstanceId(channel->instanceId),
      &channel->subscriptionId);

  if (status != ECA_NORMAL) {
    qWarning() << "SharedChannelManager: ca_create_subscription failed for"
               << channel->key.pvName << ":" << ca_message(status);
    return;
  }

  channel->subscribed = true;
  scheduleDeferredFlush();
}

SharedChannelManager::SharedChannel *SharedChannelManager::findChannelByInstanceId(
    quint64 channelInstanceId) const
{
  return instanceIdToChannel_.value(channelInstanceId, nullptr);
}

void SharedChannelManager::requestControlInfo(SharedChannel *channel)
{
  if (!channel || !channel->channelId || channel->controlSubscriptionId) {
    return;
  }

  /* Use cached field type from connection callback */
  short fieldType = channel->cachedData.nativeFieldType;
  chtype controlType = 0;

  switch (fieldType) {
  case DBR_ENUM:
    controlType = DBR_CTRL_ENUM;
    break;
  case DBR_CHAR:
  case DBR_SHORT:
  case DBR_LONG:
  case DBR_FLOAT:
  case DBR_DOUBLE:
    controlType = DBR_CTRL_DOUBLE;
    break;
  default:
    return;
  }

  /* A property subscription supplies initial metadata and subsequent
   * changes even when the PV value itself stays constant. */
  int status = ca_create_subscription(
      controlType,
      1,
      channel->channelId,
      DBE_PROPERTY,
      &SharedChannelManager::controlInfoCallback,
      callbackUserDataForInstanceId(channel->instanceId),
      &channel->controlSubscriptionId);

  if (status == ECA_NORMAL) {
    scheduleDeferredFlush();
  } else {
    channel->controlSubscriptionId = nullptr;
    qWarning() << "SharedChannelManager: metadata subscription failed for"
               << channel->key.pvName << ":" << ca_message(status);
  }
}

void SharedChannelManager::connectionCallback(connection_handler_args args)
{
  if (!args.chid) {
    return;
  }
  SharedChannelManager *manager = SharedChannelManager::instanceIfExists();
  if (!manager
      || !manager->acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  const quint64 channelInstanceId =
      channelInstanceIdFromUserData(ca_puser(args.chid));
  if (channelInstanceId == 0) {
    return;
  }
  bool connected = (args.op == CA_OP_CONN_UP);

  /* Capture native type info while still on CA thread */
  short nativeType = connected ? ca_field_type(args.chid) : -1;
  long nativeCount = connected ? ca_element_count(args.chid) : 0;

  CallbackEvent event;
  event.kind = CallbackKind::kConnection;
  event.channelInstanceId = channelInstanceId;
  event.firstFlag = connected;
  event.type = nativeType;
  event.count = nativeCount;
  manager->queueCallbackEvent(std::move(event));
}

void SharedChannelManager::valueCallback(event_handler_args args)
{
  SharedChannelManager *manager = SharedChannelManager::instanceIfExists();
  if (!manager
      || !manager->acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  const quint64 channelInstanceId = channelInstanceIdFromUserData(args.usr);
  if (channelInstanceId == 0) {
    return;
  }

  CallbackEvent event;
  event.kind = CallbackKind::kValue;
  event.channelInstanceId = channelInstanceId;
  event.status = args.status;
  event.type = args.type;
  event.count = args.count;
  manager->queueCallbackEvent(std::move(event), args.dbr,
      callbackPayloadSize(args));
}

void SharedChannelManager::controlInfoCallback(event_handler_args args)
{
  SharedChannelManager *manager = SharedChannelManager::instanceIfExists();
  if (!manager
      || !manager->acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  const quint64 channelInstanceId = channelInstanceIdFromUserData(args.usr);
  if (channelInstanceId == 0) {
    return;
  }

  CallbackEvent event;
  event.kind = CallbackKind::kControlInfo;
  event.channelInstanceId = channelInstanceId;
  event.status = args.status;
  event.type = args.type;
  manager->queueCallbackEvent(std::move(event), args.dbr,
      callbackPayloadSize(args));
}

void SharedChannelManager::accessRightsCallback(access_rights_handler_args args)
{
  if (!args.chid) {
    return;
  }
  SharedChannelManager *manager = SharedChannelManager::instanceIfExists();
  if (!manager
      || !manager->acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  const quint64 channelInstanceId =
      channelInstanceIdFromUserData(ca_puser(args.chid));
  if (channelInstanceId == 0) {
    return;
  }
  bool canRead = ca_read_access(args.chid) != 0;
  bool canWrite = ca_write_access(args.chid) != 0;

  CallbackEvent event;
  event.kind = CallbackKind::kAccessRights;
  event.channelInstanceId = channelInstanceId;
  event.firstFlag = canRead;
  event.secondFlag = canWrite;
  manager->queueCallbackEvent(std::move(event));
}

void SharedChannelManager::queueCallbackEvent(CallbackEvent event,
    const void *data, size_t dataBytes)
{
  bool schedule = false;
  {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    if (!acceptingCallbacks_.load(std::memory_order_acquire)
        || !callbackChannels_.contains(event.channelInstanceId)) {
      return;
    }
    if (dataBytes > kMaximumCallbackPayloadBytes) {
      ++droppedCallbackEvents_;
    } else {
      const bool lifecycle = event.kind == CallbackKind::kConnection
          || event.kind == CallbackKind::kAccessRights;
      const auto countOverloaded = [this]() {
        return callbackEvents_.size() >= kMaximumCallbackEvents;
      };
      const auto bytesOverloaded = [this, dataBytes]() {
        return callbackBytes_ + dataBytes > kMaximumCallbackBytes;
      };
      /* A superseded event is coalesced: its channel keeps a newer state
       * of the same kind. Only an event lost without one is a discard. */
      const auto eraseEvent = [this](std::deque<CallbackEvent>::iterator it,
          bool superseded) {
        noteCallbackEventRemoved(*it);
        callbackBytes_ -= it->data.size();
        if (superseded) {
          ++coalescedCallbackEvents_;
        } else {
          ++droppedCallbackEvents_;
        }
        return callbackEvents_.erase(it);
      };
      /* The oldest value or metadata event that a newer one of the same
       * channel and kind supersedes, counting this event as queued. A
       * channel's newest state is never discarded to make room for other
       * channels: it may be the last the channel ever sends (a record that
       * never processes again), and losing it left large displays partly
       * unfilled after their initial burst of connections. */
      const QPair<quint64, int> incomingKey(event.channelInstanceId,
          static_cast<int>(event.kind));
      const auto oldestSuperseded = [&]() {
        const bool supersedesQueued = !lifecycle
            && queuedPayloadEvents_.contains(incomingKey);
        if (supersededPayloadEvents_ == 0 && !supersedesQueued) {
          return callbackEvents_.end();
        }
        return std::find_if(callbackEvents_.begin(), callbackEvents_.end(),
            [&](const CallbackEvent &queued) {
              if (queued.kind != CallbackKind::kValue
                  && queued.kind != CallbackKind::kControlInfo) {
                return false;
              }
              const QPair<quint64, int> key(queued.channelInstanceId,
                  static_cast<int>(queued.kind));
              return queuedPayloadEvents_.value(key) > 1
                  || (supersedesQueued && key == incomingKey);
            });
      };
      /* Preserve ordinary ordered bursts, including triggers and alarms.
       * Under overload replace this channel's older lifecycle state, then
       * append the newest state after all surviving older events. A reconnect
       * must retain the last disconnect in its original position: processing
       * it clears the previous epoch's values, metadata and subscriptions.
       * Never discard another channel's sole lifecycle notification.
       * Scan only when this channel has older state of this kind queued:
       * a connection storm of distinct channels must not rescan the whole
       * inbox for every event while CA holds the lock. */
      int olderLifecycle = lifecycle
          && (countOverloaded() || bytesOverloaded())
          ? queuedLifecycleEvents_.value(incomingKey) : 0;
      if (olderLifecycle > 0) {
        bool retainedDisconnect = false;
        for (size_t index = callbackEvents_.size();
             index > 0 && olderLifecycle > 0; --index) {
          auto it = callbackEvents_.begin()
              + static_cast<std::deque<CallbackEvent>::difference_type>(index - 1);
          if (it->channelInstanceId == event.channelInstanceId
              && it->kind == event.kind) {
            --olderLifecycle;
            if (event.kind == CallbackKind::kConnection && event.firstFlag
                && !it->firstFlag && !retainedDisconnect) {
              retainedDisconnect = true;
              continue;
            }
            eraseEvent(it, true);
          }
        }
      }
      /* At capacity a superseded state makes room, so a single channel's
       * burst keeps its newest events. Without one the event is kept beyond
       * the capacity: lifecycle events carry no payload, and each active ID
       * retains at most its newest value and metadata in addition to the
       * fixed capacity. */
      if (countOverloaded()) {
        auto victim = oldestSuperseded();
        if (victim != callbackEvents_.end()) {
          eraseEvent(victim, true);
        }
      }
      /* The byte bound holds: superseded states go first, then, only as a
       * last resort, the oldest values. */
      while (bytesOverloaded()) {
        auto victim = oldestSuperseded();
        bool superseded = victim != callbackEvents_.end();
        if (!superseded) {
          victim = std::find_if(callbackEvents_.begin(), callbackEvents_.end(),
              [](const CallbackEvent &queued) {
                return queued.kind == CallbackKind::kValue;
              });
        }
        if (victim == callbackEvents_.end()) {
          break;
        }
        eraseEvent(victim, superseded);
      }
      if (bytesOverloaded()) {
        ++droppedCallbackEvents_;
      } else {
        if (data && dataBytes > 0) {
          event.data = QByteArray(static_cast<const char *>(data),
              static_cast<int>(dataBytes));
        }
        callbackBytes_ += event.data.size();
        noteCallbackEventQueued(event);
        callbackEvents_.push_back(std::move(event));
      }
    }
    if (!callbackDrainScheduled_) {
      callbackDrainScheduled_ = true;
      schedule = true;
    }
  }
  if (schedule) {
    QMetaObject::invokeMethod(this, [this]() { drainCallbackEvents(); },
        Qt::QueuedConnection);
  }
}

/* Called with callbackMutex_ held. */
void SharedChannelManager::noteCallbackEventQueued(const CallbackEvent &event)
{
  if (event.kind != CallbackKind::kValue
      && event.kind != CallbackKind::kControlInfo) {
    ++queuedLifecycleEvents_[qMakePair(event.channelInstanceId,
        static_cast<int>(event.kind))];
    return;
  }
  int &count = queuedPayloadEvents_[qMakePair(event.channelInstanceId,
      static_cast<int>(event.kind))];
  if (count > 0) {
    ++supersededPayloadEvents_;
  }
  ++count;
}

/* Called with callbackMutex_ held. */
void SharedChannelManager::noteCallbackEventRemoved(const CallbackEvent &event)
{
  if (event.kind != CallbackKind::kValue
      && event.kind != CallbackKind::kControlInfo) {
    auto lifecycle = queuedLifecycleEvents_.find(qMakePair(
        event.channelInstanceId, static_cast<int>(event.kind)));
    if (lifecycle != queuedLifecycleEvents_.end() && --lifecycle.value() <= 0) {
      queuedLifecycleEvents_.erase(lifecycle);
    }
    return;
  }
  const QPair<quint64, int> key(event.channelInstanceId,
      static_cast<int>(event.kind));
  auto it = queuedPayloadEvents_.find(key);
  if (it == queuedPayloadEvents_.end()) {
    return;
  }
  if (it.value() > 1) {
    --supersededPayloadEvents_;
    --it.value();
  } else {
    queuedPayloadEvents_.erase(it);
  }
}

void SharedChannelManager::removeCallbackChannel(quint64 channelInstanceId)
{
  std::lock_guard<std::mutex> lock(callbackMutex_);
  callbackChannels_.remove(channelInstanceId);
  /* Closing a display releases each of its channels. Scan the inbox only
   * for a channel with events still queued, and only until they are all
   * found: a full scan per channel made closing a large display scale with
   * channels times queued events. */
  int queued = 0;
  for (CallbackKind kind : {CallbackKind::kConnection, CallbackKind::kValue,
       CallbackKind::kControlInfo, CallbackKind::kAccessRights}) {
    const auto key = qMakePair(channelInstanceId, static_cast<int>(kind));
    queued += (kind == CallbackKind::kValue
                  || kind == CallbackKind::kControlInfo)
        ? queuedPayloadEvents_.value(key)
        : queuedLifecycleEvents_.value(key);
  }
  for (auto it = callbackEvents_.begin();
       queued > 0 && it != callbackEvents_.end();) {
    if (it->channelInstanceId == channelInstanceId) {
      noteCallbackEventRemoved(*it);
      callbackBytes_ -= it->data.size();
      it = callbackEvents_.erase(it);
      --queued;
    } else {
      ++it;
    }
  }
}

void SharedChannelManager::drainCallbackEvents()
{
  /* Take one event at a time so a batch cannot retain another inbox-sized
   * allocation while CA refills it. Yield to Qt after a bounded batch, or
   * after a few milliseconds once that batch is done: a connection storm
   * of thousands of channels then needs tens of event-loop turns rather
   * than hundreds, while paints and input still run several times a
   * frame. */
  QElapsedTimer budget;
  budget.start();
  for (size_t index = 0; index < kCallbackDrainMaximum; ++index) {
    if (index >= kCallbackDrainBatch
        && budget.elapsed() >= kCallbackDrainBudgetMs) {
      break;
    }
    CallbackEvent event;
    {
      std::lock_guard<std::mutex> lock(callbackMutex_);
      if (callbackEvents_.empty()) {
        break;
      }
      event = std::move(callbackEvents_.front());
      callbackEvents_.pop_front();
      noteCallbackEventRemoved(event);
      callbackBytes_ -= event.data.size();
    }
    switch (event.kind) {
    case CallbackKind::kConnection:
      onConnectionChanged(event.channelInstanceId, event.firstFlag,
          static_cast<short>(event.type), event.count);
      break;
    case CallbackKind::kValue:
      onValueReceived(event.channelInstanceId, std::move(event.data),
          event.status, event.type, event.count);
      break;
    case CallbackKind::kControlInfo:
      onControlInfoReceived(event.channelInstanceId, std::move(event.data),
          event.status, event.type);
      break;
    case CallbackKind::kAccessRights:
      onAccessRightsChanged(event.channelInstanceId,
          event.firstFlag, event.secondFlag);
      break;
    }
  }
  quint64 dropped = 0;
  bool schedule = false;
  {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    dropped = droppedCallbackEvents_;
    schedule = !callbackEvents_.empty();
    if (!schedule) {
      callbackDrainScheduled_ = false;
    }
  }
  /* Coalescing an older state of the same channel is not a loss: only
   * events whose channel kept no newer state are reported. */
  if (dropped != reportedDroppedCallbackEvents_
      && deliveryTimer_.elapsed() - lastCallbackWarningMs_ >= 5000) {
    qWarning() << "QtEDM: bounded CA inbox discarded"
               << dropped - reportedDroppedCallbackEvents_
               << "events with no newer state (invalid payloads, payloads "
                  "over 64 MiB, or over 128 MiB of waveforms queued)";
    reportedDroppedCallbackEvents_ = dropped;
    lastCallbackWarningMs_ = deliveryTimer_.elapsed();
  }
  if (schedule) {
    QMetaObject::invokeMethod(this, [this]() { drainCallbackEvents(); },
        Qt::QueuedConnection);
  }
}

/* Slot implementations - these run on the main Qt thread */

void SharedChannelManager::onConnectionChanged(quint64 channelInstanceId,
    bool connected,
                                                short nativeType, long nativeCount)
{
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  SharedChannel *channel = findChannelByInstanceId(channelInstanceId);
  if (!channel) {
    return;
  }

  /* Store the native type info (captured on CA thread) */
  channel->cachedData.nativeFieldType = nativeType;
  channel->cachedData.nativeElementCount = nativeCount;

  handleConnection(channel, connected);
}

void SharedChannelManager::onValueReceived(quint64 channelInstanceId,
    QByteArray eventData, int status, long type, long count)
{
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  SharedChannel *channel = findChannelByInstanceId(channelInstanceId);
  if (!channel) {
    return;
  }

  /* Reconstruct event_handler_args from the copied data */
  event_handler_args args;
  args.usr = channel;
  args.chid = channel->channelId;
  args.type = type;
  args.count = count;
  args.status = status;
  args.dbr = eventData.isEmpty() ? nullptr : eventData.constData();
  
  handleValue(channel, args);
}

void SharedChannelManager::onDeferredValueNotify(quint64 channelInstanceId,
    ChannelDeliveryMode deliveryMode)
{
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  SharedChannel *channel = findChannelByInstanceId(channelInstanceId);
  if (!channel) {
    return;
  }

  DeliveryState &delivery =
      deliveryMode == ChannelDeliveryMode::kPassive
      ? channel->passiveDelivery : channel->realtimeDelivery;
  if (!delivery.notifyPending) {
    return;
  }
  delivery.notifyPending = false;

  SharedChannelData &data = channel->cachedData;
  if (!data.hasValue) {
    return;
  }

  delivery.lastNotifyTimeMs = deliveryTimer_.elapsed();
  ++channel->updateCount;
  dispatchValueCallbacks(channel, deliveryMode);
}

bool SharedChannelManager::hasValueSubscribers(const SharedChannel *channel,
    ChannelDeliveryMode deliveryMode) const
{
  for (const Subscriber &sub : channel->subscribers) {
    if (sub.deliveryMode == deliveryMode && sub.valueCallback) {
      return true;
    }
  }
  return false;
}

void SharedChannelManager::queueDeferredDelivery(quint64 channelInstanceId,
    ChannelDeliveryMode deliveryMode, qint64 dueMs)
{
  DeferredDelivery deferred;
  deferred.channelInstanceId = channelInstanceId;
  deferred.deliveryMode = deliveryMode;
  deferred.dueMs = dueMs;
  deferredDeliveries_.push_back(deferred);
  if (deferredDeliveryDueMs_ >= 0 && deferredDeliveryDueMs_ <= dueMs) {
    return;
  }
  deferredDeliveryDueMs_ = dueMs;
  deferredDeliveryTimer_.start(static_cast<int>(
      std::max<qint64>(0, dueMs - deliveryTimer_.elapsed())));
}

void SharedChannelManager::processDeferredDeliveries()
{
  deferredDeliveryDueMs_ = -1;
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    deferredDeliveries_.clear();
    return;
  }
  /* Deliveries may destroy channels or queue new deferrals; work from a
   * private list, and look each channel up again by its instance id. */
  std::vector<DeferredDelivery> deferred;
  deferred.swap(deferredDeliveries_);
  const qint64 nowMs = deliveryTimer_.elapsed();
  std::vector<DeferredDelivery> later;
  for (const DeferredDelivery &entry : deferred) {
    if (entry.dueMs <= nowMs + kDeferredDeliverySlackMs) {
      onDeferredValueNotify(entry.channelInstanceId, entry.deliveryMode);
    } else {
      later.push_back(entry);
    }
  }
  for (const DeferredDelivery &entry : later) {
    queueDeferredDelivery(entry.channelInstanceId, entry.deliveryMode,
        entry.dueMs);
  }
}

void SharedChannelManager::onControlInfoReceived(quint64 channelInstanceId,
    QByteArray eventData, int status, long type)
{
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  SharedChannel *channel = findChannelByInstanceId(channelInstanceId);
  if (!channel) {
    return;
  }

  /* Reconstruct event_handler_args from the copied data */
  event_handler_args args;
  args.usr = channel;
  args.chid = channel->channelId;
  args.type = type;
  args.count = 1;
  args.status = status;
  args.dbr = eventData.isEmpty() ? nullptr : eventData.constData();
  
  handleControlInfo(channel, args);
}

void SharedChannelManager::onAccessRightsChanged(quint64 channelInstanceId,
    bool canRead, bool canWrite)
{
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  SharedChannel *channel = findChannelByInstanceId(channelInstanceId);
  if (!channel) {
    return;
  }

  handleAccessRights(channel, canRead, canWrite);
}

void SharedChannelManager::handleConnection(SharedChannel *channel, bool connected)
{
  if (!channel) {
    return;
  }

  bool wasConnected = channel->connected;
  channel->connected = connected;
  channel->cachedData.connected = connected;

  if (connected) {
    if (!wasConnected) {
      StatisticsTracker::instance().registerChannelConnected();
      ++connectedChannelCount_;
      if (StartupTiming::instance().isEnabled()) {
        ++totalConnectionsMade_;
        lastConnectedPvName_ = channel->key.pvName;
      /* Report first connection for timing diagnostics */
      if (!firstConnectionReported_) {
        firstConnectionReported_ = true;
        expectedChannelCount_ = channels_.size();
        QTEDM_TIMING_MARK_COUNT("PV channels created", expectedChannelCount_);
        QTEDM_TIMING_MARK_DETAIL("First PV connection", channel->key.pvName);
      }
      /* Report connection milestones */
      if (expectedChannelCount_ > 0) {
        int pct = (totalConnectionsMade_ * 100) / expectedChannelCount_;
        if (!connection10Reported_ && pct >= 10) {
          connection10Reported_ = true;
          QTEDM_TIMING_MARK_COUNT("PV connections: 10% complete", totalConnectionsMade_);
        }
        if (!connection25Reported_ && pct >= 25) {
          connection25Reported_ = true;
          QTEDM_TIMING_MARK_COUNT("PV connections: 25% complete", totalConnectionsMade_);
        }
        if (!connection50Reported_ && pct >= 50) {
          connection50Reported_ = true;
          QTEDM_TIMING_MARK_COUNT("PV connections: 50% complete", totalConnectionsMade_);
        }
        if (!connection75Reported_ && pct >= 75) {
          connection75Reported_ = true;
          QTEDM_TIMING_MARK_COUNT("PV connections: 75% complete", totalConnectionsMade_);
        }
        if (!connection90Reported_ && pct >= 90) {
          connection90Reported_ = true;
          QTEDM_TIMING_MARK_COUNT("PV connections: 90% complete", totalConnectionsMade_);
        }
      }
      /* Check if all channels are now connected */
      if (!lastConnectionReported_ && totalConnectionsMade_ == channels_.size()) {
        lastConnectionReported_ = true;
        QTEDM_TIMING_MARK_COUNT("All PVs connected, total", totalConnectionsMade_);
        QTEDM_TIMING_MARK_DETAIL("Last PV connection", channel->key.pvName);
      }
      }
    }

    /* Native type info is already set by onConnectionChanged() which 
     * captured it on the CA thread before queuing to main thread. */

    /* Subscribe and request control info */
    subscribeToChannel(channel);
    requestControlInfo(channel);
  } else {
    if (wasConnected) {
      StatisticsTracker::instance().registerChannelDisconnected();
      connectedChannelCount_ = std::max(0, connectedChannelCount_ - 1);
    }

    /* Reset both rights caches for this connection epoch. The inbox may
     * coalesce an intermediate denied-access event during an IOC outage;
     * restoring the same rights must still notify control subscribers. */
    channel->canRead = false;
    channel->canWrite = false;
    /* The replacement IOC may publish different types, units and choices.
     * Discard the entire sample, including any retained waveform. */
    channel->cachedData = SharedChannelData{};
    channel->realtimeDelivery = DeliveryState{};
    channel->passiveDelivery = DeliveryState{};
    /* A reconnect starts a new value epoch. The first fresh sample must be
     * delivered even when it equals the last value from the old circuit. */
    channel->lastNotifiedSeverity = -1;
    channel->subscribed = false;
    if (channel->subscriptionId) {
      ca_clear_subscription(channel->subscriptionId);
      channel->subscriptionId = nullptr;
    }
    if (channel->controlSubscriptionId) {
      ca_clear_subscription(channel->controlSubscriptionId);
      channel->controlSubscriptionId = nullptr;
    }
  }

  scheduleConnectionCompletionReport();

  /* Notify all subscribers of connection state change */
  dispatchConnectionCallbacks(channel, connected);
}

void SharedChannelManager::handleValue(SharedChannel *channel,
    const event_handler_args &args)
{
  if (!channel || !args.dbr || args.status != ECA_NORMAL) {
    return;
  }

  StatisticsTracker::instance().registerCaEvent();

  if (StartupTiming::instance().isEnabled()) {
    /* Track values for timing diagnostics only when explicitly enabled. */
    const bool isFirstValueForChannel = !channel->cachedData.hasValue;
    if (isFirstValueForChannel) {
      ++totalValuesReceived_;
      lastValuePvName_ = channel->key.pvName;
    }
    if (!firstValueReported_) {
      firstValueReported_ = true;
      QTEDM_TIMING_MARK_DETAIL("First PV value received", channel->key.pvName);
    }
    const int connectedCount = connectedChannelCount_;
    if (connectedCount > 0 && isFirstValueForChannel) {
      const int pct = (totalValuesReceived_ * 100) / connectedCount;
      if (!value10Reported_ && pct >= 10) {
        value10Reported_ = true;
        QTEDM_TIMING_MARK_COUNT("PV values: 10% complete", totalValuesReceived_);
      }
      if (!value25Reported_ && pct >= 25) {
        value25Reported_ = true;
        QTEDM_TIMING_MARK_COUNT("PV values: 25% complete", totalValuesReceived_);
      }
      if (!value50Reported_ && pct >= 50) {
        value50Reported_ = true;
        QTEDM_TIMING_MARK_COUNT("PV values: 50% complete", totalValuesReceived_);
      }
      if (!value75Reported_ && pct >= 75) {
        value75Reported_ = true;
        QTEDM_TIMING_MARK_COUNT("PV values: 75% complete", totalValuesReceived_);
      }
      if (!value90Reported_ && pct >= 90) {
        value90Reported_ = true;
        QTEDM_TIMING_MARK_COUNT("PV values: 90% complete", totalValuesReceived_);
      }
    }
    if (!lastValueReported_ && isFirstValueForChannel
        && totalValuesReceived_ == connectedCount) {
      lastValueReported_ = true;
      QTEDM_TIMING_MARK_COUNT("All PVs have values, total",
          totalValuesReceived_);
      QTEDM_TIMING_MARK_DETAIL("PV values: all complete",
          QStringLiteral("values for %1 of %2 connected PVs")
              .arg(totalValuesReceived_)
              .arg(connectedCount));
      QTEDM_TIMING_MARK_DETAIL("Last PV value received",
          channel->key.pvName);
      StartupUiSettlingTracker::instance().markAllPvValuesReceived();
    }
  }

  SharedChannelData &data = channel->cachedData;

  const short previousStatus = data.status;
  const bool wasArray = data.isArray || data.isCharArray;

  /* Reset value type flags */
  data.isNumeric = false;
  data.isString = false;
  data.isEnum = false;
  data.isCharArray = false;
  data.isArray = false;
  data.stringValue.clear();
  data.stringArrayValue.clear();
  data.arrayValues.clear();
  data.charArrayValue.clear();

  switch (args.type) {
  case DBR_TIME_DOUBLE: {
    const auto *val = static_cast<const dbr_time_double *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count > 1) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const double *src = &val->value;
      std::memcpy(data.arrayValues.data(), src, args.count * sizeof(double));
      data.numericValue = val->value;
    } else {
      data.numericValue = val->value;
    }
    data.isNumeric = true;
    break;
  }
  case DBR_TIME_FLOAT: {
    const auto *val = static_cast<const dbr_time_float *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count > 1) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const float *src = &val->value;
      double *dst = data.arrayValues.data();
      for (long i = 0; i < args.count; ++i) {
        dst[i] = static_cast<double>(src[i]);
      }
      data.numericValue = static_cast<double>(val->value);
    } else {
      data.numericValue = static_cast<double>(val->value);
    }
    data.isNumeric = true;
    break;
  }
  case DBR_TIME_LONG: {
    const auto *val = static_cast<const dbr_time_long *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count > 1) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const dbr_long_t *src = &val->value;
      double *dst = data.arrayValues.data();
      for (long i = 0; i < args.count; ++i) {
        dst[i] = static_cast<double>(src[i]);
      }
      data.numericValue = static_cast<double>(val->value);
    } else {
      data.numericValue = static_cast<double>(val->value);
    }
    data.isNumeric = true;
    break;
  }
  case DBR_TIME_SHORT: {
    const auto *val = static_cast<const dbr_time_short *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count > 1) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const dbr_short_t *src = &val->value;
      double *dst = data.arrayValues.data();
      for (long i = 0; i < args.count; ++i) {
        dst[i] = static_cast<double>(src[i]);
      }
      data.numericValue = static_cast<double>(val->value);
    } else {
      data.numericValue = static_cast<double>(val->value);
    }
    data.isNumeric = true;
    break;
  }
  case DBR_TIME_CHAR: {
    const auto *val = static_cast<const dbr_time_char *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count > 1) {
      /* Treat as char array / string */
      data.isCharArray = true;
      const char *src = reinterpret_cast<const char *>(&val->value);
      data.charArrayValue = QByteArray(src, args.count);
      data.numericValue = static_cast<double>(
          static_cast<unsigned char>(val->value));
      data.isNumeric = true;
      /* Also provide as string (null-terminated) */
      int len = 0;
      for (int i = 0; i < args.count; ++i) {
        if (src[i] == '\0') {
          break;
        }
        ++len;
      }
      data.stringValue = QString::fromLatin1(src, len);
      data.isString = true;
    } else {
      data.numericValue = static_cast<double>(
          static_cast<unsigned char>(val->value));
      data.isNumeric = true;
    }
    break;
  }
  case DBR_TIME_ENUM: {
    const auto *val = static_cast<const dbr_time_enum *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    data.enumValue = val->value;
    data.numericValue = static_cast<double>(val->value);
    data.isEnum = true;
    data.isNumeric = true;
    if (args.count > 1) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const dbr_enum_t *src = &val->value;
      double *dst = data.arrayValues.data();
      for (long i = 0; i < args.count; ++i) {
        dst[i] = static_cast<double>(src[i]);
      }
    }
    /* String value from enum strings if available */
    if (data.hasControlInfo && val->value < data.enumStrings.size()) {
      data.stringValue = data.enumStrings.at(val->value);
      data.isString = true;
    }
    break;
  }
  case DBR_TIME_STRING: {
    const auto *val = static_cast<const dbr_time_string *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    data.stringValue = CaFieldUtils::text(val->value);
    data.isString = true;
    if (args.count > 1) {
      data.isArray = true;
      data.stringArrayValue.clear();
      data.stringArrayValue.reserve(static_cast<int>(args.count));
      const dbr_string_t *strings = &val->value;
      for (long i = 0; i < args.count; ++i) {
        data.stringArrayValue.append(CaFieldUtils::text(strings[i]));
      }
    }
    break;
  }
  default:
    return;
  }

  data.hasValue = true;

  /* Check if value or alarm state actually changed.
   * Skip notification if nothing changed to reduce CPU load. */
  const bool forceImmediate = channel->lastNotifiedSeverity < 0
      || data.severity != channel->lastNotifiedSeverity
      || data.status != previousStatus;
  /* A waveform can shrink to one element without changing its first value. */
  const bool valueChanged = wasArray || data.isArray || data.isCharArray
      || (data.isNumeric && data.numericValue != channel->lastNotifiedValue)
      || (data.isString && data.stringValue != channel->lastNotifiedString)
      || (data.isEnum && data.enumValue != channel->lastNotifiedEnum);
  if (!forceImmediate && !valueChanged) {
    return;
  }

  /* Update comparison state as soon as the newest value is retained. Pending
   * deliveries do not need to rescan or compare the payload. */
  channel->lastNotifiedValue = data.numericValue;
  channel->lastNotifiedSeverity = data.severity;
  channel->lastNotifiedString = data.stringValue;
  channel->lastNotifiedEnum = data.enumValue;

  const auto requestDelivery =
      [this, channel, forceImmediate](ChannelDeliveryMode deliveryMode) {
        /* Most channels have subscribers of one mode only. */
        if (!hasValueSubscribers(channel, deliveryMode)) {
          return;
        }
        DeliveryState &delivery =
            deliveryMode == ChannelDeliveryMode::kPassive
            ? channel->passiveDelivery : channel->realtimeDelivery;
        const qint64 interval =
            deliveryMode == ChannelDeliveryMode::kPassive
            ? kPassiveNotifyIntervalMs : kRealtimeNotifyIntervalMs;
        const qint64 nowMs = deliveryTimer_.elapsed();
        const qint64 elapsedMs = nowMs - delivery.lastNotifyTimeMs;
        if (!forceImmediate && delivery.lastNotifyTimeMs >= 0
            && elapsedMs < interval) {
          if (!delivery.notifyPending) {
            delivery.notifyPending = true;
            queueDeferredDelivery(channel->instanceId, deliveryMode,
                delivery.lastNotifyTimeMs + interval);
          }
          return;
        }
        delivery.lastNotifyTimeMs = nowMs;
        delivery.notifyPending = false;
        ++channel->updateCount;
        dispatchValueCallbacks(channel, deliveryMode);
      };
  ++channel->dispatchDepth;
  requestDelivery(ChannelDeliveryMode::kRealtime);
  requestDelivery(ChannelDeliveryMode::kPassive);
  --channel->dispatchDepth;
  if (channel->dispatchDepth == 0 && channel->destroyPending) {
    destroyChannelIfUnused(channel);
  }

      
}

void SharedChannelManager::handleControlInfo(SharedChannel *channel,
    const event_handler_args &args)
{
  if (!channel || !args.dbr || args.status != ECA_NORMAL) {
    return;
  }

  SharedChannelData &data = channel->cachedData;

  switch (args.type) {
  case DBR_CTRL_DOUBLE: {
    const auto *info = static_cast<const dbr_ctrl_double *>(args.dbr);
    double low = info->lower_disp_limit;
    double high = info->upper_disp_limit;

    if (!std::isfinite(low) || !std::isfinite(high)) {
      low = info->lower_ctrl_limit;
      high = info->upper_ctrl_limit;
    }

    const double orderedLow = std::min(low, high);
    double orderedHigh = std::max(low, high);
    if (orderedHigh == orderedLow) {
      orderedHigh = orderedLow + 1.0;
    }

    data.lopr = orderedLow;
    data.hopr = orderedHigh;
    data.displayLow = info->lower_disp_limit;
    data.displayHigh = info->upper_disp_limit;
    data.precision = info->precision;
    data.hasPrecision = (info->precision >= 0);
    data.units = CaFieldUtils::text(info->units);
    data.hasUnits = !data.units.trimmed().isEmpty();
    data.hasControlInfo = true;
    break;
  }
  case DBR_CTRL_ENUM: {
    const auto *info = static_cast<const dbr_ctrl_enum *>(args.dbr);
    data.enumStrings = CaFieldUtils::enumLabels(*info);
    /* MEDM's limits for an enum span its states. */
    data.displayLow = 0.0;
    data.displayHigh = static_cast<double>(data.enumStrings.size()) - 1.0;
    data.hasControlInfo = true;
    /* Update string value if we have an enum value */
    if (data.isEnum) {
      data.isString = data.enumValue < data.enumStrings.size();
      data.stringValue = data.isString
          ? data.enumStrings.at(data.enumValue) : QString();
      channel->lastNotifiedString = data.stringValue;
    }
    break;
  }
  default:
    break;
  }

  /* This delivers the latest sample too, superseding any queued delivery. */
  if (data.hasValue) {
    channel->realtimeDelivery.notifyPending = false;
    channel->passiveDelivery.notifyPending = false;
    ++channel->dispatchDepth;
    dispatchValueCallbacks(channel, ChannelDeliveryMode::kRealtime);
    dispatchValueCallbacks(channel, ChannelDeliveryMode::kPassive);
    --channel->dispatchDepth;
    if (channel->dispatchDepth == 0 && channel->destroyPending) {
      destroyChannelIfUnused(channel);
    }
  }
}

void SharedChannelManager::handleAccessRights(SharedChannel *channel,
    bool canRead, bool canWrite)
{
  if (!channel) {
    return;
  }

  bool changed = (channel->canRead != canRead) || (channel->canWrite != canWrite);
  channel->canRead = canRead;
  channel->canWrite = canWrite;
  channel->cachedData.canRead = canRead;
  channel->cachedData.canWrite = canWrite;

  if (changed) {
    /* Notify all subscribers of access rights change */
    dispatchAccessRightsCallbacks(channel, canRead, canWrite);
  }
}

bool SharedChannelManager::putValue(const QString &pvName, double value)
{
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return false;
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }

  /* Look for any existing channel with this PV name */
  chid putChannel = nullptr;
  for (auto *channel : channels_) {
    if (channel->key.pvName == trimmed && channel->connected) {
      putChannel = channel->channelId;
      break;
    }
  }

  if (!putChannel) {
    /* Create temporary channel for put - this is rare */
    QByteArray pvBytes = trimmed.toLatin1();
    int status = ca_create_channel(
        pvBytes.constData(), nullptr, nullptr, CA_PRIORITY_DEFAULT, &putChannel);
    if (status != ECA_NORMAL) {
      return false;
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return false;
    }
    int putStatus = ca_put(DBR_DOUBLE, putChannel, &value);
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putStatus == ECA_NORMAL;
  }

  /* Monitors show the value only when the IOC reports it. The IOC can
   * clamp, reject or override a write without posting a monitor, so the
   * requested value is never shown as the PV's current value. */
  int status = ca_put(DBR_DOUBLE, putChannel, &value);
  ca_flush_io();
  if (status == ECA_NORMAL) {
    deliverNextValueAfterPut(trimmed);
  }
  return status == ECA_NORMAL;
}

/* The control making a write shows the requested value until the IOC
 * reports one. When the IOC clamps or rejects the write it may post the
 * value it already held, which change detection would drop, leaving the
 * control showing a value the IOC never accepted. Start a new value epoch,
 * as a reconnect does, so the next value from the IOC is delivered. */
void SharedChannelManager::deliverNextValueAfterPut(const QString &pvName)
{
  for (auto *channel : channels_) {
    if (channel && channel->connected && channel->key.pvName == pvName) {
      channel->lastNotifiedSeverity = -1;
    }
  }
}

bool SharedChannelManager::putValue(const QString &pvName, const QString &value)
{
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return false;
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }

  /* Look for any existing channel with this PV name */
  chid putChannel = nullptr;
  for (auto *channel : channels_) {
    if (channel->key.pvName == trimmed && channel->connected) {
      putChannel = channel->channelId;
      break;
    }
  }

  QByteArray valueBytes = value.toLatin1();
  char strValue[MAX_STRING_SIZE];
  std::memset(strValue, 0, sizeof(strValue));
  std::strncpy(strValue, valueBytes.constData(),
      std::min<size_t>(valueBytes.size(), MAX_STRING_SIZE - 1));

  if (!putChannel) {
    QByteArray pvBytes = trimmed.toLatin1();
    int status = ca_create_channel(
        pvBytes.constData(), nullptr, nullptr, CA_PRIORITY_DEFAULT, &putChannel);
    if (status != ECA_NORMAL) {
      return false;
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return false;
    }
    int putStatus = ca_put(DBR_STRING, putChannel, strValue);
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putStatus == ECA_NORMAL;
  }

  int status = ca_put(DBR_STRING, putChannel, strValue);
  ca_flush_io();
  if (status == ECA_NORMAL) {
    deliverNextValueAfterPut(trimmed);
  }
  return status == ECA_NORMAL;
}

bool SharedChannelManager::putValue(const QString &pvName, dbr_enum_t value)
{
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return false;
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }

  chid putChannel = nullptr;
  for (auto *channel : channels_) {
    if (channel->key.pvName == trimmed && channel->connected) {
      putChannel = channel->channelId;
      break;
    }
  }

  if (!putChannel) {
    QByteArray pvBytes = trimmed.toLatin1();
    int status = ca_create_channel(
        pvBytes.constData(), nullptr, nullptr, CA_PRIORITY_DEFAULT, &putChannel);
    if (status != ECA_NORMAL) {
      return false;
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return false;
    }
    int putStatus = ca_put(DBR_ENUM, putChannel, &value);
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putStatus == ECA_NORMAL;
  }

  int status = ca_put(DBR_ENUM, putChannel, &value);
  ca_flush_io();
  if (status == ECA_NORMAL) {
    deliverNextValueAfterPut(trimmed);
  }
  return status == ECA_NORMAL;
}

bool SharedChannelManager::putCharArrayValue(const QString &pvName,
    const QByteArray &value)
{
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return false;
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return false;
  }

  chid putChannel = nullptr;
  for (auto *channel : channels_) {
    if (channel->key.pvName == trimmed && channel->connected) {
      putChannel = channel->channelId;
      break;
    }
  }

  const unsigned long count = static_cast<unsigned long>(value.size());
  if (count == 0) {
    return false;
  }

  if (!putChannel) {
    QByteArray pvBytes = trimmed.toLatin1();
    int status = ca_create_channel(
        pvBytes.constData(), nullptr, nullptr, CA_PRIORITY_DEFAULT, &putChannel);
    if (status != ECA_NORMAL) {
      return false;
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return false;
    }
    int putStatus = ca_array_put(DBR_CHAR, count, putChannel, value.constData());
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putStatus == ECA_NORMAL;
  }

  int status = ca_array_put(DBR_CHAR, count, putChannel, value.constData());
  ca_flush_io();
  return status == ECA_NORMAL;
}

bool SharedChannelManager::putArrayValue(const QString &pvName,
    const QVector<double> &values)
{
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return false;
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty() || values.isEmpty()) {
    return false;
  }

  chid putChannel = nullptr;
  for (auto *channel : channels_) {
    if (channel->key.pvName == trimmed && channel->connected) {
      putChannel = channel->channelId;
      break;
    }
  }

  if (!putChannel) {
    QByteArray pvBytes = trimmed.toLatin1();
    int status = ca_create_channel(
        pvBytes.constData(), nullptr, nullptr, CA_PRIORITY_DEFAULT, &putChannel);
    if (status != ECA_NORMAL) {
      return false;
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return false;
    }
    int putStatus = ca_array_put(DBR_DOUBLE, values.size(), putChannel,
        values.constData());
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putStatus == ECA_NORMAL;
  }

  int status = ca_array_put(DBR_DOUBLE, values.size(), putChannel,
      values.constData());
  ca_flush_io();
  return status == ECA_NORMAL;
}

int SharedChannelManager::uniqueChannelCount() const
{
  return channels_.size();
}

int SharedChannelManager::totalSubscriptionCount() const
{
  int total = 0;
  for (const auto *channel : channels_) {
    total += channel->subscribers.size();
  }
  return total;
}

int SharedChannelManager::connectedChannelCount() const
{
  return connectedChannelCount_;
}

QList<ChannelSummary> SharedChannelManager::channelSummaries() const
{
  QList<ChannelSummary> summaries;
  summaries.reserve(channels_.size());

  double elapsed = elapsedSecondsSinceReset();

  for (const auto *channel : channels_) {
    ChannelSummary summary;
    summary.pvName = channel->key.pvName;
    summary.connected = channel->connected;
    summary.writable = channel->canWrite;
    summary.subscriberCount = channel->subscribers.size();
    summary.updateCount = channel->updateCount;
    summary.updateRate = (elapsed > 0.0)
        ? (static_cast<double>(channel->updateCount) / elapsed)
        : 0.0;
    summary.severity = channel->cachedData.severity;
    summaries.append(summary);
  }

  /* Sort by PV name for consistent display */
  std::sort(summaries.begin(), summaries.end(),
      [](const ChannelSummary &a, const ChannelSummary &b) {
        return a.pvName.compare(b.pvName, Qt::CaseInsensitive) < 0;
      });

  return summaries;
}

void SharedChannelManager::resetUpdateCounters()
{
  for (auto *channel : channels_) {
    channel->updateCount = 0;
  }
  updateRateTimer_.start();
  updateRateTimerStarted_ = true;
}

double SharedChannelManager::elapsedSecondsSinceReset() const
{
  if (!updateRateTimerStarted_) {
    return 0.0;
  }
  return static_cast<double>(updateRateTimer_.elapsed()) / 1000.0;
}

void SharedChannelManager::scheduleConnectionCompletionReport()
{
  if (!StartupTiming::instance().isEnabled()) {
    return;
  }
  connectionCompletionTimer_.start(kConnectionCompletionIdleMs);
}

void SharedChannelManager::reportConnectionCompletion()
{
  if (!StartupTiming::instance().isEnabled()) {
    return;
  }
  int connectedCount = connectedChannelCount();
  int expectedCount = expectedChannelCount_ > 0
      ? expectedChannelCount_
      : channels_.size();
  if (connectedCount == lastConnectionCompletionCount_
      && expectedCount == lastConnectionCompletionTotal_) {
    return;
  }
  lastConnectionCompletionCount_ = connectedCount;
  lastConnectionCompletionTotal_ = expectedCount;
  QString detail = QStringLiteral("connected %1 of %2")
      .arg(connectedCount)
      .arg(expectedCount);
  QTEDM_TIMING_MARK_DETAIL("PV connections: all finished", detail);
}

void SharedChannelManager::scheduleDeferredFlush()
{
  if (shutdownComplete_ || flushScheduled_) {
    return;
  }

  ChannelAccessContext *context = ChannelAccessContext::instanceIfExists();
  if (!context || !context->isInitialized()) {
    return;
  }
  flushScheduled_ = true;
  /* Use a zero-timeout timer to defer the flush to the next event loop
   * iteration. This allows multiple CA operations to be batched together
   * before flushing, preventing event loop starvation during rapid
   * connection sequences. */
  QTimer::singleShot(0, this, &SharedChannelManager::performDeferredFlush);
}

void SharedChannelManager::performDeferredFlush()
{
  flushScheduled_ = false;
  if (shutdownComplete_) {
    return;
  }

  ChannelAccessContext *context = ChannelAccessContext::instanceIfExists();
  if (!context || !context->isInitialized()) {
    return;
  }

  if (StartupTiming::instance().isEnabled()) {
    qint64 before = StartupTiming::instance().elapsedMs();
    fprintf(stderr, "[TIMING] %8lld ms : performDeferredFlush starting\n", before);
    fflush(stderr);
    ca_flush_io();
    qint64 after = StartupTiming::instance().elapsedMs();
    fprintf(stderr, "[TIMING] %8lld ms : performDeferredFlush complete (took %lld ms)\n",
        after, after - before);
    fflush(stderr);
  } else {
    ca_flush_io();
  }
}

void SharedChannelManager::shutdown()
{
  if (shutdownComplete_) {
    return;
  }

  shutdownComplete_ = true;
  acceptingCallbacks_.store(false, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(callbackMutex_);
    callbackChannels_.clear();
    callbackEvents_.clear();
    queuedPayloadEvents_.clear();
    queuedLifecycleEvents_.clear();
    supersededPayloadEvents_ = 0;
    callbackBytes_ = 0;
  }
  connectionCompletionTimer_.stop();
  deferredDeliveryTimer_.stop();
  deferredDeliveries_.clear();
  deferredDeliveryDueMs_ = -1;
  flushScheduled_ = false;

  ChannelAccessContext *context = ChannelAccessContext::instanceIfExists();
  const bool canUseCa = context && context->isInitialized();
  for (auto *channel : channels_) {
    if (channel->subscriptionId) {
      if (canUseCa) {
        ca_clear_subscription(channel->subscriptionId);
      }
      channel->subscriptionId = nullptr;
    }
    if (channel->controlSubscriptionId) {
      if (canUseCa) {
        ca_clear_subscription(channel->controlSubscriptionId);
      }
      channel->controlSubscriptionId = nullptr;
    }
    if (channel->channelId) {
      if (canUseCa) {
        ca_replace_access_rights_event(channel->channelId, nullptr);
        ca_set_puser(channel->channelId, nullptr);
        ca_clear_channel(channel->channelId);
      }
      channel->channelId = nullptr;
    }
    delete channel;
  }
  channels_.clear();
  instanceIdToChannel_.clear();
  subscriptionToChannel_.clear();
  connectedChannelCount_ = 0;
  if (canUseCa) {
    ca_flush_io();
  }
}

/* Include moc-generated code */
#include "moc_shared_channel_manager.cpp"
