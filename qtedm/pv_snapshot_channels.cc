#include "pv_snapshot_channels.h"

#include <QByteArray>

#include "channel_access_context.h"
#include "plugin_manager.h"
#include "pv_protocol.h"
#include "shared_channel_manager.h"
#include "soft_pv_registry.h"

PvSnapshotChannels::PvSnapshotChannels(const QStringList &names,
    double connectTimeoutSeconds, double timeBudgetSeconds)
  : timeBudgetSeconds_(timeBudgetSeconds)
{
  timer_.start();

  bool contextReady = false;
  bool anyPending = false;
  for (const QString &rawName : names) {
    const QString name = rawName.trimmed();
    if (name.isEmpty() || items_.contains(name)) {
      continue;
    }
    if (QtedmPluginManager::instance().supportsDataProvider(name)) {
      continue;
    }
    const ParsedPvName parsed = parsePvName(name);
    if (parsed.protocol != PvProtocol::kCa
        || SoftPvRegistry::instance().isRegistered(parsed.pvName)) {
      continue;
    }

    if (!contextReady) {
      ChannelAccessContext &context = ChannelAccessContext::instance();
      context.ensureInitializedForProtocol(PvProtocol::kCa);
      if (!context.isInitializedForProtocol(PvProtocol::kCa)) {
        /* Without Channel Access nothing here can be reached. */
        items_.insert(name, Item{});
        continue;
      }
      contextReady = true;
    }

    Item item;
    bool monitored = false;
    item.channel = SharedChannelManager::instance().connectedChannelId(name,
        &monitored);
    if (item.channel) {
      item.connected = true;
    } else if (!monitored) {
      const QByteArray nameBytes = name.toLatin1();
      chid created = nullptr;
      if (!nameBytes.isEmpty()
          && ca_create_channel(nameBytes.constData(), nullptr, nullptr,
                 CA_PRIORITY_DEFAULT, &created) == ECA_NORMAL) {
        item.channel = created;
        item.owned = true;
        ++createdChannels_;
        anyPending = true;
      }
    }
    /* A PV the displays monitor but have not reached stays unreachable:
     * a second channel would be looking for the same server. */
    items_.insert(name, item);
  }

  if (anyPending) {
    /* One wait for all of them. It returns as soon as every channel has
     * connected, and after the timeout otherwise. */
    ca_pend_io(connectTimeoutSeconds);
    for (Item &item : items_) {
      if (item.owned) {
        item.connected = ca_state(item.channel) == cs_conn;
      }
    }
  }
}

PvSnapshotChannels::~PvSnapshotChannels()
{
  for (const Item &item : items_) {
    if (item.owned && item.channel) {
      ca_clear_channel(item.channel);
    }
  }
}

PvSnapshotChannels::State PvSnapshotChannels::state(const QString &name,
    chid *channel) const
{
  if (channel) {
    *channel = nullptr;
  }
  const auto it = items_.constFind(name.trimmed());
  if (it == items_.constEnd()) {
    return State::kNotManaged;
  }
  /* It may have dropped since the wait. */
  if (!it->connected || !it->channel || ca_state(it->channel) != cs_conn) {
    return State::kUnreachable;
  }
  if (channel) {
    *channel = it->channel;
  }
  return State::kConnected;
}

bool PvSnapshotChannels::timeBudgetExceeded() const
{
  return timer_.elapsed() > static_cast<qint64>(timeBudgetSeconds_ * 1000.0);
}

int PvSnapshotChannels::createdChannelCount() const
{
  return createdChannels_;
}
