#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QString>
#include <QStringList>

#include <cadef.h>

/* The Channel Access channels for one pass over a list of PVs, as made by
 * Save PV Snapshot and Compare / Restore PV Snapshot.
 *
 * Those used to create a new channel for each PV in turn and wait up to a
 * second for it to connect, on the thread that draws the displays. A
 * display of several hundred PVs whose IOC was down therefore froze every
 * display for several minutes. Here the wait is taken once for all the
 * PVs together:
 *
 *  - a PV that a display already monitors uses that display's channel,
 *    with no wait at all, and one the displays have been unable to reach
 *    is known to be unreachable at once;
 *  - channels for the remaining PVs are all created first and then given
 *    one shared wait to connect.
 *
 * The object also keeps the time since it was made, so that a pass which
 * runs into trouble later (an IOC that stops answering part way through)
 * can be cut short. */
class PvSnapshotChannels
{
public:
  enum class State
  {
    /* Not a Channel Access PV (soft, PVA or plugin PV), or not in the
     * list. Such PVs are read the way they always were. */
    kNotManaged,
    kConnected,
    kUnreachable
  };

  /* The one wait for new channels to connect. */
  static constexpr double kConnectTimeoutSeconds = 2.0;
  /* How long a whole pass may take before the rest is given up. */
  static constexpr double kTimeBudgetSeconds = 15.0;

  explicit PvSnapshotChannels(const QStringList &names,
      double connectTimeoutSeconds = kConnectTimeoutSeconds,
      double timeBudgetSeconds = kTimeBudgetSeconds);
  ~PvSnapshotChannels();

  PvSnapshotChannels(const PvSnapshotChannels &) = delete;
  PvSnapshotChannels &operator=(const PvSnapshotChannels &) = delete;

  /* The state of name, and through channel its connected channel. */
  State state(const QString &name, chid *channel = nullptr) const;

  bool timeBudgetExceeded() const;

  /* The channels made here, as opposed to borrowed from the displays. */
  int createdChannelCount() const;

private:
  struct Item
  {
    chid channel = nullptr;
    bool owned = false;
    bool connected = false;
  };

  QHash<QString, Item> items_;
  QElapsedTimer timer_;
  double timeBudgetSeconds_ = kTimeBudgetSeconds;
  int createdChannels_ = 0;
};
