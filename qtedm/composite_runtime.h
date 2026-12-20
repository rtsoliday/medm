#pragma once

#include <array>

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>

#include "channel_subscription.h"
#include "monitor_read_access.h"

class CompositeElement;

class DisplayWindow;

class CompositeRuntime : public QObject
{
  friend class DisplayWindow;
public:
  explicit CompositeRuntime(CompositeElement *element);
  ~CompositeRuntime() override;

  void start();
  void stop();

private:
  /* Channel state tracked per subscription */
  struct ChannelState
  {
    QString name;
    SubscriptionHandle subscription;
    bool connected = false;
    bool hasValue = false;
    double value = 0.0;
    short severity = 0;
  };

  void resetState();
  void initializeChannels();
  void cleanupChannels();
  void handleChannelConnection(int index, bool connected);
  void handleChannelValue(int index, const SharedChannelData &data);
  void evaluateVisibility();
  bool evaluateCalcExpression(double &result) const;
  void applyRuntimeVisibility(bool visible);

  QPointer<CompositeElement> element_;
  std::array<ChannelState, 5> channels_{};
  QByteArray calcPostfix_;
  bool calcValid_ = false;
  bool started_ = false;
  MonitorReadAccess readAccess_;
  /* Set while a value is evaluated; see applyRuntimeVisibility(). */
  bool deferVisibility_ = false;
  /* The visibility last requested, applied or pending: -1 when unknown. */
  int requestedVisible_ = -1;
};
