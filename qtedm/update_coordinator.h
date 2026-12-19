#pragma once

#include <functional>

#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QRect>
#include <QRegion>
#include <QTimer>
#include <QVector>

class QWidget;

/**
 * @brief Coordinates widget updates to reduce event loop congestion.
 *
 * Instead of each widget calling update() immediately when data changes,
 * widgets register their pending updates with this coordinator. The
 * coordinator batches all pending updates and triggers them at a fixed
 * rate (default 10Hz = 100ms, MEDM's rate), reducing event loop congestion from
 * many individual paint events.
 *
 * The coordinator also implements adaptive rate throttling similar to
 * the StripChart widget. When timer callbacks are consistently late
 * (indicating network or system load), the update interval is increased
 * to reduce load. This helps maintain smooth performance over slow or
 * variable network connections.
 *
 * Widgets that need high-frequency updates (like StripChart and
 * CartesianPlot) should NOT use this coordinator and instead call
 * update() directly.
 */
class UpdateCoordinator
{
public:
  static UpdateCoordinator &instance();

  /**
   * @brief Request an update for a widget.
   *
   * The widget will be added to the pending list and updated on the
   * next coordinator tick. Multiple requests for the same widget
   * are automatically coalesced.
   */
  void requestUpdate(QWidget *widget,
      const QRegion &dirtyRegion = QRegion());

  /* Combine child damage on the parent, without delaying alarms until
   * the next adaptive tick. Requires a non-opaque child. Pass urgent=true
   * for alarms or disconnects so they flush within the short burst window
   * even while routine high-rate updates are paced. */
  void requestParentUpdate(QWidget *child, bool urgent = false);

  /* As requestParentUpdate(), for a child that knows which part of itself
   * changed. childRect is in the child's coordinates. */
  void requestParentUpdateRect(QWidget *child, const QRect &childRect,
      bool urgent = false);

  /**
   * @brief Repaint for a display reached over a network.
   *
   * Without shared memory (ssh -X, a remote DISPLAY) Qt sends every
   * repainted pixel to the X server as an image. Merging a burst of child
   * updates into one bounding rectangle, which is the cheapest choice
   * locally, then sends the unchanged pixels between the children too.
   * In this mode the coordinator keeps each child's rectangle, and paces
   * a parent's routine repaints by how many pixels its last one sent.
   * Urgent updates are not paced. Off by default.
   */
  void setRemoteDisplay(bool remote);
  bool remoteDisplay() const;

  /**
   * @brief Run an action at the next tick instead of now.
   *
   * Showing or hiding a widget makes Qt repaint as soon as control returns
   * to the event loop, so data-driven visibility changes made one at a
   * time repainted a busy display after every batch of Channel Access
   * events. Deferred actions run at the tick, before the pending updates,
   * so their repaints join the tick's. A newer action replaces one still
   * pending under the same key; the key's owner must cancel it before it
   * is destroyed.
   */
  void deferAction(const void *key, std::function<void()> action);

  /**
   * @brief Drop the action pending under a key, if any.
   */
  void cancelAction(const void *key);

  /**
   * @brief Set the update interval in milliseconds.
   * Default is 100ms (10Hz). Minimum is 100ms (10Hz).
   */
  void setUpdateInterval(int intervalMs);

  /**
   * @brief Get the current update interval in milliseconds.
   */
  int updateInterval() const;

  /**
   * @brief Check if adaptive throttling has increased the interval.
   * @return true if the current interval is higher than the base interval.
   */
  bool isThrottled() const;

  /**
   * @brief Reset adaptive throttling to the base interval.
   */
  void resetThrottling();

private:
  UpdateCoordinator();
  ~UpdateCoordinator();

  UpdateCoordinator(const UpdateCoordinator &) = delete;
  UpdateCoordinator &operator=(const UpdateCoordinator &) = delete;

  void processPendingUpdates();
  void flushPendingParents();
  void scheduleParentFlush();
  void queueParentUpdate(QWidget *child, const QRect *childRect,
      bool urgent);

private:
  struct PendingUpdate
  {
    QPointer<QWidget> widget;
    QRegion dirtyRegion;
    QRect dirtyBounds;
    /* Remote display only: every child rectangle of the burst. */
    QVector<QRect> childRects;
    int childRectCompactAt = 0;
    int childUpdateCount = 0;
    bool fullUpdate = false;
    bool collapsedToBounds = false;
    bool urgent = false;
    qint64 dueMs = 0;
  };

  QTimer *timer_ = nullptr;
  QTimer *parentFlushTimer_ = nullptr;
  qint64 parentFlushDeadlineMs_ = 0;
  QHash<QWidget *, PendingUpdate> pendingWidgets_;
  QHash<QWidget *, PendingUpdate> pendingParents_;
  struct ParentFlush
  {
    qint64 flushMs = 0;
    qint64 intervalMs = 0;  // Pacing until the parent's next routine flush
  };

  QHash<QWidget *, ParentFlush> lastParentFlush_;
  bool remoteDisplay_ = false;
  QHash<const void *, std::function<void()>> pendingActions_;
  int baseIntervalMs_ = 100;     // Base interval (10Hz, as MEDM)
  int currentIntervalMs_ = 100;  // Current interval (may be increased by throttling)

  // Adaptive throttling state (similar to StripChartElement)
  QElapsedTimer elapsedTimer_;
  qint64 expectedTickTimeMs_ = 0;  // When we expect the next tick
  int lateTickCount_ = 0;          // Consecutive late ticks
  int onTimeTickCount_ = 0;        // Consecutive on-time ticks (for recovery)

  // Throttling constants
  static constexpr int kMinIntervalMs = 100;         // Minimum 100ms (10Hz max)
  static constexpr int kMaxIntervalMs = 1000;        // Maximum 1000ms (1Hz min)
  static constexpr int kLateThresholdMs = 50;        // Tick is "late" if >50ms past expected
  static constexpr int kLateCountThreshold = 5;      // Increase interval after 5 late ticks
  static constexpr int kOnTimeCountThreshold = 100;  // Decrease interval after 100 on-time ticks
  static constexpr int kIntervalIncrementMs = 50;    // Increase by 50ms each time
};
