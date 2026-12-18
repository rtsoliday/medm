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
  parentFlushTimer_ = new QTimer();
  parentFlushTimer_->setSingleShot(true);
  QObject::connect(parentFlushTimer_, &QTimer::timeout, [this]() {
    flushPendingParents();
  });
  elapsedTimer_.start();
  timer_->start();
}

UpdateCoordinator::~UpdateCoordinator()
{
  if (parentFlushTimer_) {
    parentFlushTimer_->stop();
    delete parentFlushTimer_;
  }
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
 * dense display that can dominate a frame. Mark the common opaque ancestor
 * once per burst so Qt composites all layers in order, including overlays.
 * Routine high-rate updates on the same parent are paced at 10 Hz (100 ms,
 * matching MEDM) while urgent alarm/disconnect updates flush within the 8 ms
 * burst window. */
void UpdateCoordinator::requestParentUpdate(QWidget *child, bool urgent)
{
  if (!child) {
    return;
  }
  QWidget *parent = child->parentWidget();
  if (!parent || child->isWindow() || child->autoFillBackground()
      || child->testAttribute(Qt::WA_OpaquePaintEvent)) {
    child->update();
    return;
  }
  if (!child->isVisible()) {
    return;
  }

  /* Walk through transparent non-window containers (such as CompositeElement)
   * so all children across composites merge into a single ancestor repaint. */
  QRect rect = child->geometry();
  while (parent->parentWidget() && !parent->isWindow()
      && !parent->autoFillBackground()
      && !parent->testAttribute(Qt::WA_OpaquePaintEvent)) {
    rect = rect.intersected(parent->rect());
    if (rect.isEmpty()) {
      return;
    }
    rect.translate(parent->pos());
    parent = parent->parentWidget();
  }

  constexpr qint64 kUrgentBurstMs = 8;
  constexpr qint64 kDenseParentIntervalMs = 100;
  const qint64 nowMs = elapsedTimer_.elapsed();
  const qint64 lastFlushMs = lastParentFlushMs_.value(parent, -kDenseParentIntervalMs);
  qint64 dueMs = nowMs + kUrgentBurstMs;
  if (!urgent && (nowMs - lastFlushMs) < kDenseParentIntervalMs) {
    dueMs = std::max(dueMs, lastFlushMs + kDenseParentIntervalMs);
  }

  auto &pending = pendingParents_[parent];
  if (!pending.widget) {
    pending.widget = parent;
    pending.dirtyRegion = QRegion();
    pending.dirtyBounds = QRect();
    pending.childUpdateCount = 0;
    pending.collapsedToBounds = false;
    pending.urgent = urgent;
    pending.dueMs = dueMs;
  } else {
    pending.urgent = pending.urgent || urgent;
    pending.dueMs = std::min(pending.dueMs, dueMs);
  }
  ++pending.childUpdateCount;
  if (pending.collapsedToBounds) {
    pending.dirtyBounds |= rect;
  } else {
    /* On dense contiguous grids QRegion merges adjacent rects into 1-2 bands
     * so rectCount() stays small while operator|= still reallocates on every
     * child. Collapse to a bounding rect once a burst exceeds 64 children. */
    constexpr int maxChildUnions = 64;
    if (pending.childUpdateCount > maxChildUnions) {
      pending.dirtyBounds = pending.dirtyRegion.boundingRect() | rect;
      pending.dirtyRegion = QRegion();
      pending.collapsedToBounds = true;
    } else {
      pending.dirtyRegion |= rect;
      if (pending.dirtyRegion.rectCount() > maxChildUnions) {
        pending.dirtyBounds = pending.dirtyRegion.boundingRect();
        pending.dirtyRegion = QRegion();
        pending.collapsedToBounds = true;
      }
    }
  }
  if (!parentFlushTimer_->isActive() || pending.dueMs < parentFlushDeadlineMs_) {
    scheduleParentFlush();
  }
}

void UpdateCoordinator::scheduleParentFlush()
{
  if (!parentFlushTimer_ || pendingParents_.isEmpty()) {
    return;
  }
  qint64 earliestDueMs = -1;
  for (auto it = pendingParents_.constBegin(); it != pendingParents_.constEnd(); ++it) {
    const qint64 due = it.value().dueMs;
    if (earliestDueMs < 0 || due < earliestDueMs) {
      earliestDueMs = due;
    }
  }
  if (earliestDueMs < 0) {
    return;
  }
  if (parentFlushTimer_->isActive() && parentFlushDeadlineMs_ <= earliestDueMs) {
    return;
  }
  const qint64 nowMs = elapsedTimer_.elapsed();
  const int delayMs = static_cast<int>(std::max<qint64>(0, earliestDueMs - nowMs));
  parentFlushDeadlineMs_ = earliestDueMs;
  parentFlushTimer_->start(delayMs);
}

void UpdateCoordinator::flushPendingParents()
{
  parentFlushDeadlineMs_ = 0;
  if (pendingParents_.isEmpty()) {
    return;
  }
  const qint64 nowMs = elapsedTimer_.elapsed();
  constexpr qint64 kSlackMs = 2;
  QHash<QWidget *, PendingUpdate> dueNow;
  for (auto it = pendingParents_.begin(); it != pendingParents_.end(); ) {
    if (!it.value().widget) {
      lastParentFlushMs_.remove(it.key());
      it = pendingParents_.erase(it);
    } else if (it.value().dueMs <= nowMs + kSlackMs) {
      dueNow.insert(it.key(), it.value());
      it = pendingParents_.erase(it);
    } else {
      ++it;
    }
  }
  /* Prune expired parent flush timestamps so closed displays never accumulate. */
  constexpr qint64 kExpireMs = 200;
  for (auto it = lastParentFlushMs_.begin(); it != lastParentFlushMs_.end(); ) {
    if ((nowMs - it.value()) > kExpireMs) {
      it = lastParentFlushMs_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = dueNow.constBegin(); it != dueNow.constEnd(); ++it) {
    if (QWidget *parent = it.value().widget.data()) {
      lastParentFlushMs_.insert(it.key(), nowMs);
      if (it.value().collapsedToBounds) {
        parent->update(it.value().dirtyBounds);
      } else {
        parent->update(it.value().dirtyRegion);
      }
    }
  }
  if (!pendingParents_.isEmpty()) {
    scheduleParentFlush();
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
