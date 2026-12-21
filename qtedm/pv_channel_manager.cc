#include "pv_channel_manager.h"

#include <algorithm>

#include <QDebug>

#include "audit_logger.h"
#include "channel_access_context.h"
#include "pva_channel_manager.h"
#include "plugin_manager.h"
#include "shared_channel_manager.h"
#include "qtedm_logging.h"
#include "soft_pv_registry.h"

namespace {

/* A write that was asked for and not made is reported where an operator
 * will see it: MEDM posts "ca_put failed" to its Message Window, and so
 * does this. Returns ok, for use in a return statement. */
bool reportIfFailed(bool ok, const QString &pvName,
    const QString &valueDescription, const QString &reason)
{
  if (!ok) {
    qCWarning(qtedmOperatorLog).noquote()
        << QStringLiteral("Write of %1 to %2 failed: %3")
               .arg(valueDescription, pvName,
                   reason.isEmpty() ? QStringLiteral("no reason was given")
                                    : reason);
  }
  return ok;
}

}  // namespace

PvChannelManager &PvChannelManager::instance()
{
  static PvChannelManager manager;
  return manager;
}

SubscriptionHandle PvChannelManager::subscribe(
    const QString &pvName,
    chtype requestedType,
    long elementCount,
    ChannelValueCallback valueCallback,
    ChannelConnectionCallback connectionCallback,
    ChannelAccessRightsCallback accessRightsCallback,
    ChannelDeliveryMode deliveryMode)
{
  if (accessRightsCallback) {
    ChannelAccessRightsCallback requestedCallback =
        std::move(accessRightsCallback);
    accessRightsCallback =
        [this, callback = std::move(requestedCallback)](
            bool canRead, bool canWrite) {
          callback(canRead, canWrite && !isObserveOnly());
        };
  }

  if (QtedmPluginManager::instance().supportsDataProvider(pvName)) {
    return QtedmPluginManager::instance().subscribeDataProvider(pvName,
        std::move(valueCallback), std::move(connectionCallback),
        std::move(accessRightsCallback), deliveryMode);
  }

  ParsedPvName parsed = parsePvName(pvName);
  if (parsed.protocol == PvProtocol::kCa
      && SoftPvRegistry::instance().isRegistered(parsed.pvName)) {
    return SoftPvRegistry::instance().subscribe(parsed.pvName,
        std::move(valueCallback), std::move(connectionCallback),
        std::move(accessRightsCallback), deliveryMode);
  }

  ChannelAccessContext::instance().ensureInitializedForProtocol(parsed.protocol);

  if (parsed.protocol == PvProtocol::kPva) {
    return PvaChannelManager::instance().subscribe(pvName, requestedType,
        elementCount, std::move(valueCallback), std::move(connectionCallback),
        std::move(accessRightsCallback), deliveryMode);
  }

  return SharedChannelManager::instance().subscribe(pvName, requestedType,
      elementCount, std::move(valueCallback), std::move(connectionCallback),
      std::move(accessRightsCallback), deliveryMode);
}

bool PvChannelManager::usesChannelAccess(const QString &pvName) const
{
  if (QtedmPluginManager::instance().supportsDataProvider(pvName)) {
    return false;
  }
  const ParsedPvName parsed = parsePvName(pvName);
  return parsed.protocol == PvProtocol::kCa
      && !SoftPvRegistry::instance().isRegistered(parsed.pvName);
}

bool PvChannelManager::putValue(const QString &pvName, double value,
    bool logProviderPut)
{
  const QString description = QString::number(value, 'g', 15);
  if (rejectWrite(pvName, description)) {
    return false;
  }
  if (QtedmPluginManager::instance().supportsDataProvider(pvName)) {
    QString error;
    const bool success = QtedmPluginManager::instance().putDataProvider(
        pvName, value, &error);
    if (success && logProviderPut) {
      AuditLogger::instance().logPut(pvName, value,
          QStringLiteral("PluginDataProvider"));
    }
    return reportIfFailed(success, pvName, description, error);
  }
  ParsedPvName parsed = parsePvName(pvName);
  if (parsed.protocol == PvProtocol::kCa
      && SoftPvRegistry::instance().isRegistered(parsed.pvName)) {
    return reportIfFailed(
        SoftPvRegistry::instance().putValue(parsed.pvName, value),
        pvName, description, QStringLiteral("the soft PV did not accept it"));
  }
  if (parsed.protocol == PvProtocol::kPva) {
    return reportIfFailed(
        PvaChannelManager::instance().putValue(pvName, value),
        pvName, description,
        QStringLiteral("the PVA channel is not connected or refused it"));
  }
  const bool ok =
      SharedChannelManager::instance().putValue(pvName, value);
  return reportIfFailed(ok, pvName, description,
      ok ? QString() : SharedChannelManager::instance().lastPutError());
}

bool PvChannelManager::putValue(const QString &pvName, const QString &value,
    bool logProviderPut)
{
  const QString description = value;
  if (rejectWrite(pvName, description)) {
    return false;
  }
  if (QtedmPluginManager::instance().supportsDataProvider(pvName)) {
    QString error;
    const bool success = QtedmPluginManager::instance().putDataProvider(
        pvName, value, &error);
    if (success && logProviderPut) {
      AuditLogger::instance().logPut(pvName, value,
          QStringLiteral("PluginDataProvider"));
    }
    return reportIfFailed(success, pvName, description, error);
  }
  ParsedPvName parsed = parsePvName(pvName);
  if (parsed.protocol == PvProtocol::kCa
      && SoftPvRegistry::instance().isRegistered(parsed.pvName)) {
    return reportIfFailed(
        SoftPvRegistry::instance().putValue(parsed.pvName, value),
        pvName, description, QStringLiteral("the soft PV did not accept it"));
  }
  if (parsed.protocol == PvProtocol::kPva) {
    return reportIfFailed(
        PvaChannelManager::instance().putValue(pvName, value),
        pvName, description,
        QStringLiteral("the PVA channel is not connected or refused it"));
  }
  const bool ok =
      SharedChannelManager::instance().putValue(pvName, value);
  return reportIfFailed(ok, pvName, description,
      ok ? QString() : SharedChannelManager::instance().lastPutError());
}

bool PvChannelManager::putValue(const QString &pvName, dbr_enum_t value,
    bool logProviderPut)
{
  const QString description = QString::number(value);
  if (rejectWrite(pvName, description)) {
    return false;
  }
  if (QtedmPluginManager::instance().supportsDataProvider(pvName)) {
    QString error;
    const bool success = QtedmPluginManager::instance().putDataProvider(
        pvName, QVariant::fromValue(static_cast<unsigned int>(value)), &error);
    if (success && logProviderPut) {
      AuditLogger::instance().logPut(pvName, static_cast<int>(value),
          QStringLiteral("PluginDataProvider"));
    }
    return reportIfFailed(success, pvName, description, error);
  }
  ParsedPvName parsed = parsePvName(pvName);
  if (parsed.protocol == PvProtocol::kCa
      && SoftPvRegistry::instance().isRegistered(parsed.pvName)) {
    return reportIfFailed(
        SoftPvRegistry::instance().putValue(parsed.pvName, value),
        pvName, description, QStringLiteral("the soft PV did not accept it"));
  }
  if (parsed.protocol == PvProtocol::kPva) {
    return reportIfFailed(
        PvaChannelManager::instance().putValue(pvName, value),
        pvName, description,
        QStringLiteral("the PVA channel is not connected or refused it"));
  }
  const bool ok =
      SharedChannelManager::instance().putValue(pvName, value);
  return reportIfFailed(ok, pvName, description,
      ok ? QString() : SharedChannelManager::instance().lastPutError());
}

bool PvChannelManager::putCharArrayValue(const QString &pvName,
    const QByteArray &value, bool logProviderPut)
{
  const QString description = QStringLiteral("<char-array:%1 bytes>").arg(value.size());
  if (rejectWrite(pvName, description)) {
    return false;
  }
  if (QtedmPluginManager::instance().supportsDataProvider(pvName)) {
    QString error;
    const bool success = QtedmPluginManager::instance().putDataProvider(
        pvName, value, &error);
    if (success && logProviderPut) {
      AuditLogger::instance().logPut(pvName,
          QStringLiteral("<char-array:%1 bytes>").arg(value.size()),
          QStringLiteral("PluginDataProvider"));
    }
    return reportIfFailed(success, pvName, description, error);
  }
  ParsedPvName parsed = parsePvName(pvName);
  if (parsed.protocol == PvProtocol::kCa
      && SoftPvRegistry::instance().isRegistered(parsed.pvName)) {
    return reportIfFailed(
        SoftPvRegistry::instance().putCharArrayValue(parsed.pvName, value),
        pvName, description, QStringLiteral("the soft PV did not accept it"));
  }
  if (parsed.protocol == PvProtocol::kPva) {
    return reportIfFailed(
        PvaChannelManager::instance().putValue(pvName, QString::fromLatin1(value)),
        pvName, description,
        QStringLiteral("the PVA channel is not connected or refused it"));
  }
  const bool ok =
      SharedChannelManager::instance().putCharArrayValue(pvName, value);
  return reportIfFailed(ok, pvName, description,
      ok ? QString() : SharedChannelManager::instance().lastPutError());
}

bool PvChannelManager::putArrayValue(const QString &pvName,
    const QVector<double> &values, bool logProviderPut)
{
  const QString description = QStringLiteral("<numeric-array:%1 elements>").arg(values.size());
  if (rejectWrite(pvName, description)) {
    return false;
  }
  if (QtedmPluginManager::instance().supportsDataProvider(pvName)) {
    QVariantList list;
    list.reserve(values.size());
    for (double value : values) {
      list.append(value);
    }
    QString error;
    const bool success = QtedmPluginManager::instance().putDataProvider(
        pvName, list, &error);
    if (success && logProviderPut) {
      AuditLogger::instance().logPut(pvName,
          QStringLiteral("<numeric-array:%1 elements>").arg(values.size()),
          QStringLiteral("PluginDataProvider"));
    }
    return reportIfFailed(success, pvName, description, error);
  }
  ParsedPvName parsed = parsePvName(pvName);
  if (parsed.protocol == PvProtocol::kCa
      && SoftPvRegistry::instance().isRegistered(parsed.pvName)) {
    return reportIfFailed(
        SoftPvRegistry::instance().putArrayValue(parsed.pvName, values),
        pvName, description, QStringLiteral("the soft PV did not accept it"));
  }
  if (parsed.protocol == PvProtocol::kPva) {
    return reportIfFailed(
        PvaChannelManager::instance().putArrayValue(pvName, values),
        pvName, description,
        QStringLiteral("the PVA channel is not connected or refused it"));
  }
  const bool ok =
      SharedChannelManager::instance().putArrayValue(pvName, values);
  return reportIfFailed(ok, pvName, description,
      ok ? QString() : SharedChannelManager::instance().lastPutError());
}

int PvChannelManager::retryDisconnectedChannels()
{
  return SharedChannelManager::instance().retryDisconnectedChannels();
}

int PvChannelManager::uniqueChannelCount() const
{
  return SharedChannelManager::instance().uniqueChannelCount()
      + PvaChannelManager::instance().uniqueChannelCount();
}

int PvChannelManager::totalSubscriptionCount() const
{
  return SharedChannelManager::instance().totalSubscriptionCount()
      + PvaChannelManager::instance().totalSubscriptionCount();
}

int PvChannelManager::connectedChannelCount() const
{
  return SharedChannelManager::instance().connectedChannelCount()
      + PvaChannelManager::instance().connectedChannelCount();
}

QList<ChannelSummary> PvChannelManager::channelSummaries() const
{
  QList<ChannelSummary> summaries = SharedChannelManager::instance().channelSummaries();
  summaries.append(PvaChannelManager::instance().channelSummaries());
  std::sort(summaries.begin(), summaries.end(),
      [](const ChannelSummary &a, const ChannelSummary &b) {
        return a.pvName < b.pvName;
      });
  return summaries;
}

void PvChannelManager::resetUpdateCounters()
{
  SharedChannelManager::instance().resetUpdateCounters();
  PvaChannelManager::instance().resetUpdateCounters();
}

double PvChannelManager::elapsedSecondsSinceReset() const
{
  return std::max(SharedChannelManager::instance().elapsedSecondsSinceReset(),
      PvaChannelManager::instance().elapsedSecondsSinceReset());
}

void PvChannelManager::setObserveOnly(bool observeOnly)
{
  observeOnly_.store(observeOnly, std::memory_order_release);
}

bool PvChannelManager::isObserveOnly() const
{
  return observeOnly_.load(std::memory_order_acquire);
}

bool PvChannelManager::rejectWrite(const QString &pvName,
    const QString &valueDescription)
{
  if (!isObserveOnly()) {
    return false;
  }
  AuditLogger::instance().logBlockedPut(pvName, valueDescription,
      QStringLiteral("ObserveOnly"));
  /* Deliberate, so it is listed in the Message Window without raising
   * it. */
  qWarning().noquote()
      << QStringLiteral("Write of %1 to %2 blocked: QtEDM is observe-only")
             .arg(valueDescription, pvName);
  return true;
}
