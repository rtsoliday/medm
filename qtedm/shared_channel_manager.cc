#include "shared_channel_manager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <QCoreApplication>
#include <QDebug>
#include <QHostAddress>
#include <QHostInfo>
#include <QRegularExpression>
#include <QTimer>

#include "ca_exception_handler.h"
#include "ca_field_utils.h"
#include "channel_access_context.h"
#include "message_log.h"
#include "qtedm_logging.h"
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
 * last denial and current access state. */
constexpr size_t kMaximumCallbackEvents = 4096;
constexpr size_t kCallbackDrainBatch = 64;
constexpr size_t kCallbackDrainMaximum = 4096;
/* A lost circuit can queue two lifecycle events per channel. Keep the
 * time budget but allow a dense display to invalidate its channels in
 * one turn, before Qt paints a partially disconnected screen. */
constexpr size_t kDisconnectDrainMaximum = 32768;
constexpr qint64 kCallbackDrainBudgetMs = 8;
constexpr qint64 kCallbackLifecycleDrainBudgetMs = 24;
constexpr char kNoPropertyHostsVariable[] = "QTEDM_NO_PROPERTY_HOSTS";
/* The port of a Channel Access server unless EPICS_CA_SERVER_PORT is set. */
constexpr int kDefaultCaServerPort = 5064;
std::atomic<SharedChannelManager *> gSharedChannelManager{nullptr};

size_t callbackPayloadSize(const event_handler_args &args)
{
  if (!args.dbr || args.status != ECA_NORMAL) {
    return 0;
  }
  if (INVALID_DB_REQ(args.type) || args.count < 0) {
    return kMaximumCallbackPayloadBytes + 1;
  }
  const size_t valueBytes = dbr_value_size[args.type];
  const size_t headerBytes = dbr_size[args.type] - valueBytes;
  if (args.count == 0) {
    return headerBytes;
  }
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

/* The DBR type that carries a native type's limits, precision, units and
 * states, or -1 for a type that has none. */
chtype controlInfoType(short nativeFieldType)
{
  switch (nativeFieldType) {
  case DBR_ENUM:
    return DBR_CTRL_ENUM;
  case DBR_CHAR:
  case DBR_SHORT:
  case DBR_LONG:
  case DBR_FLOAT:
  case DBR_DOUBLE:
    return DBR_CTRL_DOUBLE;
  default:
    return -1;
  }
}

/* The channel's server as the CA library names it, "host:port", or
 * "<disconnected>". */
QString serverName(chid channelId)
{
  char name[256] = "";
  ca_get_host_name(channelId, name, sizeof(name));
  return QString::fromLatin1(name);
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
  CaExceptionHandler::setWriteRejectedHook(
      &SharedChannelManager::writeRejectedCallback);
  CaExceptionHandler::setMonitorRefusedHook(
      &SharedChannelManager::monitorRefusedCallback);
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
  addListedServers();
}

SharedChannelManager::~SharedChannelManager()
{
  CaExceptionHandler::setWriteRejectedHook(nullptr);
  CaExceptionHandler::setMonitorRefusedHook(nullptr);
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
      if (channel->accessKnown && sub->accessRightsCallback) {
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

  const auto subscriberIds = channel->subscribers.keys();
  const SharedChannelData data = channel->cachedData;
  ++channel->dispatchDepth;
  for (quint64 subscriberId : subscriberIds) {
    Subscriber *sub = findSubscriber(channel, subscriberId);
    if (sub && sub->connectionCallback) {
      auto callback = sub->connectionCallback;
      callback(connected, data);
    }
    /* CA can report rights before connection. A connection callback can
     * replace its subscription when the native type becomes known. */
    if (connected && channel->accessKnown) {
      sub = findSubscriber(channel, subscriberId);
      if (sub && sub->accessRightsCallback) {
        auto callback = sub->accessRightsCallback;
        callback(data.canRead, data.canWrite);
      }
    }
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

  const auto subscriberIds = channel->subscribers.keys();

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

  const auto subscriberIds = channel->subscribers.keys();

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
    qCWarning(qtedmOperatorLog) << "SharedChannelManager: ca_create_channel failed for"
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
  flushDeferredClearSubscriptions();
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
  flushDeferredClearSubscriptions();

  /* Pass 0 directly to ca_create_subscription() so CA v4.13+ servers deliver
   * the current NORD element count rather than zero-padding to NELM (matching
   * MEDM's medmAllocateRecordDynamicArrays()). libca automatically falls back
   * to the native element count for older servers. */
  const long count = std::max<long>(channel->key.elementCount, 0);

  int status = ca_create_subscription(
      channel->key.requestedType,
      count,
      channel->channelId,
      DBE_VALUE | DBE_ALARM,
      &SharedChannelManager::valueCallback,
      callbackUserDataForInstanceId(channel->instanceId),
      &channel->subscriptionId);

  if (status != ECA_NORMAL) {
    qCWarning(qtedmOperatorLog) << "SharedChannelManager: ca_create_subscription failed for"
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
  const chtype controlType =
      controlInfoType(channel->cachedData.nativeFieldType);
  if (controlType < 0) {
    return;
  }

  if (refusesPropertyMonitors(channel)) {
    readControlInfo(channel);
    return;
  }
  if (listedServerLookups_ > 0) {
    /* This may be a listed server under a name not found yet, and asking it
     * could cost the circuit. updateControlInfoRequests() asks again as soon
     * as the names are known. */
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
    qCWarning(qtedmOperatorLog) << "SharedChannelManager: metadata subscription failed for"
               << channel->key.pvName << ":" << ca_message(status);
  }
}

/* Reads limits, precision, units and states once, as MEDM does when a
 * channel connects, for a server that refuses property monitors. Later
 * changes to them are not seen until the channel connects again. */
void SharedChannelManager::readControlInfo(SharedChannel *channel)
{
  if (!channel || !channel->channelId || channel->controlInfoRead) {
    return;
  }
  const chtype controlType =
      controlInfoType(channel->cachedData.nativeFieldType);
  if (controlType < 0) {
    return;
  }

  const int status = ca_array_get_callback(
      controlType,
      1,
      channel->channelId,
      &SharedChannelManager::controlInfoReadCallback,
      callbackUserDataForInstanceId(channel->instanceId));

  if (status == ECA_NORMAL) {
    channel->controlInfoRead = true;
    scheduleDeferredFlush();
  } else if (status != ECA_DISCONN && status != ECA_NORDACCESS) {
    /* The two left out are followed by a connection or an access rights
     * event, which asks again. */
    qCWarning(qtedmOperatorLog) << "SharedChannelManager: metadata read failed for"
               << channel->key.pvName << ":" << ca_message(status);
  }
}

/* Asks for what the connected channels still lack, after more has become
 * known about which servers refuse property monitors. */
void SharedChannelManager::updateControlInfoRequests()
{
  for (SharedChannel *channel : std::as_const(channels_)) {
    if (!channel || !channel->connected) {
      continue;
    }
    if (!channel->controlSubscriptionId) {
      requestControlInfo(channel);
    } else if (!channel->cachedData.hasControlInfo
        && refusesPropertyMonitors(channel)) {
      /* The server refused this monitor and kept the circuit. */
      readControlInfo(channel);
    }
  }
}

bool SharedChannelManager::refusesPropertyMonitors(
    const SharedChannel *channel) const
{
  return !serversWithoutPropertyMonitors_.isEmpty()
      && serversWithoutPropertyMonitors_.contains(
          serverName(channel->channelId));
}

/* Remembers, until QtEDM exits, a server that refused a property monitor.
 * Some servers also close the circuit when they refuse one. Asking again on
 * every reconnect would close it every time, and the displays would never
 * show a value. */
void SharedChannelManager::addServerWithoutPropertyMonitors(
    const QString &server)
{
  /* A channel that has just disconnected gives "<disconnected>". */
  const int colon = server.lastIndexOf(QLatin1Char(':'));
  if (colon <= 0 || serversWithoutPropertyMonitors_.contains(server)) {
    return;
  }
  MessageLog::post(MessageLog::Priority::kNormal, QStringLiteral(
      "QtEDM: %1 does not support property monitors. The limits, precision, "
      "units and states of its channels are read once, when a channel "
      "connects. If it is listed in %2, QtEDM does not ask it.")
      .arg(server, QLatin1String(kNoPropertyHostsVariable)));
  rememberServer(server.left(colon), server.mid(colon), false);
  updateControlInfoRequests();
}

/* Takes the servers that the user says do not support property monitors, so
 * that they are never asked and never close a circuit over it. */
void SharedChannelManager::addListedServers()
{
  const QString list = qEnvironmentVariable(kNoPropertyHostsVariable);
  if (list.trimmed().isEmpty()) {
    return;
  }
  bool ok = false;
  const int port = qEnvironmentVariableIntValue("EPICS_CA_SERVER_PORT", &ok);
  QStringList invalid;
  const auto servers = parseServerList(list,
      ok && port > 0 && port <= 65535 ? port : kDefaultCaServerPort,
      &invalid);
  for (const QString &entry : std::as_const(invalid)) {
    MessageLog::post(MessageLog::Priority::kNormal, QStringLiteral(
        "QtEDM: \"%1\" in %2 is not a host name or address with an optional "
        "port, and is ignored.")
        .arg(entry, QLatin1String(kNoPropertyHostsVariable)));
  }
  for (const auto &server : servers) {
    rememberServer(server.first, server.second, true);
  }
}

/* Splits a list of "host" and "host:port", separated by commas or spaces,
 * into hosts and ":port". */
QVector<QPair<QString, QString>> SharedChannelManager::parseServerList(
    const QString &list, int defaultPort, QStringList *invalid)
{
  static const QRegularExpression separators(QStringLiteral("[,\\s]+"));
  QVector<QPair<QString, QString>> servers;
  const QStringList entries = list.split(separators, Qt::SkipEmptyParts);
  for (const QString &entry : entries) {
    const int colon = entry.indexOf(QLatin1Char(':'));
    bool ok = true;
    const int port = colon < 0
        ? defaultPort : entry.mid(colon + 1).toUShort(&ok);
    if (!ok || port == 0 || colon == 0) {
      invalid->append(entry);
      continue;
    }
    servers.append({entry.left(colon),
        QStringLiteral(":%1").arg(port)});
  }
  return servers;
}

/* Remembers a server under this name or address and all its others.
 *
 * The CA library calls a server by its address until it has looked up the
 * name, and by its name from then on, and starts again with the address on
 * the next circuit. The name it finds may also be longer than the one the
 * user listed. So each new name or address is looked up in turn, in the
 * background, until there are no more. */
void SharedChannelManager::rememberServer(const QString &host,
    const QString &port, bool listed)
{
  const QString server = host + port;
  if (host.isEmpty() || serversWithoutPropertyMonitors_.contains(server)) {
    return;
  }
  serversWithoutPropertyMonitors_.insert(server);
  if (listed) {
    ++listedServerLookups_;
  }
  QHostInfo::lookupHost(host, this,
      [this, host, port, listed](const QHostInfo &info) {
        if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
          return;
        }
        if (info.error() == QHostInfo::NoError) {
          rememberServer(info.hostName(), port, listed);
          for (const QHostAddress &address : info.addresses()) {
            /* Channel Access uses IPv4 only. */
            if (address.protocol() == QAbstractSocket::IPv4Protocol) {
              rememberServer(address.toString(), port, listed);
            }
          }
        } else if (listed) {
          MessageLog::post(MessageLog::Priority::kNormal, QStringLiteral(
              "QtEDM: cannot find the host %1 in %2: %3")
              .arg(host, QLatin1String(kNoPropertyHostsVariable),
                  info.errorString()));
        }
        if (listed) {
          --listedServerLookups_;
        }
        updateControlInfoRequests();
      });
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
  queueControlInfo(args, true);
}

void SharedChannelManager::controlInfoReadCallback(event_handler_args args)
{
  queueControlInfo(args, false);
}

void SharedChannelManager::queueControlInfo(const event_handler_args &args,
    bool fromMonitor)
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
  event.firstFlag = fromMonitor;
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
  /* Use the event's own rights. Querying libca again can observe a later
   * grant and takes two extra locks per channel during an outage. */
  CallbackEvent event;
  event.kind = CallbackKind::kAccessRights;
  event.channelInstanceId = channelInstanceId;
  event.firstFlag = args.ar.read_access;
  event.secondFlag = args.ar.write_access;
  manager->queueCallbackEvent(std::move(event));
}

/* The server refused a write this client made without a completion
 * callback. It tells the client through an exception, on CA's thread, and
 * posts no monitor, because the value did not change. */
void SharedChannelManager::writeRejectedCallback(chid channelId)
{
  SharedChannelManager *manager = SharedChannelManager::instanceIfExists();
  if (!channelId || !manager
      || !manager->acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  /* A channel made only for one write has no user data and no
   * subscribers. */
  const quint64 channelInstanceId =
      channelInstanceIdFromUserData(ca_puser(channelId));
  if (channelInstanceId == 0) {
    return;
  }
  QMetaObject::invokeMethod(manager, [manager, channelInstanceId]() {
        manager->handleWriteRejected(channelInstanceId);
      }, Qt::QueuedConnection);
}

/* A server refused a monitor with an error the CA library could not match
 * to the subscription, so all that is known is the server. */
void SharedChannelManager::monitorRefusedCallback(const QString &server)
{
  SharedChannelManager *manager = SharedChannelManager::instanceIfExists();
  if (!manager
      || !manager->acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  QMetaObject::invokeMethod(manager, [manager, server]() {
        if (manager->acceptingCallbacks_.load(std::memory_order_acquire)) {
          manager->addServerWithoutPropertyMonitors(server);
        }
      }, Qt::QueuedConnection);
}

/* The control that made the write shows the value it asked for until the
 * server reports one, and after a refusal the server reports nothing. The
 * value the PV still holds is delivered again to every subscriber of the
 * PV, so that control, and any other, shows it. */
void SharedChannelManager::handleWriteRejected(quint64 channelInstanceId)
{
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  const SharedChannel *rejected = findChannelByInstanceId(channelInstanceId);
  if (!rejected) {
    return;
  }
  const QString pvName = rejected->key.pvName;
  /* A callback may subscribe or unsubscribe, which changes channels_. */
  QList<quint64> instanceIds;
  for (const SharedChannel *channel : std::as_const(channels_)) {
    if (channel && channel->connected && channel->key.pvName == pvName
        && channel->cachedData.hasValue) {
      instanceIds.append(channel->instanceId);
    }
  }
  for (const quint64 instanceId : std::as_const(instanceIds)) {
    if (SharedChannel *channel = findChannelByInstanceId(instanceId)) {
      dispatchValueCallbacks(channel, ChannelDeliveryMode::kRealtime);
    }
    if (SharedChannel *channel = findChannelByInstanceId(instanceId)) {
      dispatchValueCallbacks(channel, ChannelDeliveryMode::kPassive);
    }
  }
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
      const CallbackKey incomingKey(event.channelInstanceId,
          static_cast<int>(event.kind));
      if (lifecycle && (countOverloaded() || bytesOverloaded())) {
        /* A reconnect or grant must still observe the most recent
         * disconnect or denial at its original position.
         * Only inspect this channel's lifecycle events. */
        auto queued = queuedByKey_.find(incomingKey);
        if (queued != queuedByKey_.end()) {
          auto &positions = queued.value();
          auto keep = callbackEvents_.end();
          if (event.firstFlag) {
            for (auto it = positions.rbegin(); it != positions.rend(); ++it) {
              if (!(*it)->firstFlag) {
                keep = *it;
                break;
              }
            }
          }
          for (auto it = positions.begin(); it != positions.end();) {
            if (*it == keep) {
              ++it;
            } else {
              callbackBytes_ -= (*it)->data.size();
              callbackEvents_.erase(*it);
              it = positions.erase(it);
              ++coalescedCallbackEvents_;
            }
          }
          if (positions.empty()) {
            queuedByKey_.erase(queued);
          }
        }
      }
      /* At capacity a superseded state makes room, so a single channel's
       * burst keeps its newest events. Without one the event is kept beyond
       * the capacity: lifecycle events carry no payload, and each active ID
       * retains at most its newest value and metadata in addition to the
       * fixed capacity. */
      if (countOverloaded()) {
        auto victim = oldestSuperseded(incomingKey);
        if (victim != callbackEvents_.end()) {
          takeOldestForKey(victim);
          ++coalescedCallbackEvents_;
        }
      }
      /* The byte bound holds: superseded states go first, then, only as a
       * last resort, the oldest values. */
      while (bytesOverloaded()) {
        auto victim = oldestSuperseded(incomingKey);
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
        takeOldestForKey(victim);
        if (superseded) {
          ++coalescedCallbackEvents_;
        } else {
          ++droppedCallbackEvents_;
        }
      }
      if (bytesOverloaded()) {
        ++droppedCallbackEvents_;
      } else {
        if (data && dataBytes > 0) {
          event.data = QByteArray(static_cast<const char *>(data),
              static_cast<int>(dataBytes));
        }
        appendCallbackEvent(std::move(event));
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

/* All inbox helpers run with callbackMutex_ held. */
void SharedChannelManager::appendCallbackEvent(CallbackEvent event)
{
  const CallbackKey key(event.channelInstanceId, static_cast<int>(event.kind));
  auto &positions = queuedByKey_[key];
  if (!positions.empty() && (event.kind == CallbackKind::kValue
      || event.kind == CallbackKind::kControlInfo)) {
    const auto previous = positions.back();
    supersededPayloads_.emplace(previous->sequence, previous);
  }
  event.sequence = nextCallbackSequence_++;
  callbackBytes_ += event.data.size();
  positions.push_back(callbackEvents_.insert(callbackEvents_.end(),
      std::move(event)));
}

/* Include the replacement about to be queued. Even if there are no
 * duplicates yet, its previous sample is now eligible for coalescing.
 * Do not evict another channel's sole value to meet the event limit. */
SharedChannelManager::CallbackIterator SharedChannelManager::oldestSuperseded(
    const CallbackKey &incoming)
{
  auto oldest = supersededPayloads_.empty()
      ? callbackEvents_.end() : supersededPayloads_.begin()->second;
  const auto kind = static_cast<CallbackKind>(incoming.second);
  if (kind == CallbackKind::kValue || kind == CallbackKind::kControlInfo) {
    const auto queued = queuedByKey_.constFind(incoming);
    if (queued != queuedByKey_.cend()) {
      const auto previous = queued.value().front();
      if (oldest == callbackEvents_.end() || previous->sequence < oldest->sequence) {
        oldest = previous;
      }
    }
  }
  return oldest;
}

/* The global head, the oldest superseded payload and the oldest value
 * are each the first event of their own (channel, kind) FIFO. */
SharedChannelManager::CallbackEvent SharedChannelManager::takeOldestForKey(
    CallbackIterator it)
{
  const CallbackKey key(it->channelInstanceId, static_cast<int>(it->kind));
  auto queued = queuedByKey_.find(key);
  Q_ASSERT(queued != queuedByKey_.end() && queued.value().front() == it);
  queued.value().pop_front();
  if (queued.value().empty()) {
    queuedByKey_.erase(queued);
  } else {
    supersededPayloads_.erase(it->sequence);
  }
  callbackBytes_ -= it->data.size();
  CallbackEvent event = std::move(*it);
  callbackEvents_.erase(it);
  return event;
}

void SharedChannelManager::removeCallbackChannel(quint64 channelInstanceId)
{
  std::lock_guard<std::mutex> lock(callbackMutex_);
  callbackChannels_.remove(channelInstanceId);
  for (CallbackKind kind : {CallbackKind::kConnection, CallbackKind::kValue,
       CallbackKind::kControlInfo, CallbackKind::kAccessRights}) {
    const CallbackKey key(channelInstanceId, static_cast<int>(kind));
    auto queued = queuedByKey_.find(key);
    if (queued == queuedByKey_.end()) {
      continue;
    }
    for (auto it : queued.value()) {
      supersededPayloads_.erase(it->sequence);
      callbackBytes_ -= it->data.size();
      callbackEvents_.erase(it);
    }
    queuedByKey_.erase(queued);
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
  bool drainingLifecycle = false;
  bool disconnecting = false;
  for (size_t index = 0; index < kDisconnectDrainMaximum; ++index) {
    if (index >= kCallbackDrainMaximum && !disconnecting) {
      break;
    }
    const qint64 budgetLimitMs = drainingLifecycle
        ? kCallbackLifecycleDrainBudgetMs : kCallbackDrainBudgetMs;
    if (index >= kCallbackDrainBatch && budget.elapsed() >= budgetLimitMs) {
      break;
    }
    CallbackEvent event;
    {
      std::lock_guard<std::mutex> lock(callbackMutex_);
      if (callbackEvents_.empty()) {
        break;
      }
      event = takeOldestForKey(callbackEvents_.begin());
    }
    drainingLifecycle = (event.kind == CallbackKind::kConnection
        || event.kind == CallbackKind::kAccessRights);
    disconnecting = drainingLifecycle && !event.firstFlag
        && (event.kind == CallbackKind::kConnection || disconnecting);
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
          event.status, event.type, event.firstFlag);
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
  } else {
    flushDeferredClearSubscriptions();
  }
}

void SharedChannelManager::flushDeferredClearSubscriptions()
{
  if (deferredClearSubscriptions_.isEmpty()) {
    return;
  }
  QVector<evid> pending;
  pending.swap(deferredClearSubscriptions_);
  ChannelAccessContext *context = ChannelAccessContext::instanceIfExists();
  if (!context || !context->isInitialized()) {
    return;
  }
  for (evid id : std::as_const(pending)) {
    if (id) {
      ca_clear_subscription(id);
    }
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
    QByteArray eventData, int status, long type, bool fromMonitor)
{
  if (!acceptingCallbacks_.load(std::memory_order_acquire)) {
    return;
  }
  SharedChannel *channel = findChannelByInstanceId(channelInstanceId);
  if (!channel) {
    return;
  }

  if (fromMonitor && CaExceptionHandler::isMonitorRefusal(status)) {
    if (channel->connected) {
      readControlInfo(channel);
      addServerWithoutPropertyMonitors(serverName(channel->channelId));
    }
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
    channel->accessKnown = false;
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
    /* Defer ca_clear_subscription() until the disconnect storm drains so
     * thousands of simultaneous disconnects do not contend on libca's lock
     * while the CA thread is still queueing disconnect callbacks. */
    if (channel->subscriptionId) {
      deferredClearSubscriptions_.append(channel->subscriptionId);
      channel->subscriptionId = nullptr;
    }
    if (channel->controlSubscriptionId) {
      deferredClearSubscriptions_.append(channel->controlSubscriptionId);
      channel->controlSubscriptionId = nullptr;
    }
    channel->controlInfoRead = false;
  }

  scheduleConnectionCompletionReport();

  /* Notify all subscribers of connection state change */
  dispatchConnectionCallbacks(channel, connected);
}

void SharedChannelManager::handleValue(SharedChannel *channel,
    const event_handler_args &args)
{
  if (!channel || !args.dbr || args.status != ECA_NORMAL
      || (channel->accessKnown && !channel->canRead)) {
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

  const bool treatAsArray = args.count > 1
      || (args.count == 1 && data.nativeElementCount > 1);

  switch (args.type) {
  case DBR_TIME_DOUBLE: {
    const auto *val = static_cast<const dbr_time_double *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count == 0) {
      data.isArray = true;
      data.numericValue = 0.0;
    } else if (treatAsArray) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const double *src = &val->value;
      std::memcpy(data.arrayValues.data(), src, args.count * sizeof(double));
      data.numericValue = val->value;
      data.isNumeric = true;
    } else {
      data.numericValue = val->value;
      data.isNumeric = true;
    }
    break;
  }
  case DBR_TIME_FLOAT: {
    const auto *val = static_cast<const dbr_time_float *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count == 0) {
      data.isArray = true;
      data.numericValue = 0.0;
    } else if (treatAsArray) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const float *src = &val->value;
      double *dst = data.arrayValues.data();
      for (long i = 0; i < args.count; ++i) {
        dst[i] = static_cast<double>(src[i]);
      }
      data.numericValue = static_cast<double>(val->value);
      data.isNumeric = true;
    } else {
      data.numericValue = static_cast<double>(val->value);
      data.isNumeric = true;
    }
    break;
  }
  case DBR_TIME_LONG: {
    const auto *val = static_cast<const dbr_time_long *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count == 0) {
      data.isArray = true;
      data.numericValue = 0.0;
    } else if (treatAsArray) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const dbr_long_t *src = &val->value;
      double *dst = data.arrayValues.data();
      for (long i = 0; i < args.count; ++i) {
        dst[i] = static_cast<double>(src[i]);
      }
      data.numericValue = static_cast<double>(val->value);
      data.isNumeric = true;
    } else {
      data.numericValue = static_cast<double>(val->value);
      data.isNumeric = true;
    }
    break;
  }
  case DBR_TIME_SHORT: {
    const auto *val = static_cast<const dbr_time_short *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count == 0) {
      data.isArray = true;
      data.numericValue = 0.0;
    } else if (treatAsArray) {
      data.isArray = true;
      data.arrayValues.resize(args.count);
      const dbr_short_t *src = &val->value;
      double *dst = data.arrayValues.data();
      for (long i = 0; i < args.count; ++i) {
        dst[i] = static_cast<double>(src[i]);
      }
      data.numericValue = static_cast<double>(val->value);
      data.isNumeric = true;
    } else {
      data.numericValue = static_cast<double>(val->value);
      data.isNumeric = true;
    }
    break;
  }
  case DBR_TIME_CHAR: {
    const auto *val = static_cast<const dbr_time_char *>(args.dbr);
    data.severity = val->severity;
    data.status = val->status;
    data.timestamp = val->stamp;
    data.hasTimestamp = true;
    if (args.count == 0) {
      data.isCharArray = true;
      data.isString = true;
      data.numericValue = 0.0;
    } else if (treatAsArray) {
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
    if (args.count == 0) {
      data.isArray = true;
      data.numericValue = 0.0;
      break;
    }
    data.enumValue = val->value;
    data.numericValue = static_cast<double>(val->value);
    data.isEnum = true;
    data.isNumeric = true;
    if (treatAsArray) {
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
    if (args.count == 0) {
      data.isArray = true;
      break;
    }
    data.stringValue = CaFieldUtils::text(val->value);
    data.isString = true;
    if (treatAsArray) {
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
  if (!channel || !args.dbr || args.status != ECA_NORMAL
      || (channel->accessKnown && !channel->canRead)) {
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

  const bool changed = !channel->accessKnown || channel->canRead != canRead
      || channel->canWrite != canWrite;
  if (!changed) {
    return;
  }
  if (channel->connected && channel->accessKnown && !channel->canRead
      && canRead && channel->channelId) {
    /* A monitor can post its current value before the access grant
     * reaches us. We must discard that value while denied, and a static
     * record may never post again. Renew both subscriptions to obtain
     * the current value and properties after the grant. */
    if (channel->subscriptionId) {
      ca_clear_subscription(channel->subscriptionId);
      channel->subscriptionId = nullptr;
    }
    if (channel->controlSubscriptionId) {
      ca_clear_subscription(channel->controlSubscriptionId);
      channel->controlSubscriptionId = nullptr;
    }
    channel->controlInfoRead = false;
    channel->subscribed = false;
    subscribeToChannel(channel);
    requestControlInfo(channel);
  }
  if (!canRead && channel->connected) {
    /* A late subscriber, a metadata update or a deferred delivery must
     * never replay the old value. Keep the native type for subscribers
     * that need to select a different DBR type. */
    auto &data = channel->cachedData;
    SharedChannelData empty;
    empty.connected = true;
    empty.nativeFieldType = data.nativeFieldType;
    empty.nativeElementCount = data.nativeElementCount;
    data = std::move(empty);
    channel->realtimeDelivery = DeliveryState{};
    channel->passiveDelivery = DeliveryState{};
    channel->lastNotifiedSeverity = -1;
    channel->lastNotifiedString.clear();
  }
  channel->accessKnown = true;
  channel->canRead = canRead;
  channel->canWrite = canWrite;
  channel->cachedData.canRead = canRead;
  channel->cachedData.canWrite = canWrite;

  if (channel->connected) {
    /* Notify all subscribers of access rights change */
    dispatchAccessRightsCallbacks(channel, canRead, canWrite);
  }
}

bool SharedChannelManager::putValue(const QString &pvName, double value)
{
  lastPutError_.clear();
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return putFailed(QStringLiteral("Channel Access is not available"));
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return putFailed(QStringLiteral("the PV name is empty"));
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
      return putSucceeded(status);
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return putFailed(QStringLiteral("the channel is not connected"));
    }
    int putStatus = ca_put(DBR_DOUBLE, putChannel, &value);
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putSucceeded(putStatus);
  }

  /* Monitors show the value only when the IOC reports it. The IOC can
   * clamp, reject or override a write without posting a monitor, so the
   * requested value is never shown as the PV's current value. */
  int status = ca_put(DBR_DOUBLE, putChannel, &value);
  ca_flush_io();
  if (status == ECA_NORMAL) {
    deliverNextValueAfterPut(trimmed);
  }
  return putSucceeded(status);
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
  lastPutError_.clear();
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return putFailed(QStringLiteral("Channel Access is not available"));
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return putFailed(QStringLiteral("the PV name is empty"));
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
      return putSucceeded(status);
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return putFailed(QStringLiteral("the channel is not connected"));
    }
    int putStatus = ca_put(DBR_STRING, putChannel, strValue);
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putSucceeded(putStatus);
  }

  int status = ca_put(DBR_STRING, putChannel, strValue);
  ca_flush_io();
  if (status == ECA_NORMAL) {
    deliverNextValueAfterPut(trimmed);
  }
  return putSucceeded(status);
}

bool SharedChannelManager::putValue(const QString &pvName, dbr_enum_t value)
{
  lastPutError_.clear();
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return putFailed(QStringLiteral("Channel Access is not available"));
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return putFailed(QStringLiteral("the PV name is empty"));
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
      return putSucceeded(status);
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return putFailed(QStringLiteral("the channel is not connected"));
    }
    int putStatus = ca_put(DBR_ENUM, putChannel, &value);
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putSucceeded(putStatus);
  }

  int status = ca_put(DBR_ENUM, putChannel, &value);
  ca_flush_io();
  if (status == ECA_NORMAL) {
    deliverNextValueAfterPut(trimmed);
  }
  return putSucceeded(status);
}

bool SharedChannelManager::putCharArrayValue(const QString &pvName,
    const QByteArray &value)
{
  lastPutError_.clear();
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return putFailed(QStringLiteral("Channel Access is not available"));
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return putFailed(QStringLiteral("the PV name is empty"));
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
    return putFailed(QStringLiteral("there is nothing to write"));
  }

  if (!putChannel) {
    QByteArray pvBytes = trimmed.toLatin1();
    int status = ca_create_channel(
        pvBytes.constData(), nullptr, nullptr, CA_PRIORITY_DEFAULT, &putChannel);
    if (status != ECA_NORMAL) {
      return putSucceeded(status);
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return putFailed(QStringLiteral("the channel is not connected"));
    }
    int putStatus = ca_array_put(DBR_CHAR, count, putChannel, value.constData());
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putSucceeded(putStatus);
  }

  int status = ca_array_put(DBR_CHAR, count, putChannel, value.constData());
  ca_flush_io();
  return putSucceeded(status);
}

bool SharedChannelManager::putArrayValue(const QString &pvName,
    const QVector<double> &values)
{
  lastPutError_.clear();
  ChannelAccessContext::instance().ensureInitialized();
  if (!ChannelAccessContext::instance().isInitialized()) {
    return putFailed(QStringLiteral("Channel Access is not available"));
  }

  QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty() || values.isEmpty()) {
    return putFailed(QStringLiteral("there is nothing to write"));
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
      return putSucceeded(status);
    }
    ca_pend_io(1.0);
    if (ca_state(putChannel) != cs_conn) {
      ca_clear_channel(putChannel);
      return putFailed(QStringLiteral("the channel is not connected"));
    }
    int putStatus = ca_array_put(DBR_DOUBLE, values.size(), putChannel,
        values.constData());
    ca_flush_io();
    ca_clear_channel(putChannel);
    return putSucceeded(putStatus);
  }

  int status = ca_array_put(DBR_DOUBLE, values.size(), putChannel,
      values.constData());
  ca_flush_io();
  return putSucceeded(status);
}

bool SharedChannelManager::putSucceeded(int status)
{
  if (status == ECA_NORMAL) {
    return true;
  }
  const char *message = ca_message(status);
  lastPutError_ = QString::fromLatin1(message ? message : "unknown error");
  return false;
}

bool SharedChannelManager::putFailed(const QString &reason)
{
  lastPutError_ = reason;
  return false;
}

QString SharedChannelManager::lastPutError() const
{
  return lastPutError_;
}

int SharedChannelManager::retryDisconnectedChannels()
{
  ChannelAccessContext *context = ChannelAccessContext::instanceIfExists();
  if (!context || !context->isInitialized()) {
    return 0;
  }
  /* Subscriptions waiting to be cleared belong to the channels replaced
   * below, and must go before their channels do. */
  flushDeferredClearSubscriptions();

  int retried = 0;
  for (SharedChannel *channel : std::as_const(channels_)) {
    if (!channel || channel->connected) {
      continue;
    }
    if (channel->channelId && ca_state(channel->channelId) == cs_conn) {
      /* It connected a moment ago and the news is on its way here. */
      continue;
    }

    /* A new channel is searched for at once and at the fastest rate; the
     * old one stays wherever the search had slowed to. The replacement
     * gets a new instance id, so that anything still queued for the old
     * channel is ignored. */
    removeCallbackChannel(channel->instanceId);
    instanceIdToChannel_.remove(channel->instanceId);
    if (channel->subscriptionId) {
      ca_clear_subscription(channel->subscriptionId);
      channel->subscriptionId = nullptr;
    }
    if (channel->controlSubscriptionId) {
      ca_clear_subscription(channel->controlSubscriptionId);
      channel->controlSubscriptionId = nullptr;
    }
    if (channel->channelId) {
      ca_replace_access_rights_event(channel->channelId, nullptr);
      ca_set_puser(channel->channelId, nullptr);
      ca_clear_channel(channel->channelId);
      channel->channelId = nullptr;
    }
    channel->subscribed = false;
    channel->accessKnown = false;
    channel->canRead = false;
    channel->canWrite = false;

    channel->instanceId = nextChannelInstanceId_++;
    {
      std::lock_guard<std::mutex> lock(callbackMutex_);
      callbackChannels_.insert(channel->instanceId);
    }
    instanceIdToChannel_.insert(channel->instanceId, channel);
    const QByteArray pvBytes = channel->key.pvName.toLatin1();
    const int status = ca_create_channel(pvBytes.constData(),
        &SharedChannelManager::connectionCallback,
        callbackUserDataForInstanceId(channel->instanceId),
        CA_PRIORITY_DEFAULT, &channel->channelId);
    if (status != ECA_NORMAL) {
      qCWarning(qtedmOperatorLog)
          << "SharedChannelManager: ca_create_channel failed for"
          << channel->key.pvName << ":" << ca_message(status);
      channel->channelId = nullptr;
      continue;
    }
    ca_set_puser(channel->channelId,
        callbackUserDataForInstanceId(channel->instanceId));
    ca_replace_access_rights_event(channel->channelId,
        &SharedChannelManager::accessRightsCallback);
    ++retried;
  }
  if (retried > 0) {
    ca_flush_io();
  }
  return retried;
}

chid SharedChannelManager::connectedChannelId(const QString &pvName,
    bool *monitored) const
{
  if (monitored) {
    *monitored = false;
  }
  const QString trimmed = pvName.trimmed();
  if (trimmed.isEmpty()) {
    return nullptr;
  }
  for (const auto *channel : channels_) {
    if (!channel || channel->key.pvName != trimmed) {
      continue;
    }
    if (monitored) {
      *monitored = true;
    }
    if (channel->connected && channel->channelId) {
      return channel->channelId;
    }
  }
  return nullptr;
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
    supersededPayloads_.clear();
    queuedByKey_.clear();
    callbackEvents_.clear();
    callbackBytes_ = 0;
  }
  connectionCompletionTimer_.stop();
  deferredDeliveryTimer_.stop();
  deferredDeliveries_.clear();
  deferredDeliveryDueMs_ = -1;
  flushScheduled_ = false;

  flushDeferredClearSubscriptions();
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
