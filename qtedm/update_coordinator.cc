#include "update_coordinator.h"

#include <algorithm>

#include <QWidget>

namespace {

/* Routine repaints of one parent are paced at 10 Hz, as MEDM. */
constexpr qint64 kParentIntervalMs = 100;
/* On a remote display a repaint costs in proportion to its pixels, so a
 * parent that repaints many is paced to about this many per second, and
 * never slower than 2 Hz. A full 2560x1440 display of changing text then
 * repaints about three times a second. */
constexpr qint64 kRemotePixelsPerSecond = 10000000;
constexpr qint64 kRemoteMaxParentIntervalMs = 500;

/* Unite many rectangles pairwise. Adding them to one growing region
 * copies it for every rectangle. */
QRegion regionFromRects(const QVector<QRect> &rects)
{
  QVector<QRegion> parts;
  parts.reserve(rects.size());
  for (const QRect &rect : rects) {
    parts.append(QRegion(rect));
  }
  while (parts.size() > 1) {
    QVector<QRegion> merged;
    merged.reserve((parts.size() + 1) / 2);
    for (int i = 0; i + 1 < parts.size(); i += 2) {
      merged.append(parts.at(i).united(parts.at(i + 1)));
    }
    if (parts.size() % 2) {
      merged.append(parts.last());
    }
    parts.swap(merged);
  }
  return parts.isEmpty() ? QRegion() : parts.first();
}

qint64 regionPixelCount(const QRegion &region)
{
  qint64 pixels = 0;
  for (const QRect &rect : region) {
    pixels += static_cast<qint64>(rect.width()) * rect.height();
  }
  return pixels;
}

qint64 remoteParentIntervalMs(qint64 pixels)
{
  return std::clamp<qint64>(pixels * 1000 / kRemotePixelsPerSecond,
      kParentIntervalMs, kRemoteMaxParentIntervalMs);
}

} // namespace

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
 * burst window. On a remote display (setRemoteDisplay) the child rectangles
 * are kept apart and large repaints are paced more slowly. */
void UpdateCoordinator::requestParentUpdate(QWidget *child, bool urgent)
{
  queueParentUpdate(child, nullptr, urgent);
}

void UpdateCoordinator::requestParentUpdateRect(QWidget *child,
    const QRect &childRect, bool urgent)
{
  queueParentUpdate(child, &childRect, urgent);
}

void UpdateCoordinator::setRemoteDisplay(bool remote)
{
  remoteDisplay_ = remote;
}

bool UpdateCoordinator::remoteDisplay() const
{
  return remoteDisplay_;
}

void UpdateCoordinator::queueParentUpdate(QWidget *child,
    const QRect *childRect, bool urgent)
{
  if (!child) {
    return;
  }
  QWidget *parent = child->parentWidget();
  if (!parent || child->isWindow() || child->autoFillBackground()
      || child->testAttribute(Qt::WA_OpaquePaintEvent)) {
    if (childRect) {
      child->update(*childRect);
    } else {
      child->update();
    }
    return;
  }
  if (!child->isVisible()) {
    return;
  }

  /* Walk through transparent non-window containers (such as CompositeElement)
   * so all children across composites merge into a single ancestor repaint. */
  QRect rect = child->geometry();
  if (childRect) {
    rect = childRect->translated(child->pos()).intersected(rect);
    if (rect.isEmpty()) {
      return;
    }
  }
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
  const qint64 nowMs = elapsedTimer_.elapsed();
  qint64 dueMs = nowMs + kUrgentBurstMs;
  if (!urgent) {
    const auto last = lastParentFlush_.constFind(parent);
    if (last != lastParentFlush_.constEnd()
        && (nowMs - last->flushMs) < last->intervalMs) {
      dueMs = std::max(dueMs, last->flushMs + last->intervalMs);
    }
  }

  auto &pending = pendingParents_[parent];
  if (!pending.widget) {
    pending.widget = parent;
    pending.dirtyRegion = QRegion();
    pending.dirtyBounds = QRect();
    pending.childRects.clear();
    pending.childRectCompactAt = 0;
    pending.childUpdateCount = 0;
    pending.collapsedToBounds = false;
    pending.urgent = urgent;
    pending.dueMs = dueMs;
  } else {
    pending.urgent = pending.urgent || urgent;
    pending.dueMs = std::min(pending.dueMs, dueMs);
  }
  ++pending.childUpdateCount;
  if (remoteDisplay_) {
    /* Keep every rectangle: the pixels between them would be sent too.
     * A child that updates faster than the parent flushes repeats its
     * rectangle, so fold the list into its region when it grows long. */
    constexpr int kCompactAt = 4096;
    if (pending.childRects.isEmpty() || pending.childRects.last() != rect) {
      pending.childRects.append(rect);
    }
    if (pending.childRects.size()
        > std::max(kCompactAt, pending.childRectCompactAt)) {
      const QRegion region = regionFromRects(pending.childRects);
      pending.childRects.clear();
      for (const QRect &part : region) {
        pending.childRects.append(part);
      }
      pending.childRectCompactAt = 2 * pending.childRects.size();
    }
  } else if (pending.collapsedToBounds) {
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
      lastParentFlush_.remove(it.key());
      it = pendingParents_.erase(it);
    } else if (it.value().dueMs <= nowMs + kSlackMs) {
      dueNow.insert(it.key(), it.value());
      it = pendingParents_.erase(it);
    } else {
      ++it;
    }
  }
  /* Prune expired parent flush timestamps so closed displays never
   * accumulate. One is of no use once its pacing interval has passed. */
  for (auto it = lastParentFlush_.begin(); it != lastParentFlush_.end(); ) {
    if ((nowMs - it->flushMs) > 2 * it->intervalMs) {
      it = lastParentFlush_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = dueNow.constBegin(); it != dueNow.constEnd(); ++it) {
    if (QWidget *parent = it.value().widget.data()) {
      ParentFlush flush;
      flush.flushMs = nowMs;
      flush.intervalMs = kParentIntervalMs;
      if (!it.value().childRects.isEmpty()) {
        QRegion region = regionFromRects(it.value().childRects);
        /* Damage queued before the mode was switched on. */
        if (it.value().collapsedToBounds) {
          region |= it.value().dirtyBounds;
        } else {
          region |= it.value().dirtyRegion;
        }
        flush.intervalMs = remoteParentIntervalMs(regionPixelCount(region));
        lastParentFlush_.insert(it.key(), flush);
        parent->update(region);
        continue;
      }
      lastParentFlush_.insert(it.key(), flush);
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
