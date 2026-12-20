#pragma once

#include <QObject>
#include <QPointer>
#include <QMetaObject>
#include <QByteArray>
#include <QString>

#include <array>
#include <type_traits>
#include <utility>

#include "channel_subscription.h"
#include "monitor_read_access.h"
#include "element_runtime_traits.h"
#include "runtime_utils.h"

class DisplayWindow;

/* Base class template for single-channel monitor runtimes (Meter, Bar, Scale).
 *
 * Now uses PvChannelManager for connection sharing. These monitors
 * all use DBR_TIME_DOUBLE with element count 1, so monitors of the same
 * PV will share a single channel per protocol. */
template <typename ElementType>
class SingleChannelMonitorRuntimeBase : public QObject
{
  friend class DisplayWindow;

public:
  explicit SingleChannelMonitorRuntimeBase(ElementType *element);
  virtual ~SingleChannelMonitorRuntimeBase();

  void start();
  void stop();

protected:
  void resetRuntimeState();
  void handleChannelConnection(bool connected, const SharedChannelData &data);
  void handleChannelData(const SharedChannelData &data);
  bool hasConfiguredVisibilityChannels() const;
  bool allVisibilityChannelsConnected() const;
  bool evaluateVisibility();
  /* A change caused by a value (FROMVALUE) waits for the repaint tick,
   * as in GraphicElementRuntimeBase::applyRuntimeVisibility(). */
  void updateRuntimeVisibility(bool fromValue = false);

  template <typename Func>
  void invokeOnElement(Func &&func);

  QPointer<ElementType> element_;
  QString channelName_;
  SubscriptionHandle subscription_;
  bool started_ = false;
  MonitorReadAccess readAccess_;
  bool connected_ = false;
  double lastValue_ = 0.0;
  bool hasLastValue_ = false;
  short lastSeverity_ = 3;
  bool hasControlInfo_ = false;
  bool initialUpdateTracked_ = false;
  /* The visibility last requested, applied or pending: -1 when unknown. */
  int requestedVisible_ = -1;

  struct VisibilityChannelRuntime
  {
    int index = 0;
    QString name;
    SubscriptionHandle subscription;
    bool connected = false;
    bool hasValue = false;
    double value = 0.0;
  };

  std::array<VisibilityChannelRuntime, 5> visibilityChannels_{};
  QByteArray visibilityCalcPostfix_;
  bool visibilityCalcValid_ = false;
};

template <typename ElementType>
template <typename Func>
inline void SingleChannelMonitorRuntimeBase<ElementType>::invokeOnElement(Func &&func)
{
  RuntimeUtils::invokeOnObject(element_, std::forward<Func>(func));
}
