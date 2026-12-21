#include <QtTest/QtTest>

#include <QComboBox>
#include <QDateTimeEdit>
#include <QFile>
#include <QLineEdit>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTextEdit>

#include <thread>
#include <algorithm>
#include <memory>
#include <vector>

#include "audit_log_viewer_dialog.h"
#include "image_memory_budget.h"
#include "ntndarray_image_decoder.h"
#include "plugin_manager.h"
#include "pvaSDDS.h"
#include "shared_channel_manager.h"

class TestMemoryGrowth : public QObject
{
  Q_OBJECT

private slots:
  void pvaLatestGetReusesArrayStorage();
  void caInboxPreservesBurstsAndBoundsOverflow();
  void caInboxDeliversAlarmDuringLargeDisplayBurst();
  void caInboxKeepsGlobalOrderWhenCoalescing();
  void caInboxBoundsBytesAndDropsClosedChannels();
  void caInboxPreservesDisconnectAcrossLifecycleOverflow();
  void caInboxRetainsLifecycleForEveryActiveChannel();
  void caInboxAppliesNewestLifecycleStateAfterOverflow();
  void caInboxReconnectClearsPreviousEpochAfterOverflow();
  void caInboxReconnectDeliversUnchangedFirstValue();
  void caDeliversAlarmStatusChanges();
  void caClearsObsoleteEnumLabels();
  void caBoundsFixedWidthText();
  void caDeliversShortenedWaveformsOnce();
  void caAcceptsDynamicEmptyAndShortWaveforms();
  void caPutDeliversUnchangedNextValue();
  void caSamplesRetainAccessAndClearItOnDisconnect();
  void caDenialInvalidatesSamplesUntilFreshValue();
  void caInitialDenialPrecedesFirstValue();
  void caInboxRetainsReadLossAcrossGrantAtCapacity();
  void pluginDiagnosticsAreBoundedAndDeduplicated();
  void auditViewsAreBoundedAndReleaseOnHide();
  void imageReservationsFollowSharedFrameOwnership();
};

void TestMemoryGrowth::pvaLatestGetReusesArrayStorage()
{
  using namespace epics::pvData;
  PVA_OVERALL storage;
  allocPVA(&storage, 1);
  /* This is the policy selected by pvaBridgeCreateChannel. Exercise the
   * reconnect get/extraction path without an IOC or any network access. */
  storage.limitGetReadings = true;
  const auto array = std::tr1::static_pointer_cast<PVDoubleArray>(
      getPVDataCreate()->createPVScalarArray(pvDouble));
  for (int iteration = 0; iteration < 500; ++iteration) {
    shared_vector<double> values(iteration % 7);
    std::fill(values.begin(), values.end(), iteration);
    array->replace(freeze(values));
    QCOMPARE(ExtractScalarArrayValue(&storage, 0, array, false), 0L);
    QCOMPARE(storage.pvaData[0].numGetReadings, 1L);
    QCOMPARE(storage.pvaData[0].numGetReadingsAllocated, 1L);
    QCOMPARE(storage.pvaData[0].numGetElements, long(iteration % 7));
    if (iteration % 7) {
      QCOMPARE(storage.pvaData[0].getData[0].values[0], double(iteration));
    }
  }
  freePVA(&storage);
}

void TestMemoryGrowth::caInboxPreservesBurstsAndBoundsOverflow()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.instanceId = 1;
  channel.cachedData.nativeElementCount = 1;
  channel.cachedData.nativeFieldType = DBF_DOUBLE;
  channel.key.requestedType = DBR_TIME_DOUBLE;
  manager.instanceIdToChannel_.insert(1, &channel);
  manager.callbackChannels_.insert(1);
  QVector<double> observed;
  SharedChannelManager::Subscriber subscriber;
  subscriber.deliveryMode = ChannelDeliveryMode::kRealtime;
  subscriber.valueCallback = [&observed](const SharedChannelData &data) {
    observed.append(data.numericValue);
  };
  channel.subscribers.insert(1, subscriber);
  auto enqueue = [&manager](int index) {
    dbr_time_double value{};
    value.value = index;
    value.severity = index % 2; /* Alarm transitions force immediate delivery. */
    event_handler_args args{};
    args.usr = reinterpret_cast<void *>(quintptr(1));
    args.dbr = &value;
    args.type = DBR_TIME_DOUBLE;
    args.count = 1;
    args.status = ECA_NORMAL;
    manager.valueCallback(args);
  };
  for (int index = 0; index < 20; ++index) {
    enqueue(index);
  }
  dbr_time_double invalidValue{};
  event_handler_args invalidArgs{};
  invalidArgs.usr = reinterpret_cast<void *>(quintptr(1));
  invalidArgs.dbr = &invalidValue;
  invalidArgs.type = DBR_TIME_DOUBLE;
  invalidArgs.count = -1;
  invalidArgs.status = ECA_NORMAL;
  manager.valueCallback(invalidArgs);
  QCOMPARE(manager.callbackEvents_.size(), size_t(20));
  invalidArgs.count = 1;
  invalidArgs.type = LAST_BUFFER_TYPE + 1;
  manager.valueCallback(invalidArgs);
  QCOMPARE(manager.callbackEvents_.size(), size_t(20));
  QTRY_COMPARE(observed.size(), 20);
  for (int index = 0; index < 20; ++index) {
    QCOMPARE(observed.at(index), double(index));
  }
  /* The two invalid payloads are real discards. */
  QCOMPARE(manager.droppedCallbackEvents_, quint64(2));
  /* Multiple producers cannot create more than one pending Qt drain or
   * exceed the fixed FIFO capacity while the UI isn't processing events. */
  std::thread first([&]() {
    for (int index = 0; index < 5000; ++index) enqueue(index);
  });
  std::thread second([&]() {
    for (int index = 0; index < 5000; ++index) enqueue(index);
  });
  first.join();
  second.join();
  QCOMPARE(manager.callbackEvents_.size(), size_t(4096));
  QVERIFY(manager.callbackDrainScheduled_);
  /* The channel keeps its newest value: older ones were coalesced, which
   * is not reported as a loss. */
  QVERIFY(manager.coalescedCallbackEvents_ > 0);
  QCOMPARE(manager.droppedCallbackEvents_, quint64(2));
  enqueue(123456);
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QCOMPARE(channel.cachedData.numericValue, 123456.0);
  QCOMPARE(manager.callbackBytes_, size_t(0));
  manager.removeCallbackChannel(1);
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::caInboxDeliversAlarmDuringLargeDisplayBurst()
{
  /* Simulate startup of a large display. The GUI has not drained its
   * initial snapshots yet, while two thousand monitors keep changing.
   * An alarm on another channel must survive all of those replacements. */
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel alarm;
  alarm.instanceId = 1;
  alarm.connected = true;
  alarm.cachedData.connected = true;
  alarm.cachedData.nativeFieldType = DBF_DOUBLE;
  alarm.cachedData.nativeElementCount = 1;
  alarm.key.requestedType = DBR_TIME_DOUBLE;
  QVector<int> observed;
  SharedChannelManager::Subscriber subscriber;
  subscriber.valueCallback = [&](const SharedChannelData &data) {
    observed.append(data.severity);
  };
  alarm.subscribers.insert(1, subscriber);
  manager.instanceIdToChannel_.insert(1, &alarm);
  const auto enqueue = [&](quint64 id, int sample, short severity = 0) {
    dbr_time_double value{};
    value.value = sample;
    value.severity = severity;
    SharedChannelManager::CallbackEvent event;
    event.channelInstanceId = id;
    event.type = DBR_TIME_DOUBLE;
    event.count = 1;
    manager.queueCallbackEvent(event, &value, sizeof(value));
  };
  constexpr int count = 7161;
  for (int id = 1; id <= count; ++id) {
    manager.callbackChannels_.insert(id);
    enqueue(id, 0);
  }
  enqueue(1, 2, 2);
  for (int tick = 1; tick <= 10; ++tick) {
    for (int id = count - 2150; id <= count; ++id) {
      enqueue(id, tick);
    }
  }
  QCOMPARE(manager.callbackEvents_.size(), size_t(count));
  QCOMPARE(manager.coalescedCallbackEvents_, quint64(21511));
  QCOMPARE(manager.droppedCallbackEvents_, quint64(0));
  QCOMPARE(manager.queuedByKey_.size(), count);
  QVERIFY(manager.supersededPayloads_.empty());
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QCOMPARE(observed, QVector<int>({2}));
  QCOMPARE(manager.callbackBytes_, size_t(0));
  QVERIFY(manager.queuedByKey_.isEmpty());
  enqueue(1, 0);
  QTRY_COMPARE(observed, QVector<int>({2, 0}));
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::caInboxKeepsGlobalOrderWhenCoalescing()
{
  SharedChannelManager manager;
  for (int id = 1; id <= 4096; ++id) {
    manager.callbackChannels_.insert(id);
  }
  using Kind = SharedChannelManager::CallbackKind;
  /* MSVC with /Zc:twoPhase- does not resolve the Kind alias in a lambda
   * default argument, so the default names the enumeration in full. */
  const auto enqueue = [&](int id,
      Kind kind = SharedChannelManager::CallbackKind::kValue) {
    SharedChannelManager::CallbackEvent event;
    event.kind = kind;
    event.channelInstanceId = id;
    manager.queueCallbackEvent(event, "a", 1);
  };

  /* The first 2 is superseded before the first 1 is, but 1 is older.
   * Metadata is independent of the same channel's value. */
  enqueue(1);
  enqueue(2);
  enqueue(1, Kind::kControlInfo);
  enqueue(2);
  enqueue(1);
  for (int id = 3; id <= 4093; ++id) {
    enqueue(id);
  }
  QCOMPARE(manager.supersededPayloads_.size(), size_t(2));
  enqueue(4094);
  QCOMPARE(manager.callbackEvents_.front().channelInstanceId, quint64(2));
  enqueue(4095);
  QCOMPARE(manager.callbackEvents_.front().kind, Kind::kControlInfo);
  QVERIFY(manager.supersededPayloads_.empty());
  enqueue(1);
  QCOMPARE(manager.callbackEvents_.front().kind, Kind::kControlInfo);
  QCOMPARE(manager.callbackEvents_.back().channelInstanceId, quint64(1));
  QCOMPARE(manager.callbackBytes_, size_t(4096));
  manager.removeCallbackChannel(1);
  QCOMPARE(manager.callbackBytes_, size_t(4094));
  enqueue(2);
  enqueue(2);
  QCOMPARE(manager.supersededPayloads_.size(), size_t(2));
  manager.removeCallbackChannel(2);
  QVERIFY(manager.supersededPayloads_.empty());
  QCOMPARE(manager.callbackBytes_, size_t(4093));
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QVERIFY(manager.queuedByKey_.isEmpty());
  QCOMPARE(manager.callbackBytes_, size_t(0));
  QCOMPARE(manager.coalescedCallbackEvents_, quint64(3));
  QCOMPARE(manager.droppedCallbackEvents_, quint64(0));
}

void TestMemoryGrowth::caInboxBoundsBytesAndDropsClosedChannels()
{
  SharedChannelManager manager;
  manager.callbackChannels_.insert(1);
  const QByteArray payload(1024 * 1024, 'x');
  SharedChannelManager::CallbackEvent event;
  event.channelInstanceId = 1;
  for (int index = 0; index < 140; ++index) {
    manager.queueCallbackEvent(event, payload.constData(), payload.size());
  }
  QVERIFY(manager.callbackBytes_ <= size_t(128 * 1024 * 1024));
  QVERIFY(manager.coalescedCallbackEvents_ > 0);
  QCOMPARE(manager.droppedCallbackEvents_, quint64(0));
  const size_t sizeBefore = manager.callbackEvents_.size();
  /* A bogus byte count must be rejected before copying its data pointer. */
  manager.queueCallbackEvent(event, payload.constData(), 65 * 1024 * 1024);
  QCOMPARE(manager.callbackEvents_.size(), sizeBefore);
  QCOMPARE(manager.droppedCallbackEvents_, quint64(1));
  manager.removeCallbackChannel(1);
  QVERIFY(manager.callbackEvents_.empty());
  QCOMPARE(manager.callbackBytes_, size_t(0));
  manager.queueCallbackEvent(event, payload.constData(), payload.size());
  QVERIFY(manager.callbackEvents_.empty());
}

void TestMemoryGrowth::caInboxPreservesDisconnectAcrossLifecycleOverflow()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel target;
  SharedChannelManager::SharedChannel noise;
  target.instanceId = 1;
  noise.instanceId = 2;
  target.connected = true;
  target.cachedData.connected = true;
  target.cachedData.hasValue = true;
  target.cachedData.numericValue = 42.0;
  manager.instanceIdToChannel_.insert(1, &target);
  manager.instanceIdToChannel_.insert(2, &noise);
  manager.callbackChannels_.insert(1);
  manager.callbackChannels_.insert(2);

  SharedChannelManager::CallbackEvent disconnected;
  disconnected.kind = SharedChannelManager::CallbackKind::kConnection;
  disconnected.channelInstanceId = 1;
  disconnected.type = -1;
  manager.queueCallbackEvent(disconnected);
  SharedChannelManager::CallbackEvent rights;
  rights.kind = SharedChannelManager::CallbackKind::kAccessRights;
  rights.channelInstanceId = 2;
  for (int index = 0; index < 4096; ++index) {
    rights.firstFlag = (index % 2) != 0;
    manager.queueCallbackEvent(rights);
  }

  /* Losing the sole disconnect leaves a stale connected value indefinitely.
   * Null CA handles keep this lifecycle test entirely synthetic. */
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QVERIFY(!target.connected);
  QVERIFY(!target.cachedData.connected);
  QVERIFY(!target.cachedData.hasValue);
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::caInboxRetainsLifecycleForEveryActiveChannel()
{
  SharedChannelManager manager;
  std::vector<std::unique_ptr<SharedChannelManager::SharedChannel>> channels;
  constexpr int channelCount = 4200;
  channels.reserve(channelCount);
  for (int index = 0; index < channelCount; ++index) {
    auto channel = std::make_unique<SharedChannelManager::SharedChannel>();
    channel->instanceId = index + 1;
    channel->connected = true;
    channel->cachedData.connected = true;
    channel->cachedData.hasValue = true;
    manager.instanceIdToChannel_.insert(channel->instanceId, channel.get());
    manager.callbackChannels_.insert(channel->instanceId);
    SharedChannelManager::CallbackEvent disconnected;
    disconnected.kind = SharedChannelManager::CallbackKind::kConnection;
    disconnected.channelInstanceId = channel->instanceId;
    disconnected.type = -1;
    manager.queueCallbackEvent(disconnected);
    channels.push_back(std::move(channel));
  }

  /* The generic inbox capacity must not discard a distinct active channel's
   * final state during a large IOC outage. */
  QTRY_VERIFY(manager.callbackEvents_.empty());
  for (const auto &channel : channels) {
    QVERIFY(!channel->connected);
    QVERIFY(!channel->cachedData.connected);
    QVERIFY(!channel->cachedData.hasValue);
  }
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::caInboxAppliesNewestLifecycleStateAfterOverflow()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel target;
  SharedChannelManager::SharedChannel noise;
  target.instanceId = 1;
  noise.instanceId = 2;
  manager.instanceIdToChannel_.insert(1, &target);
  manager.instanceIdToChannel_.insert(2, &noise);
  manager.callbackChannels_.insert(1);
  manager.callbackChannels_.insert(2);

  SharedChannelManager::CallbackEvent connection;
  connection.kind = SharedChannelManager::CallbackKind::kConnection;
  connection.channelInstanceId = 1;
  connection.type = -1;
  manager.queueCallbackEvent(connection);
  SharedChannelManager::CallbackEvent targetRights;
  targetRights.kind = SharedChannelManager::CallbackKind::kAccessRights;
  targetRights.channelInstanceId = 1;
  manager.queueCallbackEvent(targetRights);
  SharedChannelManager::CallbackEvent noiseRights = targetRights;
  noiseRights.channelInstanceId = 2;
  for (int index = 0; index < 4096; ++index) {
    noiseRights.firstFlag = (index % 2) != 0;
    manager.queueCallbackEvent(noiseRights);
  }

  /* Newer state must remain newer if overflow recovery retains the old
   * disconnect and rights events outside the ordinary FIFO. */
  connection.firstFlag = true;
  connection.type = DBF_DOUBLE;
  connection.count = 1;
  manager.queueCallbackEvent(connection);
  targetRights.firstFlag = true;
  targetRights.secondFlag = true;
  manager.queueCallbackEvent(targetRights);
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QVERIFY(target.connected);
  QVERIFY(target.cachedData.connected);
  QVERIFY(target.canRead);
  QVERIFY(target.canWrite);
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::caInboxReconnectClearsPreviousEpochAfterOverflow()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel target;
  target.instanceId = 1;
  target.connected = true;
  target.subscribed = true;
  target.cachedData.connected = true;
  target.cachedData.hasValue = true;
  target.cachedData.hasControlInfo = true;
  target.cachedData.hasTimestamp = true;
  target.cachedData.hasPrecision = true;
  target.cachedData.hasUnits = true;
  target.cachedData.units = QStringLiteral("V");
  target.cachedData.enumStrings << QStringLiteral("Old");
  target.cachedData.arrayValues << 42.0;
  target.cachedData.numericValue = 42.0;
  manager.instanceIdToChannel_.insert(1, &target);
  manager.callbackChannels_.insert(1);
  QVector<int> observedConnections;
  SharedChannelManager::Subscriber subscriber;
  subscriber.connectionCallback = [&observedConnections](bool connected,
      const SharedChannelData &) {
    observedConnections.append(connected ? 1 : 0);
  };
  target.subscribers.insert(1, subscriber);

  SharedChannelManager::CallbackEvent connection;
  connection.kind = SharedChannelManager::CallbackKind::kConnection;
  connection.channelInstanceId = 1;
  connection.type = -1;
  manager.queueCallbackEvent(connection);
  std::vector<std::unique_ptr<SharedChannelManager::SharedChannel>> noise;
  noise.reserve(4095);
  for (int index = 0; index < 4095; ++index) {
    auto channel = std::make_unique<SharedChannelManager::SharedChannel>();
    channel->instanceId = index + 2;
    manager.instanceIdToChannel_.insert(channel->instanceId, channel.get());
    manager.callbackChannels_.insert(channel->instanceId);
    SharedChannelManager::CallbackEvent rights;
    rights.kind = SharedChannelManager::CallbackKind::kAccessRights;
    rights.channelInstanceId = channel->instanceId;
    manager.queueCallbackEvent(rights);
    noise.push_back(std::move(channel));
  }
  QCOMPARE(manager.callbackEvents_.size(), size_t(4096));
  connection.firstFlag = true;
  connection.type = DBF_DOUBLE;
  connection.count = 1;
  manager.queueCallbackEvent(connection);

  /* A reconnect must still invalidate the previous connection epoch when
   * no new value or metadata has arrived. All CA resource handles are null. */
  QCOMPARE(manager.callbackEvents_.size(), size_t(4097));
  QCOMPARE(manager.callbackBytes_, size_t(0));
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QVERIFY(target.connected);
  QVERIFY(target.cachedData.connected);
  QVERIFY(!target.cachedData.hasValue);
  QVERIFY(!target.cachedData.hasControlInfo);
  QVERIFY(!target.cachedData.hasTimestamp);
  QVERIFY(!target.cachedData.hasPrecision);
  QVERIFY(!target.cachedData.hasUnits);
  QVERIFY(target.cachedData.units.isEmpty());
  QVERIFY(target.cachedData.enumStrings.isEmpty());
  QVERIFY(target.cachedData.arrayValues.isEmpty());
  QVERIFY(!target.subscribed);
  QCOMPARE(observedConnections, QVector<int>({0, 1}));
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::caInboxReconnectDeliversUnchangedFirstValue()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.instanceId = 1;
  channel.connected = true;
  channel.cachedData.connected = true;
  channel.cachedData.nativeElementCount = 1;
  channel.cachedData.nativeFieldType = DBF_DOUBLE;
  channel.key.requestedType = DBR_TIME_DOUBLE;
  manager.instanceIdToChannel_.insert(1, &channel);
  manager.callbackChannels_.insert(1);
  QVector<double> observed;
  SharedChannelManager::Subscriber subscriber;
  subscriber.deliveryMode = ChannelDeliveryMode::kRealtime;
  subscriber.valueCallback = [&observed](const SharedChannelData &data) {
    observed.append(data.numericValue);
  };
  channel.subscribers.insert(1, subscriber);
  const auto enqueueValue = [&manager]() {
    dbr_time_double value{};
    value.value = 42.0;
    event_handler_args args{};
    args.usr = reinterpret_cast<void *>(quintptr(1));
    args.dbr = &value;
    args.type = DBR_TIME_DOUBLE;
    args.count = 1;
    args.status = ECA_NORMAL;
    manager.valueCallback(args);
  };
  enqueueValue();
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QCOMPARE(observed, QVector<double>({42.0}));

  SharedChannelManager::CallbackEvent connection;
  connection.kind = SharedChannelManager::CallbackKind::kConnection;
  connection.channelInstanceId = 1;
  connection.type = -1;
  manager.queueCallbackEvent(connection);
  connection.firstFlag = true;
  connection.type = DBF_DOUBLE;
  connection.count = 1;
  manager.queueCallbackEvent(connection);
  enqueueValue();

  /* No control-info event can mask a lost first value. Null CA handles keep
   * disconnect/reconnect and the repeated snapshot entirely synthetic. */
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QVERIFY(channel.connected);
  QVERIFY(channel.cachedData.hasValue);
  QVERIFY(!channel.cachedData.hasControlInfo);
  QCOMPARE(observed, QVector<double>({42.0, 42.0}));
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::caDeliversAlarmStatusChanges()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  QVector<int> statuses;
  SharedChannelManager::Subscriber subscriber;
  subscriber.valueCallback = [&](const SharedChannelData &data) {
    statuses.append(data.status);
  };
  channel.subscribers.insert(1, subscriber);
  dbr_time_double value{};
  value.severity = 1;
  value.status = 4;
  event_handler_args args{};
  args.dbr = &value;
  args.type = DBR_TIME_DOUBLE;
  args.count = 1;
  args.status = ECA_NORMAL;
  manager.handleValue(&channel, args);
  value.status = 6;
  manager.handleValue(&channel, args);
  manager.handleValue(&channel, args);
  QCOMPARE(statuses, QVector<int>({4, 6}));
  QVERIFY(!channel.passiveDelivery.notifyPending);
}

void TestMemoryGrowth::caClearsObsoleteEnumLabels()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  dbr_ctrl_enum choices{};
  choices.no_str = 2;
  choices.strs[1][0] = 'B';
  event_handler_args args{};
  args.type = DBR_CTRL_ENUM;
  args.status = ECA_NORMAL;
  args.count = 1;
  args.dbr = &choices;
  manager.handleControlInfo(&channel, args);

  dbr_time_enum value{};
  value.value = 1;
  args.type = DBR_TIME_ENUM;
  args.dbr = &value;
  manager.handleValue(&channel, args);
  QCOMPARE(channel.cachedData.stringValue, QStringLiteral("B"));

  choices.no_str = 1;
  args.type = DBR_CTRL_ENUM;
  args.dbr = &choices;
  manager.handleControlInfo(&channel, args);
  QVERIFY(channel.cachedData.isEnum);
  QVERIFY(!channel.cachedData.isString);
  QVERIFY(channel.cachedData.stringValue.isEmpty());
}

void TestMemoryGrowth::caBoundsFixedWidthText()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  dbr_ctrl_enum choices{};
  choices.no_str = MAX_ENUM_STATES + 1;
  std::fill_n(choices.strs[0], MAX_ENUM_STRING_SIZE, 'A');
  choices.strs[1][0] = 'B';
  choices.strs[1][2] = 'C';
  event_handler_args args{};
  args.type = DBR_CTRL_ENUM;
  args.count = 1;
  args.status = ECA_NORMAL;
  args.dbr = &choices;
  manager.handleControlInfo(&channel, args);
  QCOMPARE(channel.cachedData.enumStrings.size(), MAX_ENUM_STATES);
  QCOMPARE(channel.cachedData.enumStrings.first(),
      QString(MAX_ENUM_STRING_SIZE, QLatin1Char('A')));
  QCOMPARE(channel.cachedData.enumStrings.at(1), QStringLiteral("B"));
  QCOMPARE(channel.cachedData.displayHigh, double(MAX_ENUM_STATES - 1));
}

void TestMemoryGrowth::caDeliversShortenedWaveformsOnce()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.cachedData.isArray = true;
  channel.cachedData.arrayValues = {3.0, 4.0};
  channel.lastNotifiedValue = 3.0;
  channel.lastNotifiedSeverity = 0;
  QVector<double> values;
  SharedChannelManager::Subscriber subscriber;
  subscriber.valueCallback = [&](const SharedChannelData &data) {
    values.append(data.numericValue);
  };
  channel.subscribers.insert(1, subscriber);
  dbr_time_double value{};
  value.value = 3.0;
  event_handler_args args{};
  args.dbr = &value;
  args.type = DBR_TIME_DOUBLE;
  args.count = 1;
  args.status = ECA_NORMAL;
  manager.handleValue(&channel, args);
  QCOMPARE(values, QVector<double>({3.0}));
  QVERIFY(!channel.cachedData.isArray);
  QVERIFY(channel.cachedData.arrayValues.isEmpty());

  /* A metadata callback delivers the newest value while it is pending. */
  value.value = 5.0;
  manager.handleValue(&channel, args);
  QVERIFY(channel.passiveDelivery.notifyPending);
  dbr_ctrl_double limits{};
  args.dbr = &limits;
  args.type = DBR_CTRL_DOUBLE;
  manager.handleControlInfo(&channel, args);
  QCOMPARE(values, QVector<double>({3.0, 5.0}));
  QVERIFY(!channel.passiveDelivery.notifyPending);
  QVERIFY(!channel.realtimeDelivery.notifyPending);
}

void TestMemoryGrowth::caAcceptsDynamicEmptyAndShortWaveforms()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.instanceId = 7;
  channel.cachedData.nativeElementCount = 1296;
  channel.cachedData.nativeFieldType = DBF_DOUBLE;
  channel.key.requestedType = DBR_TIME_DOUBLE;
  channel.key.elementCount = 0;
  manager.instanceIdToChannel_.insert(7, &channel);
  manager.callbackChannels_.insert(7);

  QVector<int> lengths;
  SharedChannelManager::Subscriber subscriber;
  subscriber.deliveryMode = ChannelDeliveryMode::kRealtime;
  subscriber.valueCallback = [&lengths](const SharedChannelData &data) {
    QVERIFY(data.isArray);
    lengths.append(data.arrayValues.size());
  };
  channel.subscribers.insert(1, subscriber);

  /* 400-element payload for a 1296-element waveform (NORD < NELM). */
  const size_t headerBytes =
      dbr_size[DBR_TIME_DOUBLE] - dbr_value_size[DBR_TIME_DOUBLE];
  QByteArray buf400(static_cast<int>(headerBytes + 400 * sizeof(double)), '\0');
  auto *hdr400 = reinterpret_cast<dbr_time_double *>(buf400.data());
  hdr400->severity = 0;
  double *vals400 = &hdr400->value;
  for (int i = 0; i < 400; ++i) {
    vals400[i] = 10.0 + i;
  }
  event_handler_args args{};
  args.usr = reinterpret_cast<void *>(quintptr(7));
  args.dbr = buf400.constData();
  args.type = DBR_TIME_DOUBLE;
  args.count = 400;
  args.status = ECA_NORMAL;
  manager.valueCallback(args);
  QTRY_COMPARE(lengths.size(), 1);
  QCOMPARE(lengths.last(), 400);
  QCOMPARE(channel.cachedData.arrayValues.last(), 409.0);

  /* Shrink to 1 element on the same native waveform. */
  dbr_time_double oneVal{};
  oneVal.severity = 1; /* Severity change forces immediate delivery. */
  oneVal.value = 42.0;
  args.dbr = &oneVal;
  args.count = 1;
  manager.valueCallback(args);
  QTRY_COMPARE(lengths.size(), 2);
  QCOMPARE(lengths.last(), 1);
  QCOMPARE(channel.cachedData.arrayValues.first(), 42.0);
  QCOMPARE(channel.cachedData.numericValue, 42.0);

  /* Shrink to 0 elements (NORD == 0, header-only buffer). */
  QByteArray headerOnly(static_cast<int>(headerBytes), '\0');
  auto *hdr0 = reinterpret_cast<dbr_time_double *>(headerOnly.data());
  hdr0->severity = 2; /* Severity change forces immediate delivery. */
  args.dbr = headerOnly.constData();
  args.count = 0;
  manager.valueCallback(args);
  QTRY_COMPARE(lengths.size(), 3);
  QCOMPARE(lengths.last(), 0);
  QVERIFY(channel.cachedData.isArray);
  QVERIFY(!channel.cachedData.isNumeric);

  /* Also verify header-only DBR_TIME_CHAR with NORD == 0. */
  SharedChannelManager::SharedChannel charChannel;
  charChannel.cachedData.nativeElementCount = 64;
  charChannel.cachedData.nativeFieldType = DBF_CHAR;
  const size_t charHeaderBytes =
      dbr_size[DBR_TIME_CHAR] - dbr_value_size[DBR_TIME_CHAR];
  QByteArray charHdr(static_cast<int>(charHeaderBytes), '\0');
  event_handler_args charArgs{};
  charArgs.dbr = charHdr.constData();
  charArgs.type = DBR_TIME_CHAR;
  charArgs.count = 0;
  charArgs.status = ECA_NORMAL;
  manager.handleValue(&charChannel, charArgs);
  QVERIFY(charChannel.cachedData.isCharArray);
  QVERIFY(charChannel.cachedData.isString);
  QVERIFY(charChannel.cachedData.charArrayValue.isEmpty());
  QVERIFY(charChannel.cachedData.stringValue.isEmpty());
}

void TestMemoryGrowth::caPutDeliversUnchangedNextValue()
{
  /* A control shows the value it writes. When the IOC clamps or rejects the
   * write it may post the value it already held; that monitor must still
   * reach the control so it returns to the IOC's value. */
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.instanceId = 1;
  channel.connected = true;
  channel.cachedData.connected = true;
  channel.cachedData.nativeElementCount = 1;
  channel.cachedData.nativeFieldType = DBF_DOUBLE;
  channel.key.pvName = QStringLiteral("audit:clamped");
  channel.key.requestedType = DBR_TIME_DOUBLE;
  manager.channels_.insert(channel.key, &channel);
  manager.instanceIdToChannel_.insert(1, &channel);
  manager.callbackChannels_.insert(1);
  /* The channel lives on the stack; detach it even when a check fails. */
  const auto detach = qScopeGuard([&manager]() {
    manager.removeCallbackChannel(1);
    manager.channels_.clear();
    manager.instanceIdToChannel_.clear();
  });
  QVector<double> observed;
  SharedChannelManager::Subscriber subscriber;
  subscriber.deliveryMode = ChannelDeliveryMode::kRealtime;
  subscriber.valueCallback = [&observed](const SharedChannelData &data) {
    observed.append(data.numericValue);
  };
  channel.subscribers.insert(1, subscriber);
  const auto enqueueValue = [&manager]() {
    dbr_time_double value{};
    value.value = 10.0;
    event_handler_args args{};
    args.usr = reinterpret_cast<void *>(quintptr(1));
    args.dbr = &value;
    args.type = DBR_TIME_DOUBLE;
    args.count = 1;
    args.status = ECA_NORMAL;
    manager.valueCallback(args);
  };
  enqueueValue();
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QCOMPARE(observed, QVector<double>({10.0}));

  /* Without a write, an unchanged monitor is not delivered again. */
  enqueueValue();
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QCOMPARE(observed, QVector<double>({10.0}));

  /* After a write, the next monitor is delivered even though it is
   * unchanged, and only that one. */
  manager.deliverNextValueAfterPut(QStringLiteral("audit:clamped"));
  enqueueValue();
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QCOMPARE(observed, QVector<double>({10.0, 10.0}));
  enqueueValue();
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QCOMPARE(observed, QVector<double>({10.0, 10.0}));
}

void TestMemoryGrowth::caDenialInvalidatesSamplesUntilFreshValue()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.instanceId = 1;
  channel.connected = true;
  channel.cachedData.connected = true;
  channel.cachedData.nativeFieldType = DBF_DOUBLE;
  channel.cachedData.nativeElementCount = 1;
  manager.instanceIdToChannel_.insert(1, &channel);
  manager.subscriptionToChannel_.insert(3, &channel);
  const auto cleanup = qScopeGuard([&]() {
    manager.subscriptionToChannel_.clear();
    manager.instanceIdToChannel_.clear();
  });

  QVector<double> values;
  QVector<bool> rights;
  SharedChannelManager::Subscriber sub;
  sub.valueCallback = [&](const SharedChannelData &data) {
    values.append(data.numericValue);
  };
  sub.accessRightsCallback = [&](bool canRead, bool) {
    rights.append(canRead);
  };
  channel.subscribers.insert(1, sub);
  sub.deliveryMode = ChannelDeliveryMode::kRealtime;
  channel.subscribers.insert(2, sub);
  manager.handleAccessRights(&channel, true, true);
  dbr_time_double value{};
  value.value = 42;
  event_handler_args args{};
  args.dbr = &value;
  args.type = DBR_TIME_DOUBLE;
  args.count = 1;
  args.status = ECA_NORMAL;
  manager.handleValue(&channel, args);
  manager.handleAccessRights(&channel, true, false);
  QVERIFY(channel.cachedData.hasValue);
  QCOMPARE(values, QVector<double>({42, 42}));
  value.value = 43;
  manager.handleValue(&channel, args);
  QVERIFY(channel.passiveDelivery.notifyPending);
  QVERIFY(channel.realtimeDelivery.notifyPending);

  manager.handleAccessRights(&channel, false, false);
  QVERIFY(!channel.passiveDelivery.notifyPending);
  QVERIFY(!channel.realtimeDelivery.notifyPending);
  QVERIFY(!channel.cachedData.hasValue);
  QVERIFY(!channel.cachedData.hasTimestamp);
  QCOMPARE(channel.cachedData.nativeFieldType, short(DBF_DOUBLE));
  QCOMPARE(channel.cachedData.nativeElementCount, 1L);
  value.value = 91;
  value.severity = 2;
  manager.handleValue(&channel, args);
  QVERIFY(!channel.cachedData.hasValue);
  channel.subscribers.insert(3, sub);
  manager.deliverInitialState(3);
  QVERIFY(!rights.last());
  manager.handleAccessRights(&channel, true, false);
  manager.onDeferredValueNotify(1, ChannelDeliveryMode::kPassive);
  manager.onDeferredValueNotify(1, ChannelDeliveryMode::kRealtime);
  manager.deliverInitialState(3);
  QVERIFY(rights.last());
  QCOMPARE(values.size(), 2);

  /* Even the last retained value from before denial must be delivered
   * immediately if it is also the first fresh sample after the grant. */
  value.value = 43;
  value.severity = 0;
  manager.handleValue(&channel, args);
  QCOMPARE(values, QVector<double>({42, 42, 43, 43, 43}));
}

void TestMemoryGrowth::caInitialDenialPrecedesFirstValue()
{
  SharedChannelManager manager;
  for (bool rightsFirst : {false, true}) {
    SharedChannelManager::SharedChannel channel;
    SharedChannelManager::Subscriber sub;
    QString events;
    sub.connectionCallback = [&](bool connected, const SharedChannelData &) {
      events += connected ? 'C' : 'D';
    };
    sub.accessRightsCallback = [&](bool canRead, bool) {
      events += canRead ? 'R' : 'X';
    };
    channel.subscribers.insert(1, sub);
    if (rightsFirst) {
      manager.handleAccessRights(&channel, false, false);
    }
    manager.handleConnection(&channel, true);
    manager.handleAccessRights(&channel, false, false);
    QCOMPARE(events, QStringLiteral("CX"));
    manager.handleConnection(&channel, false);
    manager.handleAccessRights(&channel, false, false);
    manager.handleAccessRights(&channel, true, false);
    manager.handleConnection(&channel, true);
    QCOMPARE(events, QStringLiteral("CXDCR"));
  }
}

void TestMemoryGrowth::caInboxRetainsReadLossAcrossGrantAtCapacity()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.connected = channel.cachedData.connected = true;
  channel.instanceId = 1;
  manager.instanceIdToChannel_.insert(1, &channel);
  const auto cleanup = qScopeGuard([&]() { manager.instanceIdToChannel_.clear(); });
  manager.handleAccessRights(&channel, true, true);
  channel.cachedData.hasValue = true;
  SharedChannelManager::CallbackEvent rights;
  rights.kind = SharedChannelManager::CallbackKind::kAccessRights;
  for (int id = 1; id <= 4096; ++id) {
    manager.callbackChannels_.insert(id);
    rights.channelInstanceId = id;
    manager.queueCallbackEvent(rights);
  }
  rights.channelInstanceId = 1;
  rights.firstFlag = true;
  manager.queueCallbackEvent(rights);
  QTRY_VERIFY(manager.callbackEvents_.empty());
  QVERIFY(channel.connected);
  QVERIFY(channel.canRead);
  QVERIFY(!channel.cachedData.hasValue);
}

void TestMemoryGrowth::caSamplesRetainAccessAndClearItOnDisconnect()
{
  SharedChannelManager manager;
  SharedChannelManager::SharedChannel channel;
  channel.instanceId = 1;
  channel.connected = true;
  channel.cachedData.connected = true;
  manager.instanceIdToChannel_.insert(1, &channel);
  SharedChannelData observed;
  bool subscriberWritable = false;
  SharedChannelManager::Subscriber subscriber;
  subscriber.connectionCallback = [&](bool connected,
      const SharedChannelData &data) {
    observed = data;
    if (!connected) {
      subscriberWritable = false;
    }
  };
  subscriber.accessRightsCallback = [&](bool, bool canWrite) {
    subscriberWritable = canWrite;
  };
  subscriber.valueCallback = [&](const SharedChannelData &data) {
    observed = data;
  };
  channel.subscribers.insert(1, subscriber);

  manager.handleAccessRights(&channel, true, true);
  manager.dispatchConnectionCallbacks(&channel, true);
  QVERIFY(observed.canRead);
  QVERIFY(observed.canWrite);
  manager.handleAccessRights(&channel, true, false);
  manager.dispatchValueCallbacks(&channel, ChannelDeliveryMode::kPassive);
  QVERIFY(observed.canRead);
  QVERIFY(!observed.canWrite);

  manager.handleAccessRights(&channel, true, true);
  /* Null CA resource handles keep the disconnect entirely synthetic. */
  manager.handleConnection(&channel, false);
  QVERIFY(!observed.connected);
  QVERIFY(!observed.canRead);
  QVERIFY(!observed.canWrite);
  QVERIFY(!channel.canRead);
  QVERIFY(!channel.canWrite);
  QVERIFY(!subscriberWritable);

  /* No intervening denied-access callback is guaranteed after inbox
   * coalescing. Restoring identical rights must re-enable the subscriber. */
  manager.handleConnection(&channel, true);
  QVERIFY(!subscriberWritable);
  manager.handleAccessRights(&channel, true, true);
  QVERIFY(subscriberWritable);
  manager.dispatchValueCallbacks(&channel, ChannelDeliveryMode::kPassive);
  QVERIFY(observed.connected);
  QVERIFY(observed.canRead);
  QVERIFY(observed.canWrite);
  manager.instanceIdToChannel_.clear();
}

void TestMemoryGrowth::pluginDiagnosticsAreBoundedAndDeduplicated()
{
  auto &manager = QtedmPluginManager::instance();
  manager.resetForTesting();
  for (int index = 0; index < 10000; ++index) {
    manager.reportDiagnostic(QStringLiteral("test"), QStringLiteral("failure"));
  }
  QCOMPARE(manager.diagnostics().size(), 1);
  QVERIFY(manager.diagnostics().first().contains(QStringLiteral("10000")));
  for (int index = 0; index < 1000; ++index) {
    manager.reportDiagnostic(QStringLiteral("test"),
        QString::number(index) + QString(4000, QLatin1Char('x')));
  }
  const QStringList messages = manager.diagnostics();
  QVERIFY(messages.size() <= 256);
  qsizetype characters = 0;
  for (const QString &message : messages) characters += message.size();
  QVERIFY(characters <= 256 * 1024);
  QVERIFY(messages.last().startsWith(QStringLiteral("test: 999")));
  QVERIFY(messages.last().contains(QStringLiteral("truncated")));
  manager.resetForTesting();
}

void TestMemoryGrowth::auditViewsAreBoundedAndReleaseOnHide()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QByteArray previousDirectory = qgetenv("QTEDM_AUDIT_DIR");
  qputenv("QTEDM_AUDIT_DIR", directory.path().toUtf8());
  QFile file(directory.filePath(QStringLiteral("audit_20200101_000000_1.log")));
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("# User: unit\n");
  for (int chunk = 0; chunk < 32; ++chunk) {
    file.write(QByteArray(64 * 1024, 'x'));
  }
  file.write("\n");
  const QByteArray timestamp = QDateTime::currentDateTimeUtc()
      .toString(Qt::ISODate).toUtf8();
  const QByteArray record = timestamp + "|unit|TextEntry|TEST:PV|1|"
      + QByteArray(200, 'd') + "\n";
  for (int index = 0; index < 8000; ++index) file.write(record);
  file.write(timestamp + "|unit|TextEntry|LAST:PV|2|display.adl\n");
  file.close();

  AuditLogViewerDialog dialog(QApplication::palette(), QFont());
  dialog.currentUser_ = QStringLiteral("unit");
  dialog.showAndRaise();
  QVERIFY(dialog.logContent_->toPlainText().contains(QStringLiteral("LAST:PV")));
  QVERIFY(dialog.logContent_->toPlainText().contains(QStringLiteral("bounded tail")));
  QVERIFY(dialog.logContent_->toPlainText().size() < 540000);
  dialog.pvSearchEdit_->setText(QStringLiteral("TEST:*"));
  dialog.startDateEdit_->setDateTime(QDateTime::currentDateTime().addSecs(-3600));
  dialog.endDateEdit_->setDateTime(QDateTime::currentDateTime().addSecs(3600));
  dialog.performSearch();
  QVERIFY(dialog.searchResults_->toPlainText().contains(QStringLiteral("truncated")));
  QVERIFY(dialog.searchResults_->toPlainText().size() < 530000);
  dialog.hide();
  QVERIFY(dialog.logContent_->toPlainText().isEmpty());
  QVERIFY(dialog.searchResults_->toPlainText().isEmpty());
  QCOMPARE(dialog.logFileCombo_->count(), 0);
  if (previousDirectory.isNull()) qunsetenv("QTEDM_AUDIT_DIR");
  else qputenv("QTEDM_AUDIT_DIR", previousDirectory);
}

void TestMemoryGrowth::imageReservationsFollowSharedFrameOwnership()
{
  ImageMemoryBudget budget(100);
  auto pixels = std::make_shared<std::vector<quint8>>(4, 1);
  NtNdArrayFrame frame;
  frame.data = std::shared_ptr<const void>(pixels, pixels->data());
  frame.byteCount = frame.elementCount = 4;
  frame.dimensions = {{2}, {2}};
  frame.colorMode = NtNdArrayColorMode::kMono;
  NtNdArrayDecodeOptions options;
  quint64 workingBytes = 0;
  QString error;
  QVERIFY(NtNdArrayImageDecoder::validate(frame, options, &workingBytes, &error));
  QCOMPARE(workingBytes, quint64(36));
  frame.memoryReservation = budget.reserve(workingBytes);
  QVERIFY(frame.memoryReservation);
  QVERIFY(!budget.reserve(65));
  auto decoded = NtNdArrayImageDecoder::decode(frame, options);
  QVERIFY(decoded.valid);
  auto copy = decoded;
  decoded = {};
  frame = {};
  QCOMPARE(budget.bytesInUse(), uint64_t(36));
  copy = {};
  QCOMPARE(budget.bytesInUse(), uint64_t(0));
  QVERIFY(budget.reserve(100));
}

QTEST_MAIN(TestMemoryGrowth)
#include "test_memory_growth.moc"
