#include <QtTest/QtTest>

#include <cmath>
#include <limits>

#include <QApplication>
#include <QImage>
#include <QStringList>

#include "bar_monitor_element.h"
#include "bar_monitor_runtime.h"
#include "led_monitor_element.h"
#include "led_monitor_runtime.h"
#include "meter_element.h"
#include "meter_runtime.h"
#include "scale_monitor_element.h"
#include "scale_monitor_runtime.h"
#include "slider_element.h"
#include "slider_runtime.h"
#include "soft_pv_registry.h"
#include "strip_chart_element.h"
#include "thermometer_element.h"
#include "thermometer_runtime.h"
#include "wheel_switch_element.h"
#include "wheel_switch_runtime.h"

/* What a monitor shows must follow its channel. Two things used to leave
 * the last good reading on screen: a change smaller than 1e-12, which is
 * most of the range of an ion chamber current, and a reading of NaN. */

namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();

PvLimits defaultLimits(double low, double high, int precision)
{
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = low;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = high;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = precision;
  return limits;
}

QImage render(QWidget &widget)
{
  QCoreApplication::sendPostedEvents();
  QCoreApplication::processEvents();
  QImage image(widget.size(), QImage::Format_RGB32);
  image.fill(Qt::white);
  widget.render(&image);
  return image;
}

/* Counts the times a widget is painted. */
class PaintCounter : public QObject
{
public:
  int paints = 0;

protected:
  bool eventFilter(QObject *, QEvent *event) override
  {
    if (event->type() == QEvent::Paint) {
      ++paints;
    }
    return false;
  }
};

}  // namespace

class TestMonitorValues : public QObject
{
  Q_OBJECT

private slots:
  void cleanup();

  void barFollowsChangesSmallerThanTheOldThreshold();
  void meterFollowsChangesSmallerThanTheOldThreshold();
  void scaleFollowsChangesSmallerThanTheOldThreshold();
  void thermometerFollowsChangesSmallerThanTheOldThreshold();
  void sliderFollowsChangesSmallerThanTheOldThreshold();
  void ledFollowsValuesTheFuzzyComparisonCalledEqual();

  void barDropsItsValueWhenTheChannelReadsNaN();
  void meterDropsItsValueWhenTheChannelReadsNaN();
  void scaleDropsItsValueWhenTheChannelReadsNaN();
  void thermometerDropsItsValueWhenTheChannelReadsNaN();
  void ledDropsItsValueWhenTheChannelReadsNaN();
  void sliderDropsItsValueWhenTheChannelReadsNaN();
  void wheelSwitchDropsItsValueWhenTheChannelReadsNaN();
  void infinityIsTreatedAsNoValue();

  void stripChartIsNotRedrawnForLimitsThatHaveNotChanged();
  void wheelSwitchIsNotRedrawnForLimitsThatHaveNotChanged();

private:
  QString registerPv(const QString &suffix);
  void publish(const QString &name, double value);

  template <typename Element, typename Runtime>
  void checkSmallChanges(Element &element, const char *tag);
  template <typename Element, typename Runtime>
  void checkNaN(Element &element, const char *tag);

  QStringList registeredNames_;
};

void TestMonitorValues::cleanup()
{
  auto &soft = SoftPvRegistry::instance();
  for (const QString &name : registeredNames_) {
    soft.setConnected(name, false);
    soft.unregisterName(name, true);
  }
  registeredNames_.clear();
}

QString TestMonitorValues::registerPv(const QString &suffix)
{
  const QString name = QStringLiteral("__test:monitor_values:%1").arg(suffix);
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(name, true);
  soft.setConnected(name, true);
  registeredNames_.append(name);
  return name;
}

void TestMonitorValues::publish(const QString &name, double value)
{
  SoftPvRegistry::instance().publishValue(name, value);
  /* Values are handed to the elements on the display update tick. */
  QTest::qWait(300);
}

/* The element's range is 0 to 1e-12, so 2e-13 and 8e-13 are 20% and 80% of
 * it, yet they differ by less than the old fixed threshold of 1e-12. */
template <typename Element, typename Runtime>
void TestMonitorValues::checkSmallChanges(Element &element, const char *tag)
{
  const QString name = registerPv(QString::fromLatin1(tag)
      + QStringLiteral(":small"));
  element.setLimits(defaultLimits(0.0, 1e-12, 3));
  element.setChannel(name);
  element.setExecuteMode(true);
  Runtime runtime(&element);
  runtime.start();

  publish(name, 2e-13);
  const QImage low = render(element);
  publish(name, 8e-13);
  const QImage high = render(element);
  QVERIFY2(low != high,
      "The element did not move for a change smaller than 1e-12");

  /* And back again, to the very same picture. */
  publish(name, 2e-13);
  QVERIFY(render(element) == low);
  runtime.stop();
}

/* A reading of NaN must not leave the previous value on screen, and the
 * same value arriving again afterwards must be shown again. */
template <typename Element, typename Runtime>
void TestMonitorValues::checkNaN(Element &element, const char *tag)
{
  const QString name = registerPv(QString::fromLatin1(tag)
      + QStringLiteral(":nan"));
  element.setChannel(name);
  element.setExecuteMode(true);
  Runtime runtime(&element);
  runtime.start();

  publish(name, 7.0);
  const QImage withValue = render(element);
  publish(name, 2.0);
  const QImage withOtherValue = render(element);
  QVERIFY2(withValue != withOtherValue,
      "The element does not show its value at all, so the test proves "
      "nothing");

  publish(name, 7.0);
  QVERIFY(render(element) == withValue);
  publish(name, kNaN);
  const QImage withNaN = render(element);
  QVERIFY2(withNaN != withValue,
      "The element still shows the last good value for a NaN reading");
  QVERIFY2(withNaN != withOtherValue,
      "The element shows a value for a NaN reading");

  /* More NaN changes nothing. */
  publish(name, kNaN);
  QVERIFY(render(element) == withNaN);

  /* The value from before the NaN is new again. */
  publish(name, 7.0);
  QVERIFY2(render(element) == withValue,
      "The value was not shown again after the NaN reading");
  runtime.stop();
}

void TestMonitorValues::barFollowsChangesSmallerThanTheOldThreshold()
{
  QWidget parent;
  BarMonitorElement element(&parent);
  element.resize(200, 40);
  element.setLabel(MeterLabel::kLimits);
  element.setDirection(BarDirection::kRight);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  checkSmallChanges<BarMonitorElement, BarMonitorRuntime>(element, "bar");
}

void TestMonitorValues::meterFollowsChangesSmallerThanTheOldThreshold()
{
  QWidget parent;
  MeterElement element(&parent);
  element.resize(160, 120);
  element.setLabel(MeterLabel::kLimits);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  checkSmallChanges<MeterElement, MeterRuntime>(element, "meter");
}

void TestMonitorValues::scaleFollowsChangesSmallerThanTheOldThreshold()
{
  QWidget parent;
  ScaleMonitorElement element(&parent);
  element.resize(200, 50);
  element.setLabel(MeterLabel::kLimits);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  checkSmallChanges<ScaleMonitorElement, ScaleMonitorRuntime>(element, "scale");
}

void TestMonitorValues::thermometerFollowsChangesSmallerThanTheOldThreshold()
{
  QWidget parent;
  ThermometerElement element(&parent);
  element.resize(60, 200);
  element.setForegroundColor(Qt::red);
  element.setBackgroundColor(QColor(200, 200, 200));
  checkSmallChanges<ThermometerElement, ThermometerRuntime>(element, "thermometer");
}

void TestMonitorValues::sliderFollowsChangesSmallerThanTheOldThreshold()
{
  QWidget parent;
  SliderElement element(&parent);
  element.resize(240, 50);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  checkSmallChanges<SliderElement, SliderRuntime>(element, "slider");
}

void TestMonitorValues::ledFollowsValuesTheFuzzyComparisonCalledEqual()
{
  /* qFuzzyCompare(a + 1.0, b + 1.0) calls any two small values equal, so
   * the LED kept the first of them. */
  QWidget parent;
  LedMonitorElement element(&parent);
  element.resize(40, 40);
  element.setColorMode(TextColorMode::kDiscrete);
  element.setStateCount(2);
  element.setStateColor(0, Qt::red);
  element.setStateColor(1, Qt::green);
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);

  /* State 0, then state 1, one part in 1e13 apart. */
  element.setRuntimeValue(1.0 - 1e-13);
  const QImage stateZero = render(element);
  element.setRuntimeValue(1.0);
  const QImage stateOne = render(element);
  QVERIFY2(stateZero != stateOne,
      "The LED kept the color of the earlier, nearly equal value");
}

void TestMonitorValues::barDropsItsValueWhenTheChannelReadsNaN()
{
  QWidget parent;
  BarMonitorElement element(&parent);
  element.resize(200, 40);
  element.setLabel(MeterLabel::kLimits);
  element.setDirection(BarDirection::kRight);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  element.setLimits(defaultLimits(0.0, 10.0, 1));
  checkNaN<BarMonitorElement, BarMonitorRuntime>(element, "bar");
}

void TestMonitorValues::meterDropsItsValueWhenTheChannelReadsNaN()
{
  QWidget parent;
  MeterElement element(&parent);
  element.resize(160, 120);
  element.setLabel(MeterLabel::kLimits);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  element.setLimits(defaultLimits(0.0, 10.0, 1));
  checkNaN<MeterElement, MeterRuntime>(element, "meter");
}

void TestMonitorValues::scaleDropsItsValueWhenTheChannelReadsNaN()
{
  QWidget parent;
  ScaleMonitorElement element(&parent);
  element.resize(200, 50);
  element.setLabel(MeterLabel::kLimits);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  element.setLimits(defaultLimits(0.0, 10.0, 1));
  checkNaN<ScaleMonitorElement, ScaleMonitorRuntime>(element, "scale");
}

void TestMonitorValues::thermometerDropsItsValueWhenTheChannelReadsNaN()
{
  QWidget parent;
  ThermometerElement element(&parent);
  element.resize(60, 200);
  element.setForegroundColor(Qt::red);
  element.setBackgroundColor(QColor(200, 200, 200));
  element.setLimits(defaultLimits(0.0, 10.0, 1));
  checkNaN<ThermometerElement, ThermometerRuntime>(element, "thermometer");
}

void TestMonitorValues::ledDropsItsValueWhenTheChannelReadsNaN()
{
  QWidget parent;
  LedMonitorElement element(&parent);
  element.resize(40, 40);
  element.setColorMode(TextColorMode::kDiscrete);
  element.setStateCount(8);
  for (int index = 0; index < 8; ++index) {
    element.setStateColor(index, QColor(30 * index, 255 - 30 * index, 90));
  }
  element.setUndefinedColor(Qt::white);
  checkNaN<LedMonitorElement, LedMonitorRuntime>(element, "led");
}

void TestMonitorValues::sliderDropsItsValueWhenTheChannelReadsNaN()
{
  QWidget parent;
  SliderElement element(&parent);
  element.resize(240, 50);
  element.setLabel(MeterLabel::kLimits);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  element.setLimits(defaultLimits(0.0, 10.0, 1));
  checkNaN<SliderElement, SliderRuntime>(element, "slider");
}

void TestMonitorValues::wheelSwitchDropsItsValueWhenTheChannelReadsNaN()
{
  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(160, 50);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  element.setLimits(defaultLimits(0.0, 10.0, 1));
  checkNaN<WheelSwitchElement, WheelSwitchRuntime>(element, "wheel");
}

void TestMonitorValues::infinityIsTreatedAsNoValue()
{
  QWidget parent;
  BarMonitorElement element(&parent);
  element.resize(200, 40);
  element.setLabel(MeterLabel::kLimits);
  element.setDirection(BarDirection::kRight);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  element.setLimits(defaultLimits(0.0, 10.0, 1));
  const QString name = registerPv(QStringLiteral("bar:infinity"));
  element.setChannel(name);
  element.setExecuteMode(true);
  BarMonitorRuntime runtime(&element);
  runtime.start();

  publish(name, kNaN);
  const QImage withNaN = render(element);
  publish(name, 7.0);
  const QImage withValue = render(element);
  QVERIFY(withValue != withNaN);
  publish(name, std::numeric_limits<double>::infinity());
  QVERIFY(render(element) == withNaN);
  runtime.stop();
}

/* Every value a channel sends carries its limits again. The strip chart
 * took each as new limits, discarded its drawn axes and pens, and redrew
 * the whole chart: once for every value of every pen. Thirty-two charts
 * at 10 Hz cost 29% of a core that way, and 5% without it. */
void TestMonitorValues::stripChartIsNotRedrawnForLimitsThatHaveNotChanged()
{
  StripChartElement chart;
  chart.resize(300, 200);
  chart.setChannel(0, QStringLiteral("limits:test"));
  chart.setExecuteMode(true);
  chart.setRuntimeConnected(0, true);
  chart.setRuntimeReadAccessKnown(0, true);
  chart.setRuntimeReadAccess(0, true);
  chart.setRuntimeLimits(0, 0.0, 1000.0);
  chart.show();
  QVERIFY(QTest::qWaitForWindowExposed(&chart));
  QTest::qWait(50);

  PaintCounter counter;
  chart.installEventFilter(&counter);
  for (int i = 0; i < 200; ++i) {
    chart.setRuntimeLimits(0, 0.0, 1000.0);
  }
  QTest::qWait(100);
  QCOMPARE(counter.paints, 0);

  /* Limits that do change are still applied and drawn. */
  chart.setRuntimeLimits(0, 0.0, 2000.0);
  QTRY_VERIFY(counter.paints > 0);
  QCOMPARE(chart.penDisplayHighValue(0, PvLimitSource::kChannel), 2000.0);
}

void TestMonitorValues::wheelSwitchIsNotRedrawnForLimitsThatHaveNotChanged()
{
  WheelSwitchElement wheel;
  wheel.resize(160, 40);
  wheel.setExecuteMode(true);
  wheel.setRuntimeLimits(-5.0, 5.0);
  wheel.show();
  QVERIFY(QTest::qWaitForWindowExposed(&wheel));
  QTest::qWait(50);

  PaintCounter counter;
  wheel.installEventFilter(&counter);
  for (int i = 0; i < 200; ++i) {
    wheel.setRuntimeLimits(-5.0, 5.0);
  }
  QTest::qWait(100);
  QCOMPARE(counter.paints, 0);

  wheel.setRuntimeLimits(-5.0, 50.0);
  QTRY_VERIFY(counter.paints > 0);
}

QTEST_MAIN(TestMonitorValues)

#include "test_monitor_values.moc"
