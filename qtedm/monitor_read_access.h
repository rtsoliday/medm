#pragma once

#include <QEvent>
#include <QPainter>
#include <QPointer>
#include <QWidget>

#include <memory>

#include "channel_subscription.h"

/* MEDM paints the complete object black when a connected channel loses
 * read access. Intercept painting only during denial so every monitor
 * (including transparent graphics) uses the same indication. A grant
 * alone cannot expose an old value. Each input must deliver a new sample
 * or disconnect, in which case normal disconnected painting takes over. */
class MonitorReadAccess
{
public:
  void setReadable(QWidget *element, bool canRead, int input = 0)
  {
    const unsigned bit = 1u << input;
    if (canRead) {
      if (mask_) {
        mask_->awaitingGrant &= ~bit;
      }
      return;
    }
    if (!element) {
      return;
    }
    if (!mask_) {
      mask_ = std::make_unique<Mask>(element);
    }
    mask_->inputs |= bit;
    mask_->awaitingGrant |= bit;
  }

  bool acceptSample(const SharedChannelData &data, int input = 0)
  {
    if (!mask_ || !(mask_->inputs & (1u << input))) {
      return true;
    }
    /* Providers can send metadata or an in-flight sample during denial. */
    if ((mask_->awaitingGrant & (1u << input)) || !data.canRead
        || !data.hasValue) {
      return false;
    }
    clear(input);
    return true;
  }

  void clear(int input = 0)
  {
    if (!mask_) {
      return;
    }
    mask_->inputs &= ~(1u << input);
    mask_->awaitingGrant &= ~(1u << input);
    if (!mask_->inputs) {
      reset();
    }
  }

  void reset() { mask_.reset(); }
  bool denied() const { return bool(mask_); }

private:
  struct Mask : QObject
  {
    explicit Mask(QWidget *widget) : element(widget)
    {
      element->installEventFilter(this);
      element->update();
    }

    ~Mask() override
    {
      if (element) {
        element->removeEventFilter(this);
        element->update();
      }
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
      if (event->type() != QEvent::Paint || watched != element) {
        return false;
      }
      QPainter painter(element);
      painter.fillRect(element->rect(), Qt::black);
      return true;
    }

    QPointer<QWidget> element;
    unsigned inputs = 0;
    unsigned awaitingGrant = 0;
  };

  std::unique_ptr<Mask> mask_;
};
