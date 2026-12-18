#include "update_coordinator.h"

#include <algorithm>

#include <QWidget>

UpdateCoordinator &UpdateCoordinator::instance()
{
  static UpdateCoordinator instance;
  return instance;
}

UpdateCoordinator::UpdateCoordinator()
{
  timer_ = new QTimer();
  timer_->setTimerType(Qt::CoarseTimer);  // Don't need precision for batched updates
  timer_->setInterval(currentIntervalMs_);
  QObject::connect(timer_, &QTimer::timeout, [this]() {
    processPendingUpdates();
  });
  elapsedTimer_.start();
  timer_->start();
}

UpdateCoordinator::~UpdateCoordinator()
{
  if (timer_) {
    timer_->stop();
    delete timer_;
  }
}

void UpdateCoordinator::requestUpdate(QWidget *widget,
    const QRegion &dirtyRegion)
{
  if (!widget) {
    return;
  }

  auto pending = pendingWidgets_.find(widget);
  /* A new widget can reuse a destroyed widget's address before the tick. */
  if (pending == pendingWidgets_.end() || !pending->widget) {
    PendingUpdate update;
    update.widget = widget;
    update.dirtyRegion = dirtyRegion;
    update.fullUpdate = dirtyRegion.isEmpty();
    pendingWidgets_.insert(widget, update);
    return;
  }

  if (dirtyRegion.isEmpty()) {
    pending->dirtyRegion = QRegion();
    pending->fullUpdate = true;
  } else if (!pending->fullUpdate) {
    pending->dirtyRegion |= dirtyRegion;
  }
}

/* Each dirty child otherwise makes Qt walk the siblings above it. On a
 * dense display that can dominate a frame. Mark the common parent once
 * per burst so Qt composites all layers in order, including overlays. */
void UpdateCoordinator::requestParentUpdate(QWidget *child)
{
  QWidget *parent = child->parentWidget();
  if (!parent || child->isWindow() || child->autoFillBackground()
      || child->testAttribute(Qt::WA_OpaquePaintEvent)) {
    child->update();
    return;
  }
  if (!child->isVisible()) {
    return;
  }
  if (pendingParents_.isEmpty()) {
    /* Allow one CA drain budget for adjacent updates to arrive. */
    constexpr int burstIntervalMs = 8;
    QTimer::singleShot(burstIntervalMs, timer_, [this]() {
      QHash<QWidget *, PendingUpdate> updates;
      updates.swap(pendingParents_);
      for (const auto &pending : updates) {
        if (pending.widget) {
          pending.widget->update(pending.dirtyRegion);
        }
      }
    });
  }
  auto &pending = pendingParents_[parent];
  if (!pending.widget) {
    pending.widget = parent;
    pending.dirtyRegion = QRegion();
  }
  pending.dirtyRegion |= child->geometry();
  /* Bound the cost of region unions on screens with thousands of PVs. */
  constexpr int maxRectangles = 128;
  if (pending.dirtyRegion.rectCount() > maxRectangles) {
    pending.dirtyRegion = pending.dirtyRegion.boundingRect();
  }
}

void UpdateCoordinator::deferAction(const void *key,
    std::function<void()> action)
{
  if (!key || !action) {
    return;
  }
  pendingActions_.insert(key, std::move(action));
}

void UpdateCoordinator::cancelAction(const void *key)
{
  pendingActions_.remove(key);
}

void UpdateCoordinator::setUpdateInterval(int intervalMs)
{
  if (intervalMs < kMinIntervalMs) {
    intervalMs = kMinIntervalMs;
  }
  baseIntervalMs_ = intervalMs;
  // Reset current interval to base when user changes setting
  currentIntervalMs_ = intervalMs;
  lateTickCount_ = 0;
  if (timer_) {
    timer_->setInterval(currentIntervalMs_);
  }
}

int UpdateCoordinator::updateInterval() const
{
  return currentIntervalMs_;
}

bool UpdateCoordinator::isThrottled() const
{
  return currentIntervalMs_ > baseIntervalMs_;
}

void UpdateCoordinator::resetThrottling()
{
  currentIntervalMs_ = baseIntervalMs_;
  lateTickCount_ = 0;
  onTimeTickCount_ = 0;
  if (timer_) {
    timer_->setInterval(currentIntervalMs_);
  }
}

void UpdateCoordinator::processPendingUpdates()
{
  const qint64 nowMs = elapsedTimer_.elapsed();

  // Track late ticks for adaptive throttling
  // This helps smooth performance over slow/variable network connections
  if (expectedTickTimeMs_ > 0) {
    const qint64 deltaMs = nowMs - expectedTickTimeMs_;
    if (deltaMs > kLateThresholdMs) {
      ++lateTickCount_;
      onTimeTickCount_ = 0;  // Reset on-time counter when late
      if (lateTickCount_ > kLateCountThreshold) {
        // Increase interval to reduce load
        currentIntervalMs_ += kIntervalIncrementMs;
        if (currentIntervalMs_ > kMaxIntervalMs) {
          /* Stay at the slowest rate while the load lasts. Snapping back
           * to the base rate here would repaint at full speed again just
           * when the display is most overloaded. */
          currentIntervalMs_ = std::max(baseIntervalMs_, kMaxIntervalMs);
        }
        lateTickCount_ = 0;
        if (timer_) {
          timer_->setInterval(currentIntervalMs_);
        }
      }
    } else {
      // Tick was on time - track consecutive on-time ticks
      lateTickCount_ = 0;
      if (currentIntervalMs_ > baseIntervalMs_) {
        ++onTimeTickCount_;
        if (onTimeTickCount_ >= kOnTimeCountThreshold) {
          // Network has been stable for a while, try speeding up
          currentIntervalMs_ -= kIntervalIncrementMs / 2;
          if (currentIntervalMs_ < baseIntervalMs_) {
            currentIntervalMs_ = baseIntervalMs_;
          }
          onTimeTickCount_ = 0;
          if (timer_) {
            timer_->setInterval(currentIntervalMs_);
          }
        }
      } else {
        onTimeTickCount_ = 0;
      }
    }
  }
  expectedTickTimeMs_ = nowMs + currentIntervalMs_;

  /* Run a private copy: an action deferring another leaves it for the
   * next tick. */
  if (!pendingActions_.isEmpty()) {
    QHash<const void *, std::function<void()>> actions;
    actions.swap(pendingActions_);
    for (auto it = actions.begin(); it != actions.end(); ++it) {
      it.value()();
    }
  }

  if (pendingWidgets_.isEmpty()) {
    return;
  }

  // Copy and clear the list to avoid issues if widgets request updates
  // during their paint events
  QHash<QWidget *, PendingUpdate> widgetsToUpdate;
  widgetsToUpdate.swap(pendingWidgets_);

  for (auto it = widgetsToUpdate.constBegin();
       it != widgetsToUpdate.constEnd(); ++it) {
    const PendingUpdate &pending = it.value();
    if (QWidget *widget = pending.widget.data()) {
      if (pending.fullUpdate || pending.dirtyRegion.isEmpty()) {
        widget->update();
      } else {
        widget->update(pending.dirtyRegion);
      }
    }
  }
}
