#include <QtTest/QtTest>

#include <memory>
#include <optional>
#include <vector>

#include <QElapsedTimer>
#include <QPaintEvent>
#include <QPointer>
#include <QRegion>
#include <QWidget>

#include "update_coordinator.h"
#include "strip_chart_element.h"

class PaintProbe : public QWidget
{
public:
  int paintCount = 0;
  QRegion paintedRegion;

protected:
  void paintEvent(QPaintEvent *event) override
  {
    ++paintCount;
    paintedRegion |= event->region();
  }
};

class TestUpdateCoordinator : public QObject
{
  Q_OBJECT

private slots:
  void initTestCase();
  void mergesRegionsAndDeduplicatesWidgets();
  void mergesChildUpdatesAndRepaintsOverlays();
  void mergesTransparentCompositeAncestors();
  void urgentParentUpdateShortensPacedInterval();
  void collapsesLargeContiguousChildBursts();
  void remoteDisplayKeepsChildRectsApart();
  void remoteDisplayRepaintsOnlyRequestedChildRect();
  void remoteDisplayPacesLargeRepaints();
  void ignoresDestroyedQueuedWidget();
  void replacementAtSameAddressGetsUpdate();
  void circularCacheWraparoundOrder();
};

void TestUpdateCoordinator::initTestCase()
{
  UpdateCoordinator::instance().setUpdateInterval(100);
}

void TestUpdateCoordinator::mergesRegionsAndDeduplicatesWidgets()
{
  PaintProbe probe;
  probe.resize(80, 60);
  probe.show();
  QCoreApplication::processEvents();
  probe.paintCount = 0;
  probe.paintedRegion = QRegion();

  const QRegion first(QRect(2, 3, 10, 11));
  const QRegion second(QRect(40, 30, 12, 13));
  UpdateCoordinator::instance().requestUpdate(&probe, first);
  UpdateCoordinator::instance().requestUpdate(&probe, second);
  UpdateCoordinator::instance().requestUpdate(&probe, first);

  QTRY_COMPARE_WITH_TIMEOUT(probe.paintCount, 1, 400);
  QVERIFY(probe.paintedRegion.intersects(first));
  QVERIFY(probe.paintedRegion.intersects(second));
}

void TestUpdateCoordinator::mergesChildUpdatesAndRepaintsOverlays()
{
  PaintProbe parent;
  parent.resize(120, 80);
  PaintProbe first, second, overlay, opaque;
  for (auto *child : {&first, &second, &overlay, &opaque}) {
    child->setParent(&parent);
  }
  first.setGeometry(5, 5, 30, 20);
  second.setGeometry(60, 30, 20, 20);
  overlay.setGeometry(20, 5, 15, 20);
  opaque.setGeometry(85, 55, 20, 20);
  opaque.setAttribute(Qt::WA_OpaquePaintEvent);
  parent.show();
  QCoreApplication::processEvents();
  for (auto *probe : {&parent, &first, &second, &overlay, &opaque}) {
    probe->paintCount = 0;
    probe->paintedRegion = QRegion();
  }

  auto &coordinator = UpdateCoordinator::instance();
  /* A closed display can still be pending when the burst ends. */
  {
    QWidget doomed;
    QWidget child(&doomed);
    doomed.show();
    coordinator.requestParentUpdate(&child);
  }
  coordinator.requestParentUpdate(&first);
  coordinator.requestParentUpdate(&second);
  coordinator.requestParentUpdate(&first);
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 400);
  QVERIFY(parent.paintedRegion.contains(first.geometry()));
  QVERIFY(parent.paintedRegion.contains(second.geometry()));
  QCOMPARE(first.paintCount, 1);
  QCOMPARE(second.paintCount, 1);
  QCOMPARE(overlay.paintCount, 1);
  QCOMPARE(opaque.paintCount, 0);

  /* Qt excludes opaque children from parent repaints. */
  coordinator.requestParentUpdate(&opaque);
  QTRY_COMPARE_WITH_TIMEOUT(opaque.paintCount, 1, 400);
}

void TestUpdateCoordinator::mergesTransparentCompositeAncestors()
{
  PaintProbe displayArea;
  displayArea.resize(160, 100);
  displayArea.setAutoFillBackground(true);
  PaintProbe compositeA;
  PaintProbe compositeB;
  compositeA.setParent(&displayArea);
  compositeB.setParent(&displayArea);
  compositeA.setGeometry(10, 10, 60, 40);
  compositeB.setGeometry(80, 30, 60, 40);

  PaintProbe childA;
  PaintProbe childB;
  childA.setParent(&compositeA);
  childB.setParent(&compositeB);
  childA.setGeometry(4, 5, 20, 12);
  childB.setGeometry(6, 8, 22, 14);

  displayArea.show();
  QCoreApplication::processEvents();
  for (auto *probe : {&displayArea, &compositeA, &compositeB, &childA,
           &childB}) {
    probe->paintCount = 0;
    probe->paintedRegion = QRegion();
  }

  auto &coordinator = UpdateCoordinator::instance();
  coordinator.requestParentUpdate(&childA);
  coordinator.requestParentUpdate(&childB);

  QTRY_COMPARE_WITH_TIMEOUT(displayArea.paintCount, 1, 400);
  QVERIFY(displayArea.paintedRegion.contains(QRect(14, 15, 20, 12)));
  QVERIFY(displayArea.paintedRegion.contains(QRect(86, 38, 22, 14)));
  QCOMPARE(childA.paintCount, 1);
  QCOMPARE(childB.paintCount, 1);
}

void TestUpdateCoordinator::urgentParentUpdateShortensPacedInterval()
{
  PaintProbe parent;
  parent.resize(100, 60);
  PaintProbe child;
  child.setParent(&parent);
  child.setGeometry(10, 10, 40, 20);
  parent.show();
  QCoreApplication::processEvents();
  parent.paintCount = 0;
  child.paintCount = 0;

  auto &coordinator = UpdateCoordinator::instance();
  /* First flush establishes lastParentFlushMs_ on this parent. */
  coordinator.requestParentUpdate(&child, false);
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 400);

  parent.paintCount = 0;
  /* A routine update immediately after is paced, then an urgent alarm/
   * disconnect update must shorten the pending deadline into the short burst. */
  QElapsedTimer timer;
  timer.start();
  coordinator.requestParentUpdate(&child, false);
  coordinator.requestParentUpdate(&child, true);
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 400);
  QVERIFY2(timer.elapsed() < 70,
      qPrintable(QStringLiteral("Urgent flush took %1 ms").arg(
          timer.elapsed())));
}

void TestUpdateCoordinator::collapsesLargeContiguousChildBursts()
{
  PaintProbe parent;
  parent.resize(200, 200);
  std::vector<std::unique_ptr<PaintProbe>> children;
  children.reserve(80);
  for (int i = 0; i < 80; ++i) {
    auto child = std::make_unique<PaintProbe>();
    child->setParent(&parent);
    child->setGeometry((i % 10) * 16, (i / 10) * 16, 16, 16);
    children.push_back(std::move(child));
  }
  parent.show();
  QCoreApplication::processEvents();
  parent.paintCount = 0;
  parent.paintedRegion = QRegion();

  auto &coordinator = UpdateCoordinator::instance();
  for (const auto &child : children) {
    coordinator.requestParentUpdate(child.get(), false);
  }
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 400);
  QVERIFY(parent.paintedRegion.contains(QRect(0, 0, 160, 128)));
}

namespace {

/* Remote-display mode is process-wide; switch it back when a test ends. */
class ScopedRemoteDisplay
{
public:
  ScopedRemoteDisplay()
  {
    UpdateCoordinator::instance().setRemoteDisplay(true);
  }
  ~ScopedRemoteDisplay()
  {
    UpdateCoordinator::instance().setRemoteDisplay(false);
  }
};

qint64 regionArea(const QRegion &region)
{
  qint64 area = 0;
  for (const QRect &rect : region) {
    area += static_cast<qint64>(rect.width()) * rect.height();
  }
  return area;
}

}  // namespace

void TestUpdateCoordinator::remoteDisplayKeepsChildRectsApart()
{
  QVERIFY(!UpdateCoordinator::instance().remoteDisplay());
  ScopedRemoteDisplay remote;
  QVERIFY(UpdateCoordinator::instance().remoteDisplay());

  /* 100 separated children: more than the 64 that collapse a local burst
   * into one bounding rectangle. */
  PaintProbe parent;
  parent.resize(400, 400);
  std::vector<std::unique_ptr<PaintProbe>> children;
  children.reserve(100);
  for (int i = 0; i < 100; ++i) {
    auto child = std::make_unique<PaintProbe>();
    child->setParent(&parent);
    child->setGeometry((i % 10) * 40, (i / 10) * 40, 16, 16);
    children.push_back(std::move(child));
  }
  parent.show();
  QCoreApplication::processEvents();
  parent.paintCount = 0;
  parent.paintedRegion = QRegion();

  auto &coordinator = UpdateCoordinator::instance();
  for (const auto &child : children) {
    coordinator.requestParentUpdate(child.get(), false);
    /* A repeat adds nothing. */
    coordinator.requestParentUpdate(child.get(), false);
  }
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 400);
  for (const auto &child : children) {
    QVERIFY(parent.paintedRegion.contains(child->geometry()));
  }
  QCOMPARE(regionArea(parent.paintedRegion), qint64(100 * 16 * 16));
  QVERIFY(!parent.paintedRegion.contains(QPoint(20, 20)));
}

void TestUpdateCoordinator::remoteDisplayRepaintsOnlyRequestedChildRect()
{
  ScopedRemoteDisplay remote;

  PaintProbe displayArea;
  displayArea.resize(160, 100);
  displayArea.setAutoFillBackground(true);
  PaintProbe composite;
  composite.setParent(&displayArea);
  composite.setGeometry(10, 10, 100, 60);
  PaintProbe child;
  child.setParent(&composite);
  child.setGeometry(20, 5, 60, 20);
  displayArea.show();
  QCoreApplication::processEvents();
  displayArea.paintCount = 0;
  displayArea.paintedRegion = QRegion();

  auto &coordinator = UpdateCoordinator::instance();
  coordinator.requestParentUpdateRect(&child, QRect(40, 0, 12, 20));
  QTRY_COMPARE_WITH_TIMEOUT(displayArea.paintCount, 1, 400);
  QCOMPARE(displayArea.paintedRegion, QRegion(QRect(70, 15, 12, 20)));

  /* A rectangle past the child's edge is cut to the child, and one wholly
   * outside it repaints nothing. */
  displayArea.paintCount = 0;
  displayArea.paintedRegion = QRegion();
  coordinator.requestParentUpdateRect(&child, QRect(200, 0, 10, 10));
  coordinator.requestParentUpdateRect(&child, QRect(50, 10, 40, 40));
  QTRY_COMPARE_WITH_TIMEOUT(displayArea.paintCount, 1, 400);
  QCOMPARE(displayArea.paintedRegion, QRegion(QRect(80, 25, 10, 10)));
}

void TestUpdateCoordinator::remoteDisplayPacesLargeRepaints()
{
  ScopedRemoteDisplay remote;

  /* 2000 x 1600 is 3.2 million pixels, paced to 320 ms at 10 million
   * pixels a second. */
  PaintProbe parent;
  parent.resize(2000, 1600);
  PaintProbe large;
  large.setParent(&parent);
  large.setGeometry(0, 0, 2000, 1600);
  parent.show();
  QCoreApplication::processEvents();

  auto &coordinator = UpdateCoordinator::instance();
  parent.paintCount = 0;
  coordinator.requestParentUpdate(&large, false);
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 400);

  QElapsedTimer timer;
  timer.start();
  parent.paintCount = 0;
  coordinator.requestParentUpdate(&large, false);
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 1000);
  QVERIFY2(timer.elapsed() >= 250,
      qPrintable(QStringLiteral("Large repaint came after %1 ms").arg(
          timer.elapsed())));

  /* An urgent update is not paced. */
  timer.restart();
  parent.paintCount = 0;
  coordinator.requestParentUpdate(&large, false);
  coordinator.requestParentUpdate(&large, true);
  QTRY_COMPARE_WITH_TIMEOUT(parent.paintCount, 1, 400);
  QVERIFY2(timer.elapsed() < 70,
      qPrintable(QStringLiteral("Urgent flush took %1 ms").arg(
          timer.elapsed())));
}

void TestUpdateCoordinator::ignoresDestroyedQueuedWidget()
{
  auto *doomed = new PaintProbe;
  QPointer<PaintProbe> guarded(doomed);
  UpdateCoordinator::instance().requestUpdate(doomed, QRegion(QRect(0, 0, 4, 4)));
  delete doomed;
  QVERIFY(guarded.isNull());

  PaintProbe survivor;
  survivor.resize(30, 30);
  survivor.show();
  QCoreApplication::processEvents();
  survivor.paintCount = 0;
  UpdateCoordinator::instance().requestUpdate(
      &survivor, QRegion(QRect(1, 1, 5, 5)));
  QTRY_COMPARE_WITH_TIMEOUT(survivor.paintCount, 1, 400);
}

void TestUpdateCoordinator::replacementAtSameAddressGetsUpdate()
{
  /* Reuse the address deterministically before the queued update runs. */
  std::optional<PaintProbe> slot(std::in_place);
  slot->show();
  QCoreApplication::processEvents();
  UpdateCoordinator::instance().requestUpdate(&*slot);
  slot.emplace();
  slot->resize(80, 60);
  slot->show();
  QCoreApplication::processEvents();
  slot->paintCount = 0;
  slot->paintedRegion = QRegion();
  const QRegion dirty(QRect(2, 3, 10, 11));
  UpdateCoordinator::instance().requestUpdate(&*slot, dirty);
  QTRY_COMPARE_WITH_TIMEOUT(slot->paintCount, 1, 400);
  QVERIFY(slot->paintedRegion.intersects(dirty));
}

void TestUpdateCoordinator::circularCacheWraparoundOrder()
{
  QCOMPARE(StripChartElement::circularDisplayWidths(8, 0),
      (std::array<int, 2>{8, 0}));
  QCOMPARE(StripChartElement::circularDisplayWidths(8, 3),
      (std::array<int, 2>{5, 3}));
  QCOMPARE(StripChartElement::circularDisplayWidths(8, 7),
      (std::array<int, 2>{1, 7}));
  QCOMPARE(StripChartElement::circularDisplayWidths(0, 0),
      (std::array<int, 2>{0, 0}));
}

QTEST_MAIN(TestUpdateCoordinator)

#include "test_update_coordinator.moc"
