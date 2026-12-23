#pragma once

#include <atomic>
#include <mutex>
#include <list>
#include <map>
#include <vector>

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QSet>
#include <QVector>

#include "channel_subscription.h"

class SoftPvRegistry;

/* Singleton manager for shared EPICS Channel Access connections.
 *
 * Multiple widgets monitoring the same PV (with the same DBR type and
 * element count) share a single CA channel. Different DBR types or
 * element counts for the same PV name create separate channels.
 *
 * Usage:
 *   auto &mgr = SharedChannelManager::instance();
 *   auto handle = mgr.subscribe("PV:NAME", DBR_TIME_DOUBLE, 1,
 *       [this](const SharedChannelData &data) { handleValue(data); },
 *       [this](bool conn) { handleConnection(conn); });
 *   // ... later ...
 *   handle.reset();  // or let handle go out of scope
 */
class SharedChannelManager : public QObject, public SubscriptionOwner
{
  Q_OBJECT

public:
  static SharedChannelManager &instance();
  static SharedChannelManager *instanceIfExists();

  /* Subscribe to a channel.
   *
   * @param pvName        PV name to connect to
   * @param requestedType DBR type for subscription (e.g., DBR_TIME_DOUBLE)
   * @param elementCount  Number of array elements (0 = dynamic NORD count)
   * @param valueCallback Called when a new value arrives
   * @param connectionCallback Called when connection state changes (optional)
   * @param accessRightsCallback Called when access rights change (optional)
   * @return Handle to manage the subscription lifetime
   *
   * If another subscriber already has a channel with the same key
   * (pvName + requestedType + elementCount), they share the same
   * CA channel. If already connected, the callbacks fire immediately
   * with the cached data. */
  SubscriptionHandle subscribe(
      const QString &pvName,
      chtype requestedType,
      long elementCount,
      ChannelValueCallback valueCallback,
      ChannelConnectionCallback connectionCallback = nullptr,
      ChannelAccessRightsCallback accessRightsCallback = nullptr,
      ChannelDeliveryMode deliveryMode = ChannelDeliveryMode::kPassive);

  /* Perform a ca_put operation through a shared channel.
   * Creates a temporary channel if none exists. */
  bool putValue(const QString &pvName, double value);
  bool putValue(const QString &pvName, const QString &value);
  bool putValue(const QString &pvName, dbr_enum_t value);
  bool putCharArrayValue(const QString &pvName, const QByteArray &value);
  bool putArrayValue(const QString &pvName, const QVector<double> &values);
  /* Why the last put on this thread's manager returned false. */
  QString lastPutError() const;

  /* The Channel Access channel of a connected shared channel for pvName,
   * or nullptr. monitored is set when a shared channel exists for the
   * name, connected or not. The channel belongs to this manager: use it
   * at once, on the GUI thread, and do not keep it. */
  chid connectedChannelId(const QString &pvName,
      bool *monitored = nullptr) const;

  /* Starts a new search for every channel that is not connected, and
   * returns how many there were. Channel Access looks for a missing PV
   * less and less often, down to once in five minutes, so after an IOC
   * comes back a display can wait a long time to notice. Connected
   * channels, and everything the displays have drawn from them, are left
   * as they are. */
  int retryDisconnectedChannels();

  /* Get current statistics */
  int uniqueChannelCount() const;
  int totalSubscriptionCount() const;
  int connectedChannelCount() const;

  /* Get detailed channel information for statistics display.
   * Returns a list of ChannelSummary sorted by PV name. */
  QList<ChannelSummary> channelSummaries() const;

  /* Reset update counters for all channels (for rate calculation) */
  void resetUpdateCounters();

  /* Get elapsed time since last reset (for rate calculation) */
  double elapsedSecondsSinceReset() const;

private:
  friend class SubscriptionHandle;
  friend class TestMemoryGrowth;
  friend class TestPropertyMonitors;

  SharedChannelManager();
  ~SharedChannelManager() override;

  void unsubscribe(quint64 subscriptionId) override;

  /* Internal structures */
  struct Subscriber
  {
    quint64 id = 0;
    ChannelValueCallback valueCallback;
    ChannelConnectionCallback connectionCallback;
    ChannelAccessRightsCallback accessRightsCallback;
    ChannelDeliveryMode deliveryMode = ChannelDeliveryMode::kPassive;
  };

  struct DeliveryState
  {
    qint64 lastNotifyTimeMs = -1;
    bool notifyPending = false;
  };

  struct SharedChannel
  {
    SharedChannelKey key;
    quint64 instanceId = 0;
    chid channelId = nullptr;
    evid subscriptionId = nullptr;
    evid controlSubscriptionId = nullptr;
    /* Limits, precision, units and states were read once on this
     * connection, because the server refuses property monitors. */
    bool controlInfoRead = false;
    bool connected = false;
    bool subscribed = false;
    bool accessKnown = false;
    bool canRead = false;
    bool canWrite = false;
    SharedChannelData cachedData;
    QHash<quint64, Subscriber> subscribers;
    int updateCount = 0;  /* Updates since last reset for rate calc */
    DeliveryState passiveDelivery;
    DeliveryState realtimeDelivery;
    int dispatchDepth = 0;  /* Active callback dispatches using this channel */
    bool destroyPending = false;  /* Delay destruction until dispatch completes */
    /* Last notified values for change detection */
    double lastNotifiedValue = 0.0;
    short lastNotifiedSeverity = -1;  /* -1 = never notified */
    QString lastNotifiedString;
    dbr_enum_t lastNotifiedEnum = 0;
  };

  /* CA callbacks - static to match CA API */
  static void connectionCallback(struct connection_handler_args args);
  static void valueCallback(struct event_handler_args args);
  static void controlInfoCallback(struct event_handler_args args);
  static void controlInfoReadCallback(struct event_handler_args args);
  static void queueControlInfo(const event_handler_args &args,
      bool fromMonitor);
  static void accessRightsCallback(struct access_rights_handler_args args);
  static void writeRejectedCallback(chid channelId);
  static void monitorRefusedCallback(const QString &server);

  /* Internal handlers */
  void handleWriteRejected(quint64 channelInstanceId);
  void handleConnection(SharedChannel *channel, bool connected);
  void handleValue(SharedChannel *channel, const event_handler_args &args);
  void handleControlInfo(SharedChannel *channel, const event_handler_args &args);
  void handleAccessRights(SharedChannel *channel, bool canRead, bool canWrite);
  void scheduleInitialDelivery(quint64 subscriptionId);
  void deliverInitialState(quint64 subscriptionId);
  Subscriber *findSubscriber(SharedChannel *channel, quint64 subscriptionId);
  void dispatchConnectionCallbacks(SharedChannel *channel, bool connected);
  void dispatchValueCallbacks(SharedChannel *channel,
      ChannelDeliveryMode deliveryMode);
  void dispatchAccessRightsCallbacks(SharedChannel *channel,
      bool canRead, bool canWrite);

  /* Channel management */
  SharedChannel *findChannelByInstanceId(quint64 channelInstanceId) const;
  SharedChannel *findOrCreateChannel(const SharedChannelKey &key);
  void destroyChannelIfUnused(SharedChannel *channel);
  void deliverNextValueAfterPut(const QString &pvName);
  void subscribeToChannel(SharedChannel *channel);
  void requestControlInfo(SharedChannel *channel);
  void readControlInfo(SharedChannel *channel);
  void updateControlInfoRequests();
  void addServerWithoutPropertyMonitors(const QString &server);
  void addListedServers();
  static QVector<QPair<QString, QString>> parseServerList(
      const QString &list, int defaultPort, QStringList *invalid);
  void rememberServer(const QString &host, const QString &port, bool listed);
  bool refusesPropertyMonitors(const SharedChannel *channel) const;
  void shutdown();

  enum class CallbackKind { kConnection, kValue, kControlInfo, kAccessRights };
  struct CallbackEvent
  {
    quint64 sequence = 0;
    CallbackKind kind = CallbackKind::kValue;
    quint64 channelInstanceId = 0;
    QByteArray data;
    int status = ECA_NORMAL;
    long type = 0;
    long count = 0;
    bool firstFlag = false;
    bool secondFlag = false;
  };
  void queueCallbackEvent(CallbackEvent event, const void *data = nullptr,
      size_t dataBytes = 0);
  void removeCallbackChannel(quint64 channelInstanceId);
  void drainCallbackEvents();
  using CallbackKey = QPair<quint64, int>;
  using CallbackQueue = std::list<CallbackEvent>;
  using CallbackIterator = CallbackQueue::iterator;
  void appendCallbackEvent(CallbackEvent event);
  CallbackEvent takeOldestForKey(CallbackIterator it);
  CallbackIterator oldestSuperseded(const CallbackKey &incoming);

  /* Deferred flush mechanism - batches CA operations to avoid blocking */
  void scheduleDeferredFlush();
  void performDeferredFlush();
  void flushDeferredClearSubscriptions();
  void scheduleConnectionCompletionReport();
  void reportConnectionCompletion();

private:
  /* Process callbacks after the queued inbox drain reaches the main thread.
   * These helpers are called directly or by typed lambdas, so they do not
   * need Qt slot metadata. */
  void onConnectionChanged(quint64 channelInstanceId, bool connected,
                           short nativeType, long nativeCount);
  void onValueReceived(quint64 channelInstanceId, QByteArray eventData, int status,
                       long type, long count);
  void onDeferredValueNotify(quint64 channelInstanceId,
      ChannelDeliveryMode deliveryMode);
  bool hasValueSubscribers(const SharedChannel *channel,
      ChannelDeliveryMode deliveryMode) const;
  void queueDeferredDelivery(quint64 channelInstanceId,
      ChannelDeliveryMode deliveryMode, qint64 dueMs);
  void processDeferredDeliveries();
  void onControlInfoReceived(quint64 channelInstanceId, QByteArray eventData,
                             int status, long type, bool fromMonitor);
  void onAccessRightsChanged(quint64 channelInstanceId, bool canRead,
      bool canWrite);

private:
  /* Data */
  /* Only this inbox and its active-id set are shared with CA threads.
   * Channel objects remain confined to the Qt thread. */
  std::mutex callbackMutex_;
  QSet<quint64> callbackChannels_;
  /* Ordered bursts are fixed-capacity. Overload may also retain the newest
   * value, metadata, connection/access state and preceding disconnect per
   * active ID, bounding that storage by active channels without losing a
   * channel's latest state or epoch resets. */
  /* Stable positions let a CA producer unlink an old sample without
   * scanning or shifting the inbox while holding the GUI drain's lock.
   * Each per-key FIFO follows the same order as the shared FIFO. Only
   * payloads with a newer sample are indexed for eviction, in arrival order. */
  CallbackQueue callbackEvents_;
  QHash<CallbackKey, std::list<CallbackIterator>> queuedByKey_;
  std::map<quint64, CallbackIterator> supersededPayloads_;
  quint64 nextCallbackSequence_ = 0;
  size_t callbackBytes_ = 0;
  bool callbackDrainScheduled_ = false;
  /* Events lost without a newer state of the same channel and kind. */
  quint64 droppedCallbackEvents_ = 0;
  /* Older states replaced by a newer one of the same channel and kind. */
  quint64 coalescedCallbackEvents_ = 0;
  quint64 reportedDroppedCallbackEvents_ = 0;
  qint64 lastCallbackWarningMs_ = -5000;
  QHash<SharedChannelKey, SharedChannel *> channels_;
  /* Servers that refused a property monitor or are listed in
   * QTEDM_NO_PROPERTY_HOSTS, as "host:port", under each name and address
   * they are known by. */
  QSet<QString> serversWithoutPropertyMonitors_;
  /* Name lookups of listed servers that have not finished. */
  int listedServerLookups_ = 0;

  bool putSucceeded(int status);
  bool putFailed(const QString &reason);
  QString lastPutError_;
  QHash<quint64, SharedChannel *> instanceIdToChannel_;
  bool flushScheduled_ = false;
  QVector<evid> deferredClearSubscriptions_;
  QHash<quint64, SharedChannel *> subscriptionToChannel_;
  int connectedChannelCount_ = 0;
  quint64 nextChannelInstanceId_ = 1;
  quint64 nextSubscriptionId_ = 1;
  QElapsedTimer updateRateTimer_;
  bool updateRateTimerStarted_ = false;
  QElapsedTimer deliveryTimer_;
  /* Rate-limited deliveries share one timer instead of one timer per
   * channel: a busy display may defer thousands of channels at once. */
  struct DeferredDelivery
  {
    quint64 channelInstanceId = 0;
    ChannelDeliveryMode deliveryMode = ChannelDeliveryMode::kPassive;
    qint64 dueMs = 0;
  };
  std::vector<DeferredDelivery> deferredDeliveries_;
  QTimer deferredDeliveryTimer_;
  qint64 deferredDeliveryDueMs_ = -1;
  bool firstConnectionReported_ = false;
  bool firstValueReported_ = false;
  int totalConnectionsMade_ = 0;
  int totalValuesReceived_ = 0;
  QString lastConnectedPvName_;
  QString lastValuePvName_;
  bool lastConnectionReported_ = false;
  bool lastValueReported_ = false;
  /* Milestone tracking for timing diagnostics */
  int expectedChannelCount_ = 0;
  bool connection10Reported_ = false;
  bool connection25Reported_ = false;
  bool connection50Reported_ = false;
  bool connection75Reported_ = false;
  bool connection90Reported_ = false;
  bool value10Reported_ = false;
  bool value25Reported_ = false;
  bool value50Reported_ = false;
  bool value75Reported_ = false;
  bool value90Reported_ = false;
  QTimer connectionCompletionTimer_;
  int lastConnectionCompletionCount_ = -1;
  int lastConnectionCompletionTotal_ = -1;
  std::atomic<bool> acceptingCallbacks_{false};
  bool shutdownComplete_ = false;
};
