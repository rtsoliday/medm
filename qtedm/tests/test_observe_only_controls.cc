#include <QtTest/QtTest>

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QDir>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGroupBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMainWindow>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPaintEvent>
#include <QPainter>
#include <QRegion>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QStyleOptionComboBox>
#include <QSpinBox>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include <QWindow>

#include "audit_logger.h"
#include "bar_monitor_element.h"
#include "pva_channel_manager.h"
#include "composite_element.h"
#include "cartesian_plot_runtime.h"
#include "cartesian_plot_element.h"
#include "choice_button_element.h"
#include "choice_button_runtime.h"
#include "display_state.h"
#include "display_window.h"
#include "expression_channel_element.h"
#include "expression_channel_runtime.h"
#include "extension_object_registry.h"
#include "find_pv_dialog.h"
#include "heatmap_element.h"
#include "image_element.h"
#include "led_monitor_element.h"
#include "legacy_fonts.h"
#include "main_window_controller.h"
#include "message_log.h"
#include "message_button_element.h"
#include "message_button_runtime.h"
#include "medm_colors.h"
#include "meter_element.h"
#include "menu_element.h"
#include "menu_runtime.h"
#include "oval_element.h"
#include "plugin_element.h"
#include "polyline_element.h"
#include "polygon_element.h"
#include "pv_channel_manager.h"
#include "pv_limits_dialog.h"
#include "pv_table_element.h"
#include "rectangle_element.h"
#include "related_display_element.h"
#include "scale_monitor_element.h"
#include "setpoint_control_element.h"
#include "setpoint_control_runtime.h"
#include "shell_command_element.h"
#include "slider_element.h"
#include "slider_runtime.h"
#include "strip_chart_runtime.h"
#include "shared_channel_manager.h"
#include "soft_pv_registry.h"
#include "strip_chart_element.h"
#include "tabbed_display_element.h"
#include "text_element.h"
#include "text_area_element.h"
#include "text_font_utils.h"
#include "text_format_utils.h"
#include "text_monitor_element.h"
#include "update_coordinator.h"
#include "text_monitor_runtime.h"
#include "wave_table_element.h"
#include "wave_table_runtime.h"
#include "waterfall_plot_element.h"
#include "waterfall_plot_runtime.h"
#include "wheel_switch_element.h"
#include "wheel_switch_runtime.h"
#include "window_utils.h"

namespace {

QString pickPvInfoText(DisplayWindow *window, QWidget *target)
{
  if (!window || !target) {
    return QString();
  }
  QTest::mouseClick(target, Qt::LeftButton, Qt::NoModifier,
      target->rect().center());
  QCoreApplication::processEvents();
  auto *dialog = window->findChild<QDialog *>(
      QStringLiteral("qtedmPvInfoDialog"));
  auto *text = dialog ? dialog->findChild<QPlainTextEdit *>() : nullptr;
  return text ? text->toPlainText() : QString();
}

class ZOrderChangeCounter : public QObject
{
public:
  int count = 0;

protected:
  bool eventFilter(QObject *watched, QEvent *event) override
  {
    if (event->type() == QEvent::ZOrderChange) {
      ++count;
    }
    return QObject::eventFilter(watched, event);
  }
};

} // namespace


class TestObserveOnlyControls : public QObject
{
  Q_OBJECT

private slots:
  void choiceButtonLabelsUseMedmFont_data();
  void choiceButtonLabelsUseMedmFont();
  void choiceButtonsUseMedmGridAndShadows();
  void textEntryUsesMotifShadows();
  void cartesianPlotBlanksUntilAuxiliaryChannelsConnect();
  void cartesianPlotDrawsPvaChannelWithoutMetadata();
  void cartesianPlotPlacesYScalarSamplesAtTheirTimeOnTimeAxis();
  void cartesianPlotTracksDynamicWaveformLength();
  void textMonitorShowsEmptyEnumStateBlank();
  void zeroLengthLinesDrawNothing();
  void relatedDisplayLabelPadding();
  void relatedDisplayLabelsClipToCells_data();
  void relatedDisplayLabelsClipToCells();
  void relatedDisplayPushButtonOpensFirstNamedEntry_data();
  void relatedDisplayPushButtonOpensFirstNamedEntry();
  void monitorGeometrySurvivesDeferredResize_data();
  void monitorGeometrySurvivesDeferredResize();
  void scaleMonitorValueBoxMatchesXcIndicator();
  void wheelSwitchStepsOutOfRangeValueAsXc();
  void wheelSwitchStepsAsXcIncrementValue_data();
  void wheelSwitchStepsAsXcIncrementValue();
  void wheelSwitchShowsButtonsAsXc();
  void equalChannelLimitsAreNotWidened();
  void sliderWithInfiniteLimitWritesNoPosition();
  void compositeShowsImageChildWithDynamicVisibility();
  void limitWidgetsWithoutLimitsBlockUseChannelLimits();
  void barValueBoxShowsNoValueBeforeFirstValue();
  void choiceButtonDoesNotWriteChannelThatIsNotEnum();
  void enumControlsShowIocValueAfterWrite();
  void wheelSwitchShowsIocValueAfterWrite();
  void controlsShowChannelValueWhenWriteIsNotMade_data();
  void controlsShowChannelValueWhenWriteIsNotMade();
  void wheelSwitchRepeatWritesAgainAfterChannelValueReturns();
  void oversizedRelatedDisplayStaysFitted_data();
  void oversizedRelatedDisplayStaysFitted();
  void init();
  void cleanup();
  void registryContainsSafetyControlObjects();
  void expressionStartupPreservesCalculation_data();
  void expressionStartupPreservesCalculation();
  void observeOnlyBlocksEverySoftPvWriteKind();
  void setpointRejectsNumericArrays_data();
  void setpointRejectsNumericArrays();
  void rejectedSetpointShowsError_data();
  void rejectedSetpointShowsError();
  void menuLabelsUseMedmFont_data();
  void menuLabelsUseMedmFont();
  void menuIgnoresMouseWheel();
  void wheelSwitchIgnoresMouseWheel();
  void wheelSwitchRepeatEndsWhenWritesStop_data();
  void wheelSwitchRepeatEndsWhenWritesStop();
  void stepsWaitForChannelValue();
  void toggleWritesAlternatingValuesThroughSoftPv();
  void toggleMatchesNormalizedEnumAndStringValues();
  void oversizedWindowGetsRealOnScreenGeometry();
  void oversizedForcedExecuteDisplayStaysFitted();
  void modeSwitchReactivatesActiveDisplay();
  void forcedExecuteDisplayActivatesSafetyControls();
  void globalUpdatePauseIsReferenceCounted();
  void globalUpdatePauseRetainsHeatmapValues();
  void recursiveExternalCompositeIncludesAreRejected();
  void waterfallBufferIsBoundedForHugeWaveforms();
  void stripChartPreservesSourceTimestamps();
  void stripChartResamplesWhenLimitsResizeChart();
  void stripChartKeepsNarrowChannelLimits();
  void waveformCopiesAreBounded();
  void waveformCountsTrackPayloadLength();
  void emptyWaveformStatusFitsViewport_data();
  void emptyWaveformStatusFitsViewport();
  void pvaSnapshotsCopySharedArrays();
  void disconnectedPvaChannelDoesNotDeliverPendingSample();
  void captureSkipsConnectedPvWithoutSample();
  void snapshotOfUnreachablePvsWaitsOnceNotOncePerPv();
  void snapshotDoesNotWaitForPvsTheDisplaysCannotReach();
  void pvInfoWaitsOnceForUnreachablePvs();
  void snapshotChannelsLeaveOtherProvidersAlone();
  void attachFindsTheDisplayAlreadyOpen();
  void bringToFrontShowsAHiddenOrMinimizedDisplay();
  void retryConnectionsLeavesDisplaysRunning();
  void retrySearchesAgainOnlyForDisconnectedChannels();
  void failedWriteIsReportedAsImportantWithItsReason();
  void blockedObserveOnlyWriteIsListedWithoutRaising();
  void successfulWriteReportsNothing();
  void shellCommandsDoNotBlockTheGuiThread();
  void shellCommandsOutliveTheirDisplay();
  void observeOnlyBlocksShellCommands();
  void shellCommandMacroChecksUseSubstitutionSites();
  void auditLogCodecRoundTripsEscapedFields();
  void findPvIncludesEverySafetyControlFamily();
  void findPvIncludesRuleOnlyWidgets();
  void readOnlyPvInfoPickFindsSafetyControls();
  void embeddedDisplayTraversalKeepsSoftPvsLocal();
  void pvLimitsPickerRoutesEverySupportedControl();
  void sliderRightClickRespectsActualStacking();
  void sliderIncrementDialogMatchesMedm_data();
  void sliderIncrementDialogMatchesMedm();
  void sliderIncrementDialogActions_data();
  void sliderIncrementDialogActions();
  void sliderTrackEnclosesHandle_data();
  void sliderTrackEnclosesHandle();
  void shortSliderDrawsAndDrags_data();
  void shortSliderDrawsAndDrags();
  void newValuatorsTakeChannelLimits();
  void sliderTroughClicks_data();
  void sliderTroughClicks();
  void sliderThumbClickDoesNotStep_data();
  void sliderThumbClickDoesNotStep();
  void sliderWithoutLabelsFitsMedmScale_data();
  void sliderWithoutLabelsFitsMedmScale();
  void sliderTroughRespectsAccess_data();
  void sliderTroughRespectsAccess();
  void sliderStepsFromOutOfRangeValue_data();
  void sliderStepsFromOutOfRangeValue();
  void sliderThumbClickKeepsOutOfRangeValue();
  void sliderStepsByExactIncrement_data();
  void sliderStepsByExactIncrement();
  void sliderSendsStepsSmallAgainstSpan();
  void sliderRepeatsStepAfterChannelMovesBack();
  void sliderDragKeepsGrabOffset();
  void executePickingFollowsVisibleStacking();
  void disconnectedWidgetsStackInDisplayOrder();
  void disconnectedCompositeChildrenStackInOrder();
  void disconnectedCompositeUnderLaterChannelComposite();
  void hiddenRelatedDisplayUnderGraphicComposite();
  void hiddenRelatedDisplayStippleUnderEarlierGraphics();
  void hiddenRelatedDisplayStippleOverEarlierGraphics();
  void compositeStaticGraphicsStackInDisplayOrder();
  void compositeChildrenAreNotClipped_data();
  void compositeChildrenAreNotClipped();
  void compositeFileWithChannelClipsToItsContents();
  void polygonResizeUsesVertexBoundsOnce();
  void compositeWithChannelClipsStaticGraphics();
  void buttonPixmapsMatchMedm_data();
  void buttonPixmapsMatchMedm();
  void statusRectangleCoversHiddenRelatedDisplay_data();
  void statusRectangleCoversHiddenRelatedDisplay();
  void legacyAttributesApplyLikeMedm_data();
  void legacyAttributesApplyLikeMedm();
  void legacyFallingLineTakesDynamicAttribute_data();
  void legacyFallingLineTakesDynamicAttribute();
  void legacyOneLineDynamicBlocksKeepLaterObjects();
  void legacyKeywordsLoadLikeMedm();
  void textUpdateShrinksPastExactFit();
  void textMonitorExecuteModeFastPathMatchesPaintAndShrink();
  void textMonitorRemoteDisplayRepaintsChangedCharacters();
  void tabPageMacrosKeepInnerSpaces();
  void legacyAttributesKeepQuotedBraces();
  void graphicEdgesMatchMedmCoordinates_data();
  void graphicEdgesMatchMedmCoordinates();
  void ovalFillMatchesXFillArc_data();
  void ovalFillMatchesXFillArc();
  void ovalOutlineMatchesXDrawArc_data();
  void ovalOutlineMatchesXDrawArc();
  void fractionalPolylinePointsKeepIntegerPart();
  void cosmeticOutlineEditsKeepObjectBounds_data();
  void cosmeticOutlineEditsKeepObjectBounds();
  void compositeShapePicking_data();
  void compositeShapePicking();
  void middleButtonTooltipRoutesThroughChildControls();
  void editorOperationsCoverExtensionInventories();
  void editorGeometryCommandsTrackDirtyUndoAndRedo();
  void testActionsRejectInvalidAndAmbiguousSelectors();
  void reopenedExecuteDisplayDeliversMessageButtonReleaseBeforeMove();
  void extensionWidgetPropertiesRoundTripInMemory();
  void symbolMappingRejectsInvalidRanges_data();
  void symbolMappingRejectsInvalidRanges();
  void spinBoxPropertiesPreserveExtremeSteps();
  void spinBoxStepsInItsFormat_data();
  void spinBoxStepsInItsFormat();
  void spinBoxStepsNeedValueWithinLimits();
  void spinBoxArrowKeysStepValue();
  void compositePolyPointsSaveInDisplayCoordinates();
  void symbolMappingLayoutAndDefaults();
  void inlineColorMapsSurviveRenderingSaveAndUndo();
  void invalidInlineColorMapPreservesLoadedDisplay();
  void macroExpansionIsBoundedBeforeParsing();
  void compositeFilesInheritDisplayMacros();

private:
  QStringList registeredNames_;
};

void TestObserveOnlyControls::hiddenRelatedDisplayUnderGraphicComposite()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(QFINDTESTDATA(
      "data/layering/hidden_related_composite.adl"), &error),
      qPrintable(error));
  QCOMPARE(window.relatedDisplayElements_.size(), 1);
  auto *related = window.relatedDisplayElements_.first();
  QCOMPARE(related->entryName(0), QStringLiteral("linac/xxlinacflags.adl"));
  QCOMPARE(related->entryArgs(0),
      QStringLiteral("flag=LI:FL:FS10,cam=LI:FL:FS10:CID"));
  int activations = 0;
  related->setActivationCallback([&](int index, Qt::KeyboardModifiers) {
    QCOMPARE(index, 0);
    ++activations;
  });
  const QSize buttonSize = related->size();
  const QPoint buttonPosition = related->mapTo(window.displayArea_,
      QPoint(0, 0));
  window.show();
  for (int pass = 0; pass < 2; ++pass) {
    window.enterExecuteMode();
    QCoreApplication::processEvents();
    QTRY_COMPARE(window.displayArea_->size(), QSize(200, 320));
    QCOMPARE(related->size(), buttonSize);
    QCOMPARE(related->mapTo(window.displayArea_, QPoint(0, 0)),
        buttonPosition);
    const QPoint position = related->mapTo(window.displayArea_,
        related->rect().center());
    /* Resolve the actual Qt mouse target, rather than sending directly to
     * the button and bypassing the overlapping FS#10 status composite. */
    QWidget *target = window.displayArea_->childAt(position);
    QCOMPARE(target, static_cast<QWidget *>(related));
    QTest::mouseClick(target, Qt::LeftButton, Qt::NoModifier,
        target->rect().center());
    QCOMPARE(activations, pass + 1);
    window.leaveExecuteMode();
  }
}

/* MEDM draws a hidden button's stipple on the display's background, so an
 * earlier dynamic graphic covers it even when the button is in a composite
 * with a dynamic graphic. The button must still take the click there. */
void TestObserveOnlyControls::hiddenRelatedDisplayStippleUnderEarlierGraphics()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("hidden.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  file.write(
      "file { name=\"hidden.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=200 height=120 } clr=1 bclr=4 }\n"
      "\"color map\" { ncolors=5 colors { ffffff, 000000, ff0000, 00ff00,"
      " bbbbbb, } }\n"
      "rectangle { object { x=10 y=10 width=50 height=60 }\n"
      "  \"basic attribute\" { clr=3 }\n"
      "  \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"hidden:cover\" } }\n"
      "composite { object { x=20 y=20 width=80 height=40 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    rectangle { object { x=90 y=50 width=10 height=10 }\n"
      "      \"basic attribute\" { clr=2 }\n"
      "      \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"hidden:dot\" } }\n"
      "    \"related display\" { object { x=20 y=20 width=80 height=40 }\n"
      "      display[0] { name=\"target.adl\" }\n"
      "      clr=1 bclr=4 visual=\"invisible\" }\n"
      "  }\n"
      "}\n");
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  QCOMPARE(window.relatedDisplayElements_.size(), 1);
  auto *related = window.relatedDisplayElements_.first();
  int activations = 0;
  related->setActivationCallback([&](int index, Qt::KeyboardModifiers) {
    QCOMPARE(index, 0);
    ++activations;
  });
  window.show();
  for (int pass = 0; pass < 2; ++pass) {
    window.enterExecuteMode();
    QCoreApplication::processEvents();
    const QImage image = window.displayArea_->grab().toImage();
    /* Both points are on the stipple's 4x4 pattern from the button's
     * corner at (20,20). Only the uncovered one shows it. */
    QCOMPARE(image.pixelColor(80, 40), QColor(Qt::black));
    QVERIFY(image.pixelColor(12, 12) != QColor(Qt::black));
    QCOMPARE(image.pixelColor(40, 40), image.pixelColor(12, 12));
    QWidget *target = window.displayArea_->childAt(QPoint(40, 40));
    QCOMPARE(target, static_cast<QWidget *>(related));
    QTest::mouseClick(target, Qt::LeftButton, Qt::NoModifier,
        target->mapFrom(window.displayArea_, QPoint(40, 40)));
    QCOMPARE(activations, pass + 1);
    window.leaveExecuteMode();
  }
}

/* MEDM draws a hidden button's stipple in display order with the static
 * graphics, so it covers a filled rectangle before it in the same
 * composite. */
void TestObserveOnlyControls::hiddenRelatedDisplayStippleOverEarlierGraphics()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("panel.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  file.write(
      "file { name=\"panel.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=200 height=120 } clr=1 bclr=4 }\n"
      "\"color map\" { ncolors=5 colors { ffffff, 000000, ff0000, 00ff00,"
      " bbbbbb, } }\n"
      "composite { object { x=20 y=20 width=100 height=50 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    rectangle { object { x=20 y=20 width=80 height=40 }\n"
      "      \"basic attribute\" { clr=3 } }\n"
      "    \"related display\" { object { x=20 y=20 width=80 height=40 }\n"
      "      display[0] { name=\"target.adl\" }\n"
      "      clr=1 bclr=4 visual=\"invisible\" }\n"
      "    rectangle { object { x=110 y=60 width=10 height=10 }\n"
      "      \"basic attribute\" { clr=2 }\n"
      "      \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"panel:dot\" } }\n"
      "  }\n"
      "}\n");
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  window.show();
  for (int pass = 0; pass < 2; ++pass) {
    window.enterExecuteMode();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    const QImage image = window.displayArea_->grab().toImage();
    /* (80,40) is on the stipple's 4x4 pattern from the button's corner at
     * (20,20); (82,40) is not, so it shows the green rectangle. */
    QCOMPARE(image.pixelColor(82, 40), QColor(0x00, 0xff, 0x00));
    QCOMPARE(image.pixelColor(80, 40), QColor(Qt::black));
    window.leaveExecuteMode();
  }
}

/* MEDM draws static graphics on the display's background in display order,
 * those of a composite with a dynamic graphic too, and dynamic graphics over
 * them. The pink polygon covers the composite's static oval, not the dot. */
void TestObserveOnlyControls::compositeStaticGraphicsStackInDisplayOrder()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("stack.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  file.write(
      "file { name=\"stack.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=200 height=120 } clr=1 bclr=4 }\n"
      "\"color map\" { ncolors=5 colors { ffffff, 000000, b79d5c, ffb0ff,"
      " bbbbbb, } }\n"
      "composite { object { x=20 y=10 width=100 height=100 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    oval { object { x=20 y=10 width=100 height=100 }\n"
      "      \"basic attribute\" { clr=2 } }\n"
      "    oval { object { x=60 y=20 width=20 height=20 }\n"
      "      \"basic attribute\" { clr=1 }\n"
      "      \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"stack:dot\" } }\n"
      "  }\n"
      "}\n"
      "polygon { object { x=0 y=24 width=130 height=12 }\n"
      "  \"basic attribute\" { clr=3 }\n"
      "  points { (0,24) (130,24) (130,36) (0,36) (0,24) } }\n");
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  QCOMPARE(window.compositeElements_.size(), 1);
  QCOMPARE(window.ovalElements_.size(), 2);
  CompositeElement *composite = window.compositeElements_.first();
  OvalElement *body = window.ovalElements_.first()->width() == 100
      ? window.ovalElements_.first() : window.ovalElements_.last();
  window.show();
  for (int pass = 0; pass < 2; ++pass) {
    window.enterExecuteMode();
    QCoreApplication::processEvents();
    const QImage image = window.displayArea_->grab().toImage();
    const QColor pink(0xff, 0xb0, 0xff);
    QCOMPARE(image.pixelColor(40, 30), pink);
    QVERIFY(image.pixelColor(70, 30) != pink);
    QCOMPARE(image.pixelColor(70, 80), QColor(0xb7, 0x9d, 0x5c));
    window.leaveExecuteMode();
    QCOMPARE(body->parentWidget(), static_cast<QWidget *>(composite));
  }
}

/* MEDM's compositeFileParse() makes a composite file's object the
 * bounding box of the file's objects, and a composite with a channel clips
 * its static graphics to that object. Clipping them to the older, narrower
 * object saved in the display cut off everything past it. */
void TestObserveOnlyControls::compositeFileWithChannelClipsToItsContents()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  auto writeFile = [&directory](const QString &name,
                       const QString &contents) {
    QFile file(directory.filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
      return false;
    }
    const QByteArray bytes = contents.toLatin1();
    return file.write(bytes) == static_cast<qint64>(bytes.size());
  };
  QVERIFY(writeFile(QStringLiteral("panel.adl"), QStringLiteral(
      "file { name=\"panel.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=200 height=40 } clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=2 colors { ffffff, 000000, } }\n"
      "rectangle { object { x=8 y=9 width=170 height=20 }\n"
      "  \"basic attribute\" { clr=1 } }\n")));
  QVERIFY(writeFile(QStringLiteral("main.adl"), QStringLiteral(
      "file { name=\"main.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=240 height=120 }"
      " clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=2 colors { ffffff, 000000, } }\n"
      "composite { object { x=11 y=60 width=50 height=20 }\n"
      "  \"composite name\"=\"\"\n"
      "  \"composite file\"=\"panel.adl\"\n"
      "  \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"composite:file:visible\" }\n"
      "}\n")));

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(directory.filePath(QStringLiteral("main.adl")),
      &error), qPrintable(error));
  QCOMPARE(window.compositeElements_.size(), 1);
  QCOMPARE(window.compositeElements_.first()->fileObjectSize(),
      QSize(170, 20));
  QCOMPARE(window.rectangleElements_.size(), 1);
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();
  window.scaleAllElements(240, 120, 240, 120);
  RectangleElement *rectangle = window.rectangleElements_.first();
  QVERIFY2(rectangle->mask().isEmpty(),
      qPrintable(QStringLiteral("masked to %1 px")
          .arg(rectangle->mask().boundingRect().width())));
}

void TestObserveOnlyControls::polygonResizeUsesVertexBoundsOnce()
{
  class CountingPolygon : public PolygonElement
  {
  public:
    using PolygonElement::PolygonElement;
    int resizes = 0;
    void resizeEvent(QResizeEvent *event) override
    {
      ++resizes;
      PolygonElement::resizeEvent(event);
    }
  };

  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  auto *shape = new CountingPolygon(window.displayArea_);
  const QVector<QPoint> vertices{{45, 68}, {59, 82}, {59, 68}, {45, 68}};
  window.polygonElements_.append(shape);
  window.recordWidgetOriginalGeometry(shape, QRect(45, 68, 14, 14));
  window.originalPolylinePoints_.insert(shape, vertices);
  shape->setAbsolutePoints(vertices);
  window.show();
  shape->show();
  QCoreApplication::processEvents();
  shape->resizes = 0;
  window.scaleAllElements(240, 120, 240, 120);
  QCOMPARE(shape->geometry(), QRect(45, 68, 15, 15));
  QCOMPARE(shape->resizes, 0);
  window.scaleAllElements(240, 120, 480, 360);
  QCOMPARE(shape->geometry(), QRect(90, 204, 29, 43));
  QCOMPARE(shape->resizes, 1);
  window.scaleAllElements(240, 120, 240, 120);
  QCOMPARE(shape->absolutePoints(), vertices);
  QCOMPARE(shape->resizes, 2);
}

void TestObserveOnlyControls::compositeChildrenAreNotClipped_data()
{
  QTest::addColumn<int>("scale");
  QTest::newRow("loaded") << 0;
  QTest::newRow("unscaled-resize") << 1;
  QTest::newRow("doubled-resize") << 2;
}

void TestObserveOnlyControls::compositeChildrenAreNotClipped()
{
  QFETCH(int, scale);
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  auto writeFile = [&directory](const QString &name,
                       const QString &contents) {
    QFile file(directory.filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
      return false;
    }
    const QByteArray bytes = contents.toLatin1();
    return file.write(bytes) == static_cast<qint64>(bytes.size());
  };
  /* Like the IOC Status button in mbaMain.adl, the related display
   * extends below both of its stale composite objects.  Like
   * summary_item.adl in linacps.adl, the composite file's objects start
   * at (8,9) and are wider than the composite that includes them. */
  QVERIFY(writeFile(QStringLiteral("item.adl"), QStringLiteral(
      "file { name=\"item.adl\" version=030120 }\n"
      "display { object { x=500 y=500 width=235 height=45 }"
      " clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=2 colors { ffffff, 000000, } }\n"
      "\"related display\" { object { x=8 y=9 width=20 height=20 }\n"
      "  display[0] { label=\"file\" name=\"file.adl\" }\n"
      "  clr=1 bclr=0 }\n"
      "rectangle { object { x=58 y=9 width=120 height=20 }\n"
      "  \"basic attribute\" { clr=1 } }\n")));
  QVERIFY(writeFile(QStringLiteral("main.adl"), QStringLiteral(
      "file { name=\"main.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=240 height=120 }"
      " clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=2 colors { ffffff, 000000, } }\n"
      "composite { object { x=20 y=10 width=64 height=32 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    composite { object { x=20 y=10 width=64 height=32 }\n"
      "      \"composite name\"=\"\"\n"
      "      children {\n"
      "        \"related display\" {\n"
      "          object { x=20 y=32 width=64 height=16 }\n"
      "          display[0] { label=\"inline\" name=\"inline.adl\" }\n"
      "          clr=1 bclr=0 label=\" Status\" }\n"
      "      }\n"
      "    }\n"
      "  }\n"
      "}\n"
      "composite { object { x=11 y=60 width=150 height=20 }\n"
      "  \"composite name\"=\"\"\n"
      "  \"composite file\"=\"item.adl\"\n"
      "}\n"
      "composite { object { x=100 y=10 width=76 height=10 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    rectangle { object { x=110 y=11 width=55 height=8 }\n"
      "      \"basic attribute\" { clr=1 } }\n"
      "    rectangle { object { x=180 y=11 width=20 height=8 }\n"
      "      \"basic attribute\" { clr=1 } }\n"
      "  }\n"
      "  \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"composite:door\" }\n"
      "}\n")));

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(directory.filePath(QStringLiteral("main.adl")),
      &error), qPrintable(error));
  QCOMPARE(window.compositeElements_.size(), 4);
  QCOMPARE(window.relatedDisplayElements_.size(), 2);
  QCOMPARE(window.rectangleElements_.size(), 3);
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();
  QTRY_COMPARE(window.displayArea_->size(), QSize(240, 120));
  const int factor = std::max(scale, 1);
  if (scale > 0) {
    /* An execute-mode resize scales from the recorded ADL geometry. */
    window.scaleAllElements(240, 120, 240 * factor, 120 * factor);
  }

  auto displayRect = [&window](QWidget *widget) {
    return QRect(widget->mapTo(window.displayArea_, QPoint(0, 0)),
        widget->size());
  };
  /* Qt clips a child to every enclosing composite. */
  auto unclipped = [&window](QWidget *widget) {
    QRect rect = widget->geometry();
    for (QWidget *parent = widget->parentWidget();
         parent && parent != window.displayArea_;
         parent = parent->parentWidget()) {
      if (!parent->rect().contains(rect)) {
        return false;
      }
      rect.translate(parent->pos());
    }
    return true;
  };
  RelatedDisplayElement *inlineButton = nullptr;
  RelatedDisplayElement *fileButton = nullptr;
  for (RelatedDisplayElement *button : window.relatedDisplayElements_) {
    if (button->entryName(0) == QStringLiteral("inline.adl")) {
      inlineButton = button;
    } else if (button->entryName(0) == QStringLiteral("file.adl")) {
      fileButton = button;
    }
  }
  QVERIFY(inlineButton);
  QVERIFY(fileButton);
  RectangleElement *fileRectangle = nullptr;
  for (RectangleElement *rectangle : window.rectangleElements_) {
    if (rectangle->width() == 120 * factor) {
      fileRectangle = rectangle;
    }
  }
  QVERIFY(fileRectangle);
  CompositeElement *statusComposite = nullptr;
  for (CompositeElement *composite : window.compositeElements_) {
    if (composite->channel(0) == QStringLiteral("composite:door")) {
      statusComposite = composite;
    }
  }
  QVERIFY(statusComposite);

  QCOMPARE(displayRect(inlineButton),
      QRect(20 * factor, 32 * factor, 64 * factor, 16 * factor));
  QVERIFY2(unclipped(inlineButton),
      "Composites must not clip a related display below their object");
  QCOMPARE(displayRect(fileButton),
      QRect(11 * factor, 60 * factor, 20 * factor, 20 * factor));
  QVERIFY(unclipped(fileButton));
  QCOMPARE(displayRect(fileRectangle),
      QRect(61 * factor, 60 * factor, 120 * factor, 20 * factor));
  QVERIFY2(unclipped(fileRectangle),
      "Composite file contents must not be clipped to a stale width");
  if (scale > 0) {
    /* MEDM fills a disconnected composite's object white, so a resize
     * must not shrink the composite to its smaller child. */
    QVERIFY(displayRect(statusComposite).contains(
        QRect(100 * factor, 10 * factor, 76 * factor, 10 * factor)));
    /* It fills only the object, not the area grown for a child beyond it. */
    const QImage image = statusComposite->grab().toImage();
    const QPoint origin = displayRect(statusComposite).topLeft();
    QCOMPARE(image.pixelColor(QPoint(105, 14) * factor - origin),
        QColor(Qt::white));
    QVERIFY(image.pixelColor(QPoint(190, 14) * factor - origin)
        != QColor(Qt::white));
  }
}

void TestObserveOnlyControls::compositeWithChannelClipsStaticGraphics()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("rows.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  /* Like a row of MPSFEEPS_Gap.adl, the separator lies one pixel below the
   * object of a composite with its own visibility channel. */
  file.write(
      "file { name=\"rows.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=200 height=100 } clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=2 colors { ffffff, 000000, } }\n"
      "composite { object { x=10 y=10 width=100 height=17 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    polyline { object { x=10 y=27 width=100 height=0 }\n"
      "      \"basic attribute\" { clr=1 }\n"
      "      points {\n(10,27)\n(110,27)\n}\n"
      "    }\n"
      "    composite { object { x=60 y=12 width=60 height=10 }\n"
      "      \"composite name\"=\"\"\n"
      "      children {\n"
      "        rectangle { object { x=90 y=12 width=30 height=10 }\n"
      "          \"basic attribute\" { clr=1 } }\n"
      "      }\n"
      "    }\n"
      "    rectangle { object { x=80 y=20 width=20 height=15 }\n"
      "      \"basic attribute\" { clr=1 }\n"
      "      \"dynamic attribute\" { vis=\"if zero\""
      " chan=\"composite:dot\" } }\n"
      "    \"related display\" { object { x=20 y=20 width=30 height=20 }\n"
      "      display[0] { label=\"x\" name=\"x.adl\" } clr=1 bclr=0 }\n"
      "  }\n"
      "  \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"composite:row\" }\n"
      "}\n"
      "composite { object { x=10 y=60 width=100 height=17 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    polyline { object { x=10 y=77 width=100 height=0 }\n"
      "      \"basic attribute\" { clr=1 }\n"
      "      points {\n(10,77)\n(110,77)\n}\n"
      "    }\n"
      "    text { object { x=10 y=60 width=60 height=15 }\n"
      "      \"basic attribute\" { clr=1 } textix=\"S02US\" }\n"
      "  }\n"
      "}\n");
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  QCOMPARE(window.lineElements_.size(), 2);
  QCOMPARE(window.rectangleElements_.size(), 2);
  QCOMPARE(window.relatedDisplayElements_.size(), 1);
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();
  /* The fit that records each composite's object comes with an
   * execute-mode resize. */
  window.scaleAllElements(200, 100, 200, 100);

  /* A two-point polyline loads as a line. */
  LineElement *rowSeparator = nullptr;
  LineElement *plainSeparator = nullptr;
  for (LineElement *line : window.lineElements_) {
    if (line->mapTo(window.displayArea_, QPoint(0, 0)).y() < 50) {
      rowSeparator = line;
    } else {
      plainSeparator = line;
    }
  }
  RectangleElement *nestedRectangle = nullptr;
  RectangleElement *dynamicRectangle = nullptr;
  for (RectangleElement *rectangle : window.rectangleElements_) {
    if (rectangle->channel(0).isEmpty()) {
      nestedRectangle = rectangle;
    } else {
      dynamicRectangle = rectangle;
    }
  }
  QVERIFY(rowSeparator);
  QVERIFY(plainSeparator);
  QVERIFY(nestedRectangle);
  QVERIFY(dynamicRectangle);
  RelatedDisplayElement *button = window.relatedDisplayElements_.first();

  const auto paintsAt = [&window](QWidget *widget, const QPoint &point) {
    const QPoint local = widget->mapFrom(window.displayArea_, point);
    return widget->rect().contains(local)
        && (widget->mask().isEmpty() || widget->mask().contains(local));
  };
  /* MEDM draws the static graphics of a composite with a channel, and of
   * composites without one inside it, clipped to the composite's object. */
  QVERIFY(!paintsAt(rowSeparator, QPoint(50, 27)));
  QVERIFY(paintsAt(nestedRectangle, QPoint(100, 15)));
  QVERIFY(!paintsAt(nestedRectangle, QPoint(115, 15)));
  /* Children with their own channel and widgets are not clipped, nor are
   * the children of a composite without a channel. */
  QVERIFY(dynamicRectangle->mask().isEmpty());
  QVERIFY(button->mask().isEmpty());
  QVERIFY(paintsAt(plainSeparator, QPoint(50, 77)));

  window.leaveExecuteMode();
  QVERIFY(rowSeparator->mask().isEmpty());
  QVERIFY(nestedRectangle->mask().isEmpty());
}

void TestObserveOnlyControls::buttonPixmapsMatchMedm_data()
{
  QTest::addColumn<bool>("shellCommand");
  QTest::addColumn<int>("entries");
  QTest::addColumn<QString>("label");
  QTest::addColumn<QSize>("size");
  QTest::addColumn<QRect>("ink");
  QTest::addColumn<QString>("visual");

  /* Ink bounds measured in MEDM 3.1.20 on Linux.  One entry makes a push
   * button that centers the icon and label as one image; several make a
   * menu bar that starts the image after both shadows and clips it. */
  QTest::newRow("related-push") << false << 1 << QStringLiteral("Info")
      << QSize(120, 20) << QRect(QPoint(41, 5), QPoint(78, 14)) << QString();
  QTest::newRow("related-menu") << false << 2 << QStringLiteral("Info")
      << QSize(120, 20) << QRect(QPoint(5, 5), QPoint(42, 14)) << QString();
  QTest::newRow("related-leading-space") << false << 1
      << QStringLiteral(" Status") << QSize(64, 16)
      << QRect(QPoint(8, 4), QPoint(55, 11)) << QString();
  QTest::newRow("related-tiny-push") << false << 1 << QStringLiteral("B")
      << QSize(18, 18) << QRect(QPoint(2, 5), QPoint(15, 12)) << QString();
  QTest::newRow("related-tiny-menu") << false << 2 << QStringLiteral("B")
      << QSize(18, 18) << QRect(QPoint(5, 5), QPoint(12, 12)) << QString();
  QTest::newRow("related-overflow") << false << 1
      << QStringLiteral("Beam Quality Reporting") << QSize(90, 18)
      << QRect(QPoint(2, 5), QPoint(87, 13)) << QString();
  /* pw-plc-control.adl: one pixel too wide for the margins, so Motif's
   * centering truncates toward zero. */
  QTest::newRow("related-margin-overflow") << false << 1
      << QStringLiteral("SEC. 05+06") << QSize(75, 16)
      << QRect(QPoint(5, 4), QPoint(70, 11)) << QString();
  QTest::newRow("related-no-icon") << false << 2 << QStringLiteral("-Tools")
      << QSize(60, 16) << QRect(QPoint(4, 4), QPoint(32, 10)) << QString();
  QTest::newRow("shell-push") << true << 1 << QStringLiteral("Info")
      << QSize(120, 20) << QRect(QPoint(45, 5), QPoint(78, 14)) << QString();
  QTest::newRow("shell-tiny-menu") << true << 2 << QStringLiteral("B")
      << QSize(18, 18) << QRect(QPoint(8, 5), QPoint(8, 12)) << QString();
  QTest::newRow("shell-leading-space") << true << 1 << QStringLiteral(" MISC")
      << QSize(51, 16) << QRect(QPoint(9, 4), QPoint(42, 10)) << QString();
  /* MEDM draws any visual with one labeled entry as the push button. */
  QTest::newRow("related-row-single") << false << 1 << QStringLiteral("Info")
      << QSize(120, 20) << QRect(QPoint(41, 5), QPoint(78, 14))
      << QStringLiteral("row of buttons");
}

void TestObserveOnlyControls::buttonPixmapsMatchMedm()
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
  QSKIP("MEDM's Linux bitmap-font ink bounds do not apply to native outline fonts");
#endif
  QFETCH(bool, shellCommand);
  QFETCH(int, entries);
  QFETCH(QString, label);
  QFETCH(QSize, size);
  QFETCH(QRect, ink);
  QFETCH(QString, visual);

  QString items;
  for (int i = 0; i < entries; ++i) {
    items += shellCommand
        ? QStringLiteral("  command[%1] { label=\"c%1\" name=\"true\" }\n")
              .arg(i)
        : QStringLiteral("  display[%1] { label=\"e%1\" name=\"e%1.adl\" }\n")
              .arg(i);
  }
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("button.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray adl = QStringLiteral(
      "file { name=\"button.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=200 height=60 } clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=3 colors { ffffff, 000000, 73dfff, } }\n"
      "\"%1\" { object { x=10 y=10 width=%2 height=%3 }\n"
      "%4  clr=1 bclr=2 label=\"%5\"%6 }\n")
      .arg(shellCommand ? QStringLiteral("shell command")
                        : QStringLiteral("related display"))
      .arg(size.width()).arg(size.height())
      .arg(items, label, visual.isEmpty() ? QString()
          : QStringLiteral(" visual=\"%1\"").arg(visual))
      .toLatin1();
  QCOMPARE(file.write(adl), qint64(adl.size()));
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  QWidget *button = nullptr;
  if (shellCommand) {
    QCOMPARE(window.shellCommandElements_.size(), 1);
    button = window.shellCommandElements_.first();
  } else {
    QCOMPARE(window.relatedDisplayElements_.size(), 1);
    QCOMPARE(window.relatedDisplayElements_.first()->label(), label);
    button = window.relatedDisplayElements_.first();
  }
  QCOMPARE(button->size(), size);

  const QImage image = button->grab().toImage();
  QRect bounds;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const QColor pixel = image.pixelColor(x, y);
      if (pixel.red() + pixel.green() + pixel.blue() < 120) {
        bounds |= QRect(x, y, 1, 1);
      }
    }
  }
  QCOMPARE(bounds, ink);
}

void TestObserveOnlyControls::statusRectangleCoversHiddenRelatedDisplay_data()
{
  QTest::addColumn<QString>("lineWidth");
  QTest::newRow("default-width") << QString();
  QTest::newRow("zero-width") << QStringLiteral("width=0");
  QTest::newRow("one-pixel-width") << QStringLiteral("width=1");
  QTest::newRow("thick-width") << QStringLiteral("width=3");
}

void TestObserveOnlyControls::statusRectangleCoversHiddenRelatedDisplay()
{
  QFETCH(QString, lineWidth);
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("status.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  /* Match btsPSStatus.adl: a black 14x14 outline surrounds a dynamic
   * 13x13 status square and its hidden related display. */
  const QByteArray adl = QStringLiteral(
      "file { name=\"status.adl\" version=030120 }\n"
      "display { object { width=60 height=60 } clr=14 bclr=2 }\n"
      "rectangle { object { x=9 y=9 width=14 height=14 }\n"
      "  \"basic attribute\" { clr=14 fill=\"outline\" } }\n"
      "rectangle { object { x=10 y=10 width=13 height=13 }\n"
      "  \"basic attribute\" { clr=15 %1 }\n"
      "  \"dynamic attribute\" { clr=\"alarm\" } }\n"
      "\"related display\" { object { x=10 y=10 width=13 height=13 }\n"
      "  display[0] { name=\"target.adl\" }\n"
      "  clr=20 bclr=2 visual=\"invisible\" }\n").arg(lineWidth).toUtf8();
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));
  QCOMPARE(window.rectangleElements_.size(), 2);
  QCOMPARE(window.rectangleElements_.last()->size(), QSize(13, 13));
  QCOMPARE(window.relatedDisplayElements_.size(), 1);
  window.show();
  for (int pass = 0; pass < 2; ++pass) {
    window.enterExecuteMode();
    QCoreApplication::processEvents();
    for (int scale : {1, 2}) {
      window.scaleAllElements(60, 60, 60 * scale, 60 * scale);
      const QImage image = window.displayArea_->grab().toImage();
      const QColor green = MedmColors::alarmColorForSeverity(0);
      /* XFillRectangle covers every interior pixel. XDrawRectangle's
       * zero-width outline includes the far endpoint at (23,23). */
      for (int y = 10 * scale; y < 23 * scale; ++y) {
        for (int x = 10 * scale; x < 23 * scale; ++x) {
          QCOMPARE(image.pixelColor(x, y), green);
        }
      }
      for (int coordinate = 9 * scale; coordinate <= 23 * scale;
           ++coordinate) {
        QCOMPARE(image.pixelColor(coordinate, 9 * scale), QColor(Qt::black));
        QCOMPARE(image.pixelColor(coordinate, 23 * scale), QColor(Qt::black));
        QCOMPARE(image.pixelColor(9 * scale, coordinate), QColor(Qt::black));
        QCOMPARE(image.pixelColor(23 * scale, coordinate), QColor(Qt::black));
      }
      QCOMPARE(image.pixelColor(23 * scale + 1, 16 * scale),
          window.colorForIndex(2));
      QCOMPARE(image.pixelColor(16 * scale, 23 * scale + 1),
          window.colorForIndex(2));
    }
    QCOMPARE(window.widgetGeometryForSerialization(
        window.rectangleElements_.first()), QRect(9, 9, 14, 14));
    QCOMPARE(window.widgetGeometryForSerialization(
        window.rectangleElements_.last()),
        QRect(10, 10, 13, 13));
    window.leaveExecuteMode();
  }
}

void TestObserveOnlyControls::legacyAttributesApplyLikeMedm_data()
{
  QTest::addColumn<QByteArray>("basicName");
  QTest::addColumn<QByteArray>("dynamicName");
  QTest::newRow("quoted") << QByteArray("\"basic attribute\"")
                          << QByteArray("\"dynamic attribute\"");
  /* As in L3_DU1_MUX.adl, which has no version. */
  QTest::newRow("angle-brackets") << QByteArray("\"<<basic attribute>>\"")
                                  << QByteArray("\"<<dynamic attribute>>\"");
}

void TestObserveOnlyControls::legacyAttributesApplyLikeMedm()
{
  QFETCH(QByteArray, basicName);
  QFETCH(QByteArray, dynamicName);
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("legacy.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  /* Pre-2.2 files (as in APSRunControlSingle.adl) put standalone attribute
   * blocks before the graphic, with mod{} and param{} nested in attr{}.
   * MEDM keeps the basic attribute for later graphics, while a dynamic
   * attribute applies to the next graphic only. */
  const QByteArray adl =
      "file {\n\tname=\"legacy.adl\"\n}\n"
      "display {\n\tobject {\n\t\twidth=60\n\t\theight=60\n\t}\n"
      "\tclr=14\n\tbclr=4\n}\n"
      + basicName + " {\n\tattr {\n\t\tclr=15\n\t\tfill=\"solid\"\n"
      "\t}\n}\n"
      + dynamicName + " {\n\tattr {\n\t\tmod {\n\t\t\tclr=\"alarm\"\n"
      "\t\t\tvis=\"if not zero\"\n\t\t}\n\t\tparam {\n"
      "\t\t\tchan=\"legacy:run\"\n\t\t}\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=10\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=30\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n";
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));
  QCOMPARE(window.ovalElements_.size(), 2);

  OvalElement *dynamicOval = window.ovalElements_.first();
  QCOMPARE(dynamicOval->channel(0), QStringLiteral("legacy:run"));
  QCOMPARE(dynamicOval->colorMode(), TextColorMode::kAlarm);
  QCOMPARE(dynamicOval->visibilityMode(), TextVisibilityMode::kIfNotZero);
  QCOMPARE(dynamicOval->color(), window.colorForIndex(15));

  OvalElement *staticOval = window.ovalElements_.last();
  QVERIFY(staticOval->channel(0).isEmpty());
  QCOMPARE(staticOval->colorMode(), TextColorMode::kStatic);
  QCOMPARE(staticOval->visibilityMode(), TextVisibilityMode::kStatic);
  QCOMPARE(staticOval->color(), window.colorForIndex(15));
}

void TestObserveOnlyControls::legacyFallingLineTakesDynamicAttribute_data()
{
  legacyAttributesApplyLikeMedm_data();
}

void TestObserveOnlyControls::legacyFallingLineTakesDynamicAttribute()
{
  QFETCH(QByteArray, basicName);
  QFETCH(QByteArray, dynamicName);
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("legacy.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  /* MEDM reads an old falling or rising line as a polyline with no points,
   * so it draws nothing but still takes the pending dynamic attribute.  In
   * L3_DU1_MUX.adl the attribute must not hide the next text instead. */
  const QByteArray dynamic = dynamicName + " {\n\tattr {\n\t\tmod {\n"
      "\t\t\tclr=\"static\"\n\t\t\tvis=\"if zero\"\n\t\t}\n\t\tparam {\n"
      "\t\t\tchan=\"legacy:switch\"\n\t\t}\n\t}\n}\n";
  const QByteArray adl =
      "file {\n\tname=\"legacy.adl\"\n}\n"
      "display {\n\tobject {\n\t\twidth=60\n\t\theight=60\n\t}\n"
      "\tclr=14\n\tbclr=4\n}\n"
      + basicName + " {\n\tattr {\n\t\tclr=15\n\t\tfill=\"solid\"\n"
      "\t}\n}\n"
      + dynamic
      + "\"falling line\" {\n\tobject {\n\t\tx=5\n\t\ty=5\n\t\twidth=2\n"
      "\t\theight=20\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=10\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n"
      + dynamic
      + "\"rising line\" {\n\tobject {\n\t\tx=5\n\t\ty=30\n\t\twidth=2\n"
      "\t\theight=20\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=30\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n";
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));
  QCOMPARE(window.ovalElements_.size(), 2);
  QVERIFY(window.polylineElements_.isEmpty());
  for (OvalElement *oval : window.ovalElements_) {
    QVERIFY(oval->channel(0).isEmpty());
    QCOMPARE(oval->visibilityMode(), TextVisibilityMode::kStatic);
    QCOMPARE(oval->color(), window.colorForIndex(15));
  }
}

/* MEDM removes the whitespace inside the macro lists it reads, but a tab
 * page is a QtEDM extension: as in QtEDM 1.0.0 and as the manual says,
 * its macro values keep their inner spaces, while the first definition of
 * a repeated name still wins. */
void TestObserveOnlyControls::tabPageMacrosKeepInnerSpaces()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile childFile(directory.filePath(QStringLiteral("child.adl")));
  QVERIFY(childFile.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray childAdl =
      "file { name=\"child.adl\" version=040004 }\n"
      "display { object { x=0 y=0 width=100 height=60 } clr=1 bclr=0 }\n"
      "color map { ncolors=2 colors { ffffff, 000000, } }\n";
  QCOMPARE(childFile.write(childAdl), qint64(childAdl.size()));
  childFile.close();
  const QString parentPath = directory.filePath(QStringLiteral("parent.adl"));
  QFile parentFile(parentPath);
  QVERIFY(parentFile.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray parentAdl =
      "file { name=\"parent.adl\" version=040004 }\n"
      "display { object { x=0 y=0 width=200 height=120 } clr=1 bclr=0 }\n"
      "color map { ncolors=2 colors { ffffff, 000000, } }\n"
      "qtedm_tabbed_display {\n"
      "  object { x=10 y=10 width=180 height=100 }\n"
      "  mode=\"tabs\" active_page=\"child\"\n"
      "  page { id=\"child\" label=\"Child\" display=\"child.adl\""
      " macros=\"TITLE=Sector 1, TITLE=Other\" keepAlive=\"true\" }\n"
      "}\n";
  QCOMPARE(parentFile.write(parentAdl), qint64(parentAdl.size()));
  parentFile.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(parentPath, &error), qPrintable(error));
  state->displays.append(&window);
  state->activeDisplay = &window;
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();
  QCOMPARE(window.tabbedDisplayElements_.size(), 1);
  TabbedDisplayElement *tabbed = window.tabbedDisplayElements_.front();
  QTRY_VERIFY(tabbed->pageContent(0));
  auto *child = dynamic_cast<DisplayWindow *>(tabbed->pageContent(0)
      ->property("_qtedmChildDisplay").value<QObject *>());
  QVERIFY(child);
  QCOMPARE(child->macroDefinitions_.value(QStringLiteral("TITLE")),
      QStringLiteral("Sector 1"));
  window.leaveExecuteMode();
  state->displays.removeAll(&window);
  state->activeDisplay.clear();
}

/* MEDM's tokenizer reads a pre-2.2 mod{} or param{} sub-block written on
 * one line like any other. Counting only its opening brace left the
 * converter inside the dynamic attribute, and every later object of the
 * file was dropped without an error. */
void TestObserveOnlyControls::legacyOneLineDynamicBlocksKeepLaterObjects()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("legacy_one_line.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  const QByteArray adl =
      "file {\n\tname=\"legacy_one_line.adl\"\n}\n"
      "display {\n\tobject {\n\t\twidth=60\n\t\theight=60\n\t}\n"
      "\tclr=14\n\tbclr=4\n}\n"
      "\"dynamic attribute\" {\n\tattr {\n"
      "\t\tmod { clr=\"alarm\" vis=\"if not zero\" }\n"
      "\t\tparam { chan=\"legacy:run{1}\" }\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=10\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=30\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n";
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));
  QCOMPARE(window.ovalElements_.size(), 2);

  OvalElement *dynamicOval = window.ovalElements_.first();
  QCOMPARE(dynamicOval->channel(0), QStringLiteral("legacy:run{1}"));
  QCOMPARE(dynamicOval->colorMode(), TextColorMode::kAlarm);
  QCOMPARE(dynamicOval->visibilityMode(), TextVisibilityMode::kIfNotZero);
  QVERIFY(window.ovalElements_.last()->channel(0).isEmpty());
}

/* Names MEDM still reads from its early file versions: the "button" object
 * is a choice button (display.c), "vert. centered" and "vert. bottom" are
 * centered and right alignment (medmText.c, medmTextUpdate.c), and text
 * update formats may be "decimal- compact", "decimal- truncated",
 * "decimal- exponential notation" or the misspelt "hexidecimal". */
void TestObserveOnlyControls::legacyKeywordsLoadLikeMedm()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("legacy_keywords.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  QByteArray adl =
      "file {\n\tname=\"legacy_keywords.adl\"\n\tversion=030102\n}\n"
      "display {\n\tobject {\n\t\twidth=300\n\t\theight=300\n\t}\n"
      "\tclr=14\n\tbclr=4\n}\n"
      "button {\n\tobject {\n\t\tx=10\n\t\ty=10\n\t\twidth=80\n"
      "\t\theight=40\n\t}\n\tcontrol {\n\t\tchan=\"legacy:choice\"\n"
      "\t\tclr=14\n\t\tbclr=4\n\t}\n}\n";
  const char *aligns[] = {"vert. top", "vert. centered", "vert. bottom"};
  for (const char *align : aligns) {
    adl += "text {\n\tobject {\n\t\tx=10\n\t\ty=60\n\t\twidth=80\n"
        "\t\theight=20\n\t}\n\t\"basic attribute\" {\n\t\tclr=14\n\t}\n"
        "\ttextix=\"label\"\n\talign=\"";
    adl += align;
    adl += "\"\n}\n";
  }
  const char *formats[] = {"decimal- compact", "decimal- truncated",
      "decimal- truncated ", "decimal- exponential notation", "hexidecimal"};
  for (const char *format : formats) {
    adl += "\"text update\" {\n\tobject {\n\t\tx=10\n\t\ty=90\n"
        "\t\twidth=80\n\t\theight=20\n\t}\n\tmonitor {\n"
        "\t\tchan=\"legacy:value\"\n\t\tclr=14\n\t\tbclr=4\n\t}\n"
        "\talign=\"vert. bottom\"\n\tformat=\"";
    adl += format;
    adl += "\"\n}\n";
  }
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));

  QCOMPARE(window.choiceButtonElements_.size(), 1);
  QCOMPARE(window.choiceButtonElements_.first()->channel(),
      QStringLiteral("legacy:choice"));

  QCOMPARE(window.textElements_.size(), 3);
  QVERIFY(window.textElements_.at(0)->textAlignment() & Qt::AlignLeft);
  QVERIFY(window.textElements_.at(1)->textAlignment() & Qt::AlignHCenter);
  QVERIFY(window.textElements_.at(2)->textAlignment() & Qt::AlignRight);

  QCOMPARE(window.textMonitorElements_.size(), 5);
  const TextMonitorFormat expected[] = {TextMonitorFormat::kCompact,
      TextMonitorFormat::kTruncated, TextMonitorFormat::kTruncated,
      TextMonitorFormat::kExponential, TextMonitorFormat::kHexadecimal};
  for (int i = 0; i < 5; ++i) {
    TextMonitorElement *monitor = window.textMonitorElements_.at(i);
    QVERIFY2(monitor->format() == expected[i], formats[i]);
    QVERIFY(monitor->textAlignment() & Qt::AlignRight);
  }
}

/* MEDM's textUpdateDraw() keeps a text update's font when the text exactly
 * fills the width, but once it shrinks takes a smaller font only when the
 * text is narrower than the width (xxBpmAcq_1.adl's 60-pixel "0.0000"). */
void TestObserveOnlyControls::textUpdateShrinksPastExactFit()
{
  LegacyFonts::setWidgetDMAliasMode(LegacyFonts::WidgetDMAliasMode::kFixed);
  const QString text = QStringLiteral("0.0000");
  const QFont base = LegacyFonts::font(QStringLiteral("widgetDM_24"));
  const QFont exact = LegacyFonts::font(QStringLiteral("widgetDM_20"));
  const QFont smaller = LegacyFonts::font(QStringLiteral("widgetDM_18"));
  const int baseWidth = QFontMetrics(base).horizontalAdvance(text);
  const int exactWidth = QFontMetrics(exact).horizontalAdvance(text);
  QVERIFY(baseWidth > exactWidth);
  QVERIFY(QFontMetrics(smaller).horizontalAdvance(text) < exactWidth);

  QVERIFY(medmTextMonitorFontWithWidthCheck(base, text, baseWidth) == base);
  QVERIFY(medmTextMonitorFontWithWidthCheck(base, text, exactWidth)
      == smaller);
  QVERIFY(medmTextMonitorFontWithWidthCheck(base, text, exactWidth + 1)
      == exact);
  /* The setpoint control keeps a font that exactly fills its field. */
  QVERIFY(fitTextFontToWidth(base, text, exactWidth) == exact);
}

void TestObserveOnlyControls::
    textMonitorExecuteModeFastPathMatchesPaintAndShrink()
{
  LegacyFonts::setWidgetDMAliasMode(LegacyFonts::WidgetDMAliasMode::kFixed);
  QWidget container;
  container.resize(160, 80);
  container.setAutoFillBackground(true);

  TextMonitorElement element(&container);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(Qt::white);
  element.setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
  const QFont base = LegacyFonts::font(QStringLiteral("widgetDM_24"));
  const QString sample = QStringLiteral("0.0000");
  const int exactWidth =
      QFontMetrics(LegacyFonts::font(QStringLiteral("widgetDM_20")))
          .horizontalAdvance(sample);
  element.setFont(base);
  element.setGeometry(10, 10, exactWidth, 30);

  QVERIFY(element.autoFillBackground());
  element.setExecuteMode(true);
  /* Execute-mode child monitors stay non-opaque so UpdateCoordinator can
   * coalesce their updates on the opaque display area. */
  QVERIFY(!element.autoFillBackground());

  element.setRuntimeConnected(true);
  element.setRuntimeText(sample);
  QCOMPARE(element.text(), sample);

  /* Render through execute-mode fast glyph path and verify visible ink. */
  QImage asciiImg(element.size(), QImage::Format_ARGB32);
  asciiImg.fill(Qt::red);
  element.render(&asciiImg);
  int blackPixels = 0;
  int whitePixels = 0;
  for (int y = 0; y < asciiImg.height(); ++y) {
    for (int x = 0; x < asciiImg.width(); ++x) {
      const QColor c = asciiImg.pixelColor(x, y);
      if (c == QColor(Qt::black)) {
        ++blackPixels;
      } else if (c == QColor(Qt::white)) {
        ++whitePixels;
      }
    }
  }
  QVERIFY(blackPixels > 0);
  QVERIFY(whitePixels > 0);

  /* Verify the execute-mode fast shrink matches the exact MEDM < width rule
   * by comparing pixel-for-pixel against an explicit reference paint using
   * medmTextMonitorFontWithWidthCheck(). */
  /* The element takes its base font from its own height, as MEDM does with
   * DUMMY_TEXT_FIELD, and not from setFont(), so the reference shrinks from
   * that font. Native outline fonts mix families, and a larger alias can be
   * the narrower one, so shrinking from widgetDM_24 need not give the same
   * font. */
  const QFont elementBase =
      medmTextMonitorFont(QStringLiteral("9.876543"), element.size());
  QVERIFY(!elementBase.family().isEmpty());
  const QFont expectedFont =
      medmTextMonitorFontWithWidthCheck(elementBase, sample, element.width());
  QImage refImg(element.size(), QImage::Format_ARGB32);
  refImg.fill(Qt::white);
  {
    QPainter p(&refImg);
    p.setFont(expectedFont);
    p.setPen(Qt::black);
    const QFontMetrics fm(expectedFont);
    const int textW = fm.horizontalAdvance(sample);
    const QRect cr = element.contentsRect();
    const int x = cr.x() + (cr.width() - textW) / 2;
    const int y = cr.y() + fm.ascent();
    p.drawText(x, y, sample);
  }
  QCOMPARE(asciiImg, refImg);

  /* Non-ASCII text falls back cleanly without crashing or dropping ink. */
  const QString nonAscii = QString::fromUtf8("12\xC2\xB0" "C");
  element.setRuntimeText(nonAscii);
  QCOMPARE(element.text(), nonAscii);
  QImage unicodeImg(element.size(), QImage::Format_ARGB32);
  unicodeImg.fill(Qt::white);
  element.render(&unicodeImg);
  bool hasInk = false;
  for (int y = 0; y < unicodeImg.height() && !hasInk; ++y) {
    for (int x = 0; x < unicodeImg.width(); ++x) {
      if (unicodeImg.pixelColor(x, y) != QColor(Qt::white)) {
        hasInk = true;
        break;
      }
    }
  }
  QVERIFY(hasInk);

  /* Leaving execute mode restores autoFillBackground and edit-mode text. */
  element.setExecuteMode(false);
  QVERIFY(element.autoFillBackground());
}

namespace {

class TextMonitorDamageProbe : public QWidget
{
public:
  QRegion paintedRegion;

protected:
  void paintEvent(QPaintEvent *event) override
  {
    paintedRegion |= event->region();
  }
};

}  // namespace

/* On a remote display a text monitor asks for less than its whole area.
 * Every pixel that differs between the old and new text must still lie
 * inside what it asked to repaint. */
void TestObserveOnlyControls::
    textMonitorRemoteDisplayRepaintsChangedCharacters()
{
  LegacyFonts::setWidgetDMAliasMode(LegacyFonts::WidgetDMAliasMode::kFixed);
  struct RemoteGuard
  {
    RemoteGuard() { UpdateCoordinator::instance().setRemoteDisplay(true); }
    ~RemoteGuard() { UpdateCoordinator::instance().setRemoteDisplay(false); }
  } remoteGuard;

  const QStringList sequence = {
      QStringLiteral("12345"), QStringLiteral("12346"),
      QStringLiteral("12356"), QStringLiteral("92356"),
      QStringLiteral("9235"), QStringLiteral("-9235"),
      QStringLiteral("-9235.75"), QStringLiteral("-9236.75"),
      QStringLiteral("1.000e+03"), QStringLiteral("1.000e+04"),
      QStringLiteral("Wide Will"), QStringLiteral("Wide Mill"),
      QStringLiteral("ill"), QStringLiteral("lil"),
      QStringLiteral("a very long status string that is clipped"),
      QStringLiteral("a very long status string that is clipper"),
      QStringLiteral("7"), QStringLiteral("77"), QStringLiteral("777"),
      QStringLiteral("77"),
  };
  const Qt::Alignment alignments[] = {Qt::AlignLeft, Qt::AlignHCenter,
      Qt::AlignRight};
  const QSize sizes[] = {QSize(120, 20), QSize(200, 44)};
  bool sawPartialAnywhere = false;

  for (const QSize &size : sizes) {
    for (Qt::Alignment alignment : alignments) {
      TextMonitorDamageProbe container;
      container.resize(260, 80);
      container.setAutoFillBackground(true);
      TextMonitorElement element(&container);
      element.setForegroundColor(Qt::black);
      element.setBackgroundColor(Qt::white);
      element.setTextAlignment(alignment | Qt::AlignTop);
      element.setGeometry(QRect(QPoint(30, 12), size));
      element.setExecuteMode(true);
      element.setRuntimeConnected(true);
      element.setRuntimeText(sequence.first());
      container.show();
      QCoreApplication::processEvents();
      /* Let the first, whole-widget repaint go by. */
      QTest::qWait(150);

      QImage before(element.size(), QImage::Format_ARGB32);
      before.fill(Qt::red);
      element.render(&before);
      bool sawPartial = false;
      for (int i = 1; i < sequence.size(); ++i) {
        container.paintedRegion = QRegion();
        element.setRuntimeText(sequence.at(i));
        /* A change in the clipped-off part of the text repaints nothing,
         * so an empty region after the pacing interval is not a failure;
         * the pixel comparison below decides. */
        (void)QTest::qWaitFor([&container]() {
          return !container.paintedRegion.isEmpty();
        }, 300);
        QImage after(element.size(), QImage::Format_ARGB32);
        after.fill(Qt::red);
        element.render(&after);

        const QRegion damage =
            container.paintedRegion.translated(-element.pos());
        for (int y = 0; y < after.height(); ++y) {
          for (int x = 0; x < after.width(); ++x) {
            if (before.pixel(x, y) != after.pixel(x, y)
                && !damage.contains(QPoint(x, y))) {
              QFAIL(qPrintable(QStringLiteral(
                  "\"%1\" -> \"%2\" (alignment %3, %4x%5): pixel %6,%7 "
                  "changed outside the repainted area")
                  .arg(sequence.at(i - 1), sequence.at(i))
                  .arg(int(alignment)).arg(size.width()).arg(size.height())
                  .arg(x).arg(y)));
            }
          }
        }
        if (damage.boundingRect().width() < element.width() / 2) {
          sawPartial = true;
        }
        before = after;
      }
      sawPartialAnywhere = sawPartialAnywhere || sawPartial;
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
      /* "12345" -> "12346" and its like repaint well under half. */
      QVERIFY2(sawPartial, "No text change repainted less than half");
#endif
    }
  }
  /* The native outline fonts of the larger aliases (Times New Roman, Arial)
   * kern, so their text has no per-character rectangle and repaints whole;
   * only the sizes that take a fixed-pitch font repaint in part there. */
  QVERIFY2(sawPartialAnywhere, "No text change repainted less than half");
}

void TestObserveOnlyControls::legacyAttributesKeepQuotedBraces()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("legacy-braces.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  /* Braces inside a quoted value are text, not block syntax. */
  const QByteArray adl =
      "file {\n\tname=\"legacy-braces.adl\"\n}\n"
      "display {\n\tobject {\n\t\twidth=60\n\t\theight=60\n\t}\n"
      "\tclr=14\n\tbclr=4\n}\n"
      "\"dynamic attribute\" {\n\tattr {\n\t\tmod {\n"
      "\t\t\tclr=\"alarm\"\n\t\t}\n\t\tparam {\n"
      "\t\t\tchan=\"SR:C01{BPM}\"\n\t\t}\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=10\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n"
      "oval {\n\tobject {\n\t\tx=30\n\t\ty=10\n\t\twidth=15\n"
      "\t\theight=15\n\t}\n}\n";
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));
  QCOMPARE(window.ovalElements_.size(), 2);
  QCOMPARE(window.ovalElements_.first()->channel(0),
      QStringLiteral("SR:C01{BPM}"));
  QCOMPARE(window.ovalElements_.first()->colorMode(), TextColorMode::kAlarm);
  QVERIFY(window.ovalElements_.last()->channel(0).isEmpty());
}

void TestObserveOnlyControls::ovalFillMatchesXFillArc_data()
{
  QTest::addColumn<QStringList>("rows");
  /* XFillArc of a full circle as Xvfb drew it for installed MEDM 3.1.20. */
  QTest::newRow("9x9") << QStringList{
      QStringLiteral("........."),
      QStringLiteral("..######."),
      QStringLiteral(".########"),
      QStringLiteral(".########"),
      QStringLiteral(".########"),
      QStringLiteral(".########"),
      QStringLiteral(".########"),
      QStringLiteral(".########"),
      QStringLiteral("..######.")};
  QTest::newRow("14x10") << QStringList{
      QStringLiteral(".......#......"),
      QStringLiteral("...#########.."),
      QStringLiteral("..###########."),
      QStringLiteral(".#############"),
      QStringLiteral(".#############"),
      QStringLiteral("##############"),
      QStringLiteral(".#############"),
      QStringLiteral(".#############"),
      QStringLiteral("..###########."),
      QStringLiteral("...#########..")};
  QTest::newRow("15x11") << QStringList{
      QStringLiteral("..............."),
      QStringLiteral("....########..."),
      QStringLiteral("..############."),
      QStringLiteral(".##############"),
      QStringLiteral(".##############"),
      QStringLiteral(".##############"),
      QStringLiteral(".##############"),
      QStringLiteral(".##############"),
      QStringLiteral(".##############"),
      QStringLiteral("..############."),
      QStringLiteral("....########...")};
}

void TestObserveOnlyControls::ovalFillMatchesXFillArc()
{
  QFETCH(QStringList, rows);
  const int width = rows.first().size();
  const int height = rows.size();
  QImage image(width + 4, height + 4, QImage::Format_RGB32);
  image.fill(Qt::white);
  QPainter painter(&image);
  fillX11Ellipse(painter, QRect(2, 2, width, height), Qt::black);
  painter.end();
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const bool inside = x >= 2 && y >= 2 && x < width + 2
          && y < height + 2
          && rows.at(y - 2).at(x - 2) == QLatin1Char('#');
      QVERIFY2((image.pixel(x, y) == qRgb(0, 0, 0)) == inside,
          qPrintable(QStringLiteral("pixel %1,%2").arg(x - 2).arg(y - 2)));
    }
  }
}

void TestObserveOnlyControls::ovalOutlineMatchesXDrawArc_data()
{
  QTest::addColumn<int>("lineWidth");
  QTest::addColumn<QStringList>("rows");
  /* Outline ovals of these sizes and widths as Xvfb drew them for installed
   * MEDM 3.1.20: drawOval's XDrawArc inset by (width + 1)/2. */
  QTest::newRow("11x11-width1") << 1 << QStringList{
      QStringLiteral("..........."),
      QStringLiteral("....####..."),
      QStringLiteral("..##....##."),
      QStringLiteral("..#......#."),
      QStringLiteral(".#........#"),
      QStringLiteral(".#........#"),
      QStringLiteral(".#........#"),
      QStringLiteral(".#........#"),
      QStringLiteral("..#......#."),
      QStringLiteral("..##....##."),
      QStringLiteral("....####...")};
  /* Pixels exactly a half width from the ellipse count at the top and
   * left outer edge and the bottom and right inner edge only. */
  QTest::newRow("10x10-width2") << 2 << QStringList{
      QStringLiteral(".....#...."),
      QStringLiteral("..######.."),
      QStringLiteral(".####.###."),
      QStringLiteral(".##.....##"),
      QStringLiteral(".##.....##"),
      QStringLiteral("##......##"),
      QStringLiteral(".##.....##"),
      QStringLiteral(".##.....##"),
      QStringLiteral(".########."),
      QStringLiteral("..######..")};
  QTest::newRow("15x11-width2") << 2 << QStringList{
      QStringLiteral("..............."),
      QStringLiteral("....########..."),
      QStringLiteral("..############."),
      QStringLiteral(".###........###"),
      QStringLiteral(".##..........##"),
      QStringLiteral(".##..........##"),
      QStringLiteral(".##..........##"),
      QStringLiteral(".##..........##"),
      QStringLiteral(".###........###"),
      QStringLiteral("..############."),
      QStringLiteral("....########...")};
}

void TestObserveOnlyControls::ovalOutlineMatchesXDrawArc()
{
  QFETCH(int, lineWidth);
  QFETCH(QStringList, rows);
  const int width = rows.first().size();
  const int height = rows.size();
  QImage image(width + 4, height + 4, QImage::Format_RGB32);
  image.fill(Qt::white);
  QPainter painter(&image);
  for (const QRect &span : x11EllipseRingSpans(
           medmOutlineRect(QRect(2, 2, width, height), lineWidth),
           lineWidth)) {
    painter.fillRect(span, Qt::black);
  }
  painter.end();
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const bool inside = x >= 2 && y >= 2 && x < width + 2
          && y < height + 2
          && rows.at(y - 2).at(x - 2) == QLatin1Char('#');
      QVERIFY2((image.pixel(x, y) == qRgb(0, 0, 0)) == inside,
          qPrintable(QStringLiteral("pixel %1,%2").arg(x - 2).arg(y - 2)));
    }
  }
}

void TestObserveOnlyControls::graphicEdgesMatchMedmCoordinates_data()
{
  QTest::addColumn<QString>("shape");
  QTest::addColumn<bool>("filled");
  QTest::addColumn<int>("lineWidth");
  QTest::addColumn<QSize>("extent");
  QTest::addColumn<int>("arcSpan");
  for (const QString &shape : {QStringLiteral("rectangle"),
           QStringLiteral("oval"), QStringLiteral("arc")}) {
    for (bool filled : {false, true}) {
      for (int width : {-1, 0, 1, 2, 3, 5}) {
        for (const QSize extent : {QSize(14, 10), QSize(15, 11)}) {
          QTest::newRow(qPrintable(QStringLiteral("%1-%2-width%3-%4x%5")
              .arg(shape).arg(filled ? "fill" : "outline").arg(width)
              .arg(extent.width()).arg(extent.height())))
              << shape << filled << width << extent << 360;
        }
      }
    }
  }
  for (int span : {90, -90, 180}) {
    for (bool filled : {false, true}) {
      QTest::newRow(qPrintable(QStringLiteral("arc-%1-span%2")
          .arg(filled ? "fill" : "outline").arg(span)))
          << QStringLiteral("arc") << filled << 0 << QSize(14, 10) << span;
    }
  }
  for (const QString &shape : {QStringLiteral("line"),
           QStringLiteral("polyline"), QStringLiteral("polygon")}) {
    for (int width : {1, 3}) {
      QTest::newRow(qPrintable(QStringLiteral("%1-width%2").arg(shape).arg(width)))
          << shape << false << width << QSize(14, 14) << 0;
    }
  }
  QTest::newRow("polygon-fill")
      << QStringLiteral("polygon") << true << 1 << QSize(14, 14) << 0;
}

void TestObserveOnlyControls::graphicEdgesMatchMedmCoordinates()
{
  QFETCH(QString, shape);
  QFETCH(bool, filled);
  QFETCH(int, lineWidth);
  QFETCH(QSize, extent);
  QFETCH(int, arcSpan);
  const bool pointsShape = shape == QStringLiteral("line")
      || shape == QStringLiteral("polyline") || shape == QStringLiteral("polygon");
  const QString adlShape = shape == QStringLiteral("line")
      ? QStringLiteral("polyline") : shape;
  const QVector<QPoint> points = shape == QStringLiteral("line")
      ? QVector<QPoint>{{10, 10}, {24, 10}}
      : QVector<QPoint>{{10, 10}, {24, 10}, {24, 24}, {10, 24}};
  QString pointsAdl;
  if (pointsShape) {
    pointsAdl = QStringLiteral("points {\n");
    const int count = shape == QStringLiteral("polyline") ? 3 : points.size();
    for (int i = 0; i < count; ++i) {
      pointsAdl += QStringLiteral("(%1,%2)\n").arg(points[i].x()).arg(points[i].y());
    }
    pointsAdl += QStringLiteral("}\n");
  }
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("geometry.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  const QByteArray adl = QStringLiteral(
      "file { name=\"geometry.adl\" version=030120 }\n"
      "display { object { width=80 height=80 } clr=14 bclr=2 }\n"
      "%1 { object { x=10 y=10 width=%2 height=%3 }\n"
      "  \"basic attribute\" { clr=14 fill=\"%4\" %5 }\n"
      "  begin=0 path=%6\n%7}\n")
      .arg(adlShape).arg(extent.width()).arg(extent.height())
      .arg(filled ? "solid" : "outline")
      .arg(lineWidth < 0 ? QString()
          : QStringLiteral("width=%1").arg(lineWidth))
      .arg(arcSpan * 64).arg(pointsAdl).toUtf8();
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));
  const QString savedPath = directory.filePath(QStringLiteral("roundtrip.adl"));
  QVERIFY(window.saveToPath(savedPath));
  QFile saved(savedPath);
  QVERIFY(saved.open(QIODevice::ReadOnly));
  const auto savedRoot = AdlParser::parse(QString::fromUtf8(saved.readAll()), &error);
  QVERIFY2(savedRoot.has_value(), qPrintable(error));
  const AdlNode *savedShape = ::findChild(*savedRoot, adlShape);
  QVERIFY(savedShape);
  const AdlNode *savedObject = ::findChild(*savedShape, QStringLiteral("object"));
  QVERIFY(savedObject);
  QCOMPARE(propertyValue(*savedObject, QStringLiteral("x")), QStringLiteral("10"));
  QCOMPARE(propertyValue(*savedObject, QStringLiteral("y")), QStringLiteral("10"));
  QCOMPARE(propertyValue(*savedObject, QStringLiteral("width")).toInt(), extent.width());
  QCOMPARE(propertyValue(*savedObject, QStringLiteral("height")).toInt(), extent.height());
  if (!pointsShape) {
    const AdlNode *basic = ::findChild(*savedShape, QStringLiteral("basic attribute"));
    QVERIFY(basic);
    QCOMPARE(propertyValue(*basic, QStringLiteral("width"), QStringLiteral("0")).toInt(),
        std::max(0, lineWidth));
  }
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();
  for (int scale : {1, 2}) {
    window.scaleAllElements(80, 80, 80 * scale, 80 * scale);
    const QImage actual = window.displayArea_->grab().toImage();
    QImage expected(actual.size(), actual.format());
    expected.fill(window.colorForIndex(2));
    QPainter painter(&expected);
    painter.setRenderHint(QPainter::Antialiasing, false);
    QPen pen(Qt::black, std::max(1, lineWidth));
    /* MEDM's graphics GC uses butt caps, so a wide line ends at its end
     * points. */
    if (lineWidth > 1) {
      pen.setCapStyle(Qt::FlatCap);
    }
    painter.setPen(filled ? QPen(Qt::NoPen) : pen);
    painter.setBrush(filled ? QBrush(Qt::black) : QBrush(Qt::NoBrush));
    /* MEDM's drawRectangle/drawOval/drawArc use ADL dimensions verbatim
     * for fills and inset outlines by (attr.width+1)/2. Draw this oracle
     * on the whole canvas, so widget clipping cannot hide missing pixels. */
    const int inset = filled ? 0 : (lineWidth + 1) / 2;
    const QRect bounds(10 * scale + inset, 10 * scale + inset,
        extent.width() * scale - 2 * inset,
        extent.height() * scale - 2 * inset);
    if (shape == QStringLiteral("rectangle")) {
      if (filled) {
        painter.fillRect(bounds, Qt::black);
      } else {
        painter.drawRect(bounds);
      }
    } else if (shape == QStringLiteral("oval")) {
      if (filled) {
        fillX11Ellipse(painter, bounds, Qt::black);
      } else if (lineWidth >= 1) {
        for (const QRect &span : x11EllipseRingSpans(bounds, lineWidth)) {
          painter.fillRect(span, Qt::black);
        }
      } else {
        painter.drawEllipse(bounds);
      }
    } else if (shape == QStringLiteral("arc")) {
      if (filled) {
        painter.drawPie(bounds, 0, arcSpan * 16);
      } else {
        painter.drawArc(bounds, 0, arcSpan * 16);
      }
    } else {
      QPolygon path;
      const int count = shape == QStringLiteral("polyline") ? 3 : points.size();
      for (int i = 0; i < count; ++i) {
        path << points[i] * scale;
      }
      if (shape == QStringLiteral("polygon")) {
        painter.drawPolygon(path);
      } else {
        painter.drawPolyline(path);
      }
    }
    painter.end();
    if (actual != expected) {
      const QDir artifacts(QCoreApplication::applicationDirPath()
          + QStringLiteral("/test-artifacts/graphic-geometry"));
      QVERIFY(QDir().mkpath(artifacts.path()));
      const QString stem = QString::fromLatin1(QTest::currentDataTag())
          + QStringLiteral("-%1x").arg(scale);
      actual.save(artifacts.filePath(stem + QStringLiteral("-actual.png")));
      expected.save(artifacts.filePath(stem + QStringLiteral("-expected.png")));
    }
    QVERIFY2(actual == expected, qPrintable(QStringLiteral(
        "Rendered edges differ from MEDM coordinates at %1x scale").arg(scale)));
  }
  if (shape == QStringLiteral("line")) {
    const auto vertices = window.lineElements_.first()->absolutePoints();
    window.lineElements_.first()->setLineWidth(lineWidth + 2);
    QCOMPARE(window.lineElements_.first()->absolutePoints(), vertices);
    window.lineElements_.first()->setLineWidth(lineWidth);
    QCOMPARE(window.lineElements_.first()->absolutePoints(), vertices);
  } else if (shape == QStringLiteral("polyline")) {
    const auto vertices = window.polylineElements_.first()->absolutePoints();
    window.polylineElements_.first()->setLineWidth(lineWidth + 2);
    QCOMPARE(window.polylineElements_.first()->absolutePoints(), vertices);
    window.polylineElements_.first()->setLineWidth(lineWidth);
    QCOMPARE(window.polylineElements_.first()->absolutePoints(), vertices);
  }
}

/* MEDM reads polyline points with atoi(), as it does object geometry, so a
 * point written with a fraction keeps its integer part. */
void TestObserveOnlyControls::fractionalPolylinePointsKeepIntegerPart()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("points.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  file.write(
      "file { name=\"points.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=100 height=100 } clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=2 colors { ffffff, 000000, } }\n"
      "polyline { object { x=10 y=20 width=41 height=41 }\n"
      "  \"basic attribute\" { clr=1 }\n"
      "  points { (10.6,20) (50,20.9) (50,60) } }\n");
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  QCOMPARE(window.polylineElements_.size(), 1);
  QCOMPARE(window.polylineElements_.first()->absolutePoints(),
      (QVector<QPoint>{QPoint(10, 20), QPoint(50, 20), QPoint(50, 60)}));
}

void TestObserveOnlyControls::cosmeticOutlineEditsKeepObjectBounds_data()
{
  QTest::addColumn<QString>("shape");
  QTest::newRow("rectangle") << QStringLiteral("rectangle");
  QTest::newRow("oval") << QStringLiteral("oval");
  QTest::newRow("arc") << QStringLiteral("arc");
}

void TestObserveOnlyControls::cosmeticOutlineEditsKeepObjectBounds()
{
  QFETCH(QString, shape);
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  const QString adl = QStringLiteral(
      "%1 { object { x=10 y=10 width=14 height=10 }\n"
      "\"basic attribute\" { clr=14 fill=\"outline\" width=0 } }\n").arg(shape);
  QString error;
  const auto root = AdlParser::parse(adl, &error);
  QVERIFY2(root.has_value(), qPrintable(error));
  auto check = [&window](auto *element) {
    QVERIFY(element);
    QCOMPARE(element->size(), QSize(15, 11));
    element->setFill(RectangleFill::kSolid);
    QCOMPARE(element->size(), QSize(14, 10));
    element->setFill(RectangleFill::kOutline);
    QCOMPARE(element->size(), QSize(15, 11));
    element->setLineWidth(1);
    QCOMPARE(element->size(), QSize(14, 10));
    element->setLineWidth(3);
    QCOMPARE(element->size(), QSize(14, 10));
    QCOMPARE(window.widgetGeometryForSerialization(element), QRect(10, 10, 14, 10));
  };
  if (shape == QStringLiteral("rectangle")) {
    check(window.loadRectangleElement(root->children.first()));
  } else if (shape == QStringLiteral("oval")) {
    check(window.loadOvalElement(root->children.first()));
  } else {
    check(window.loadArcElement(root->children.first()));
  }
}

void TestObserveOnlyControls::choiceButtonLabelsUseMedmFont_data()
{
  QTest::addColumn<QSize>("size");
  QTest::addColumn<int>("stacking");
  QTest::newRow("medium-horizontal") << QSize(280, 56)
      << int(ChoiceButtonStacking::kColumn);
  QTest::newRow("tall-narrow-cells") << QSize(300, 160)
      << int(ChoiceButtonStacking::kColumn);
  QTest::newRow("tiny-horizontal") << QSize(280, 24)
      << int(ChoiceButtonStacking::kColumn);
  QTest::newRow("vertical") << QSize(100, 160)
      << int(ChoiceButtonStacking::kRow);
  QTest::newRow("grid") << QSize(280, 56)
      << int(ChoiceButtonStacking::kRowColumn);
}

void TestObserveOnlyControls::choiceButtonLabelsUseMedmFont()
{
  QFETCH(QSize, size);
  QFETCH(int, stacking);
  ChoiceButtonElement element;
  element.resize(size);
  element.setStacking(static_cast<ChoiceButtonStacking>(stacking));
  element.setExecuteMode(true);
  element.setRuntimeLabels({QStringLiteral("OFF"), QStringLiteral("ON"),
      QStringLiteral("AUTO"), QStringLiteral("ERROR")});
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);
  element.show();
  QCoreApplication::processEvents();

  /* MEDM chooses one font from the button height and clips labels that are
   * too wide, so neither label length nor width changes the font. */
  const auto buttonFonts = [&element]() {
    QList<QFont> fonts;
    for (const auto *button : element.findChildren<QAbstractButton *>()) {
      fonts.append(button->font());
    }
    return fonts;
  };
  const QList<QFont> initial = buttonFonts();
  QCOMPARE(initial.size(), 4);
  for (const QFont &font : initial) {
    QCOMPARE(font, initial.first());
  }
  element.resize(size.width() * 3 / 4, size.height());
  element.setRuntimeLabels({QStringLiteral("OFF"), QStringLiteral("ON"),
      QStringLiteral("AUTOMATIC"), QStringLiteral("ERROR")});
  QCoreApplication::processEvents();
  QCOMPARE(buttonFonts(), initial);
  int activated = -1;
  element.setActivationCallback([&activated](int value) { activated = value; });
  const auto buttons = element.findChildren<QAbstractButton *>();
  QTest::mouseClick(buttons.last(), Qt::LeftButton);
  QCOMPARE(activated, 3);
}

void TestObserveOnlyControls::choiceButtonsUseMedmGridAndShadows()
{
  struct Layout
  {
    QSize size;
    ChoiceButtonStacking stacking;
    int count;
    QSize cell;
    int rows;
  };
  /* MEDM's createToggleButtons() makes each button height/n high (row),
   * width/n wide (column), or width/k by height/k with k =
   * max(2, ceil(sqrt(n))) columns filled top to bottom (row column), and
   * leaves the remainder empty. */
  const QList<Layout> layouts = {
      {QSize(110, 70), ChoiceButtonStacking::kRow, 4, QSize(110, 17), 4},
      {QSize(203, 25), ChoiceButtonStacking::kColumn, 4, QSize(50, 25), 1},
      {QSize(157, 100), ChoiceButtonStacking::kRowColumn, 10, QSize(39, 25),
          3},
  };
  const QColor background(0x73, 0xdf, 0xff);
  for (const Layout &layout : layouts) {
    ChoiceButtonElement element;
    element.resize(layout.size);
    element.setStacking(layout.stacking);
    element.setChannel(QStringLiteral("__test:choice"));
    element.setForegroundColor(Qt::black);
    element.setBackgroundColor(background);
    element.setExecuteMode(true);
    QStringList labels;
    for (int i = 0; i < layout.count; ++i) {
      labels.append(QString::number(i));
    }
    element.setRuntimeLabels(labels);
    element.setRuntimeConnected(true);
    element.setRuntimeWriteAccess(true);
    element.show();
    QCoreApplication::processEvents();

    const auto buttons = element.findChildren<QAbstractButton *>();
    QCOMPARE(buttons.size(), layout.count);
    for (const QAbstractButton *button : buttons) {
      const int index = button->text().toInt();
      const int row = index % layout.rows;
      const int column = index / layout.rows;
      QCOMPARE(button->geometry(), QRect(QPoint(column * layout.cell.width(),
          row * layout.cell.height()), layout.cell));
    }

    if (layout.stacking == ChoiceButtonStacking::kRow) {
      /* One-color 2-pixel Motif shadows, as measured in MEDM, and the
       * remainder below the buttons in the background color. */
      const QImage image = element.grab().toImage();
      for (int x : {0, 1}) {
        QCOMPARE(image.pixelColor(x, 8), QColor(0xc3, 0xf2, 0xff));
      }
      for (int x : {108, 109}) {
        QCOMPARE(image.pixelColor(x, 8), QColor(0x3f, 0x7b, 0x8c));
      }
      QCOMPARE(image.pixelColor(2, 8), background);
      QCOMPARE(image.pixelColor(55, 69), background);
    }
  }
}

void TestObserveOnlyControls::textEntryUsesMotifShadows()
{
  /* MEDM's XmTextField has a lowered 2-pixel shadow in the colors that
   * XmGetColors() derives from its background, which on black are grey 76
   * on the top and left and grey 127 on the bottom and right. */
  TextEntryElement entry;
  entry.resize(100, 24);
  entry.setForegroundColor(Qt::yellow);
  entry.setBackgroundColor(Qt::black);
  entry.setExecuteMode(true);
  entry.setRuntimeConnected(true);
  entry.setRuntimeWriteAccess(true);
  entry.show();
  QCoreApplication::processEvents();
  const QImage image = entry.grab().toImage();
  QCOMPARE(image.pixelColor(0, 12), QColor(76, 76, 76));
  QCOMPARE(image.pixelColor(1, 12), QColor(76, 76, 76));
  QCOMPARE(image.pixelColor(50, 0), QColor(76, 76, 76));
  QCOMPARE(image.pixelColor(99, 12), QColor(127, 127, 127));
  QCOMPARE(image.pixelColor(50, 23), QColor(127, 127, 127));
  QCOMPARE(image.pixelColor(50, 12), QColor(Qt::black));
}

void TestObserveOnlyControls::cartesianPlotBlanksUntilAuxiliaryChannelsConnect()
{
  auto &soft = SoftPvRegistry::instance();
  const QString yName = QStringLiteral("__test:plot_y");
  const QString triggerName = QStringLiteral("__test:plot_trigger");
  for (const QString &name : {yName, triggerName}) {
    soft.registerName(name, true);
    registeredNames_.append(name);
  }
  soft.setControlInfo(yName, 0.0, 10.0, 2);
  soft.setConnected(yName, true);
  soft.publishValue(yName, 5.0);
  soft.setControlInfo(triggerName, 0.0, 1.0, 0);

  CartesianPlotElement plot;
  plot.resize(200, 150);
  plot.setBackgroundColor(Qt::black);
  plot.setTraceYChannel(0, yName);
  plot.setTriggerChannel(triggerName);
  plot.setExecuteMode(true);
  const auto blank = [&plot]() {
    return plot.grab().toImage().pixelColor(100, 75) == QColor(Qt::white);
  };

  /* MEDM's cartesianPlotDraw() paints the plot white while its trigger,
   * erase, or count channel is not connected. */
  {
    CartesianPlotRuntime runtime(&plot);
    runtime.start();
    QCoreApplication::processEvents();
    QVERIFY(blank());
    soft.setConnected(triggerName, true);
    soft.publishValue(triggerName, 1.0);
    QTRY_VERIFY(!blank());
    runtime.stop();
  }

  /* MEDM reads a count that starts with a digit as a number, not as a
   * channel, as in the "1:scope:position.NORD" of a mistaken macro. */
  plot.setTriggerChannel(QString());
  plot.setCountChannel(QStringLiteral("12:missing:position.NORD"));
  CartesianPlotRuntime runtime(&plot);
  runtime.start();
  QVERIFY(runtime.countChannel_.name.isEmpty());
  QCOMPARE(runtime.configuredCount_, 12);
  QTRY_VERIFY(!blank());
  runtime.stop();
}

/* An ADL polyline whose points coincide draws nothing in MEDM (a
 * butt-capped X line of zero length). QtEDM drew a stray dot, as under
 * MpsMain's "MPS READY". A real line still draws. */
void TestObserveOnlyControls::zeroLengthLinesDrawNothing()
{
  QWidget parent;
  parent.resize(40, 40);
  QPalette palette = parent.palette();
  palette.setColor(QPalette::Window, Qt::white);
  parent.setPalette(palette);
  parent.setAutoFillBackground(true);
  const auto darkPixels = [&parent]() {
    const QImage image = parent.grab().toImage();
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        if (qGray(image.pixel(x, y)) < 128) {
          ++count;
        }
      }
    }
    return count;
  };

  auto *line = new LineElement(&parent);
  line->setForegroundColor(Qt::black);
  line->setAbsolutePoints({QPoint(10, 10), QPoint(10, 10)});
  auto *polyline = new PolylineElement(&parent);
  polyline->setForegroundColor(Qt::black);
  polyline->setAbsolutePoints({QPoint(20, 20), QPoint(20, 20),
      QPoint(20, 20)});
  QCOMPARE(darkPixels(), 0);

  line->setAbsolutePoints({QPoint(5, 30), QPoint(15, 30)});
  QVERIFY(darkPixels() > 0);
}

/* MEDM's text update shows an enum state's string even when it is empty
 * (as with a ZNAM and ONAM left blank) and nothing for a value outside the
 * states. QtEDM showed the number instead. A channel with no state strings
 * still shows the number. */
void TestObserveOnlyControls::textMonitorShowsEmptyEnumStateBlank()
{
  TextMonitorElement element;
  element.setExecuteMode(true);
  TextMonitorRuntime runtime(&element);
  runtime.connected_ = true;
  runtime.valueKind_ = TextMonitorRuntime::ValueKind::kEnum;
  runtime.hasNumericValue_ = true;
  runtime.lastEnumValue_ = 1;
  runtime.lastNumericValue_ = 1.0;

  runtime.enumStrings_ = QStringList{QStringLiteral("Off"),
      QStringLiteral("On")};
  runtime.updateElementDisplay();
  QCOMPARE(element.text(), QStringLiteral("On"));

  runtime.enumStrings_ = QStringList{QString(), QString()};
  runtime.updateElementDisplay();
  QCOMPARE(element.text(), QString());

  runtime.enumStrings_ = QStringList{QStringLiteral("Off"),
      QStringLiteral("On")};
  runtime.lastEnumValue_ = 5;
  runtime.lastNumericValue_ = 5.0;
  runtime.updateElementDisplay();
  QCOMPARE(element.text(), QString());

  runtime.enumStrings_.clear();
  runtime.updateElementDisplay();
  QCOMPARE(element.text(), QStringLiteral("5"));

  /* Text from a channel is never read as markup. */
  QCOMPARE(element.textFormat(), Qt::PlainText);
}

/* MEDM plots a Y-only scalar trace against each sample's timestamp when
 * the X axis is a time axis. The sample index read as a time showed dates
 * in January 1970. */
void TestObserveOnlyControls::
    cartesianPlotPlacesYScalarSamplesAtTheirTimeOnTimeAxis()
{
  CartesianPlotElement plot;
  plot.setTraceYChannel(0, QStringLiteral("__test:plot_time_axis"));
  CartesianPlotRuntime runtime(&plot);
  runtime.configuredCount_ = 10;
  CartesianPlotRuntime::TraceState &trace = runtime.traces_[0];
  const qint64 firstMs = 1797545840000LL;
  for (int i = 0; i < 3; ++i) {
    trace.lastYScalar = 10.0 + i;
    trace.lastYTimestampMs = firstMs + 500LL * i;
    runtime.appendYScalarPoint(trace);
  }

  QVector<QPointF> points = runtime.buildYScalarPoints(trace);
  QCOMPARE(points.size(), 3);
  QCOMPARE(points.at(0), QPointF(0.0, 10.0));
  QCOMPARE(points.at(2), QPointF(2.0, 12.0));

  plot.setAxisStyle(0, CartesianPlotAxisStyle::kTime);
  points = runtime.buildYScalarPoints(trace);
  QCOMPARE(points.size(), 3);
  QCOMPARE(points.at(0), QPointF(firstMs / 1000.0, 10.0));
  QCOMPARE(points.at(2), QPointF((firstMs + 1000) / 1000.0, 12.0));
}

void TestObserveOnlyControls::cartesianPlotTracksDynamicWaveformLength()
{
  CartesianPlotElement plot;
  plot.setExecuteMode(true);
  plot.setTraceYChannel(0, QStringLiteral("test:nord:wf"));
  CartesianPlotRuntime runtime(&plot);
  runtime.started_ = true;
  CartesianPlotRuntime::TraceState &trace = runtime.traces_[0];
  trace.y.name = QStringLiteral("test:nord:wf");
  trace.y.connected = true;
  trace.y.readAccessKnown = true;
  trace.y.canRead = true;
  trace.y.hasControlInfo = true;
  trace.y.precisionValid = true;
  trace.y.elementCount = 1296;
  runtime.updateTraceMode(0);
  QCOMPARE(trace.mode, CartesianPlotTraceMode::kYVector);

  /* NORD = 400 out of NELM = 1296: plot exactly 400 points, no zero tail. */
  SharedChannelData sample400;
  sample400.connected = true;
  sample400.hasValue = true;
  sample400.isNumeric = true;
  sample400.isArray = true;
  sample400.nativeElementCount = 1296;
  sample400.arrayValues.fill(10.0, 400);
  runtime.handleTraceValue(0, false, sample400);
  QCOMPARE(plot.dataPointCount(0), 400);
  QCOMPARE(plot.dataPoint(0, 399), QPointF(399.0, 10.0));

  /* Shrink to NORD = 1 on the same vector channel. */
  SharedChannelData sample1;
  sample1.connected = true;
  sample1.hasValue = true;
  sample1.isNumeric = true;
  sample1.isArray = true;
  sample1.nativeElementCount = 1296;
  sample1.arrayValues = {42.0};
  sample1.numericValue = 42.0;
  runtime.handleTraceValue(0, false, sample1);
  QCOMPARE(plot.dataPointCount(0), 1);
  QCOMPARE(plot.dataPoint(0, 0), QPointF(0.0, 42.0));

  /* Shrink to NORD = 0: trace clears instead of keeping stale points. */
  SharedChannelData sample0;
  sample0.connected = true;
  sample0.hasValue = true;
  sample0.isNumeric = false;
  sample0.isArray = true;
  sample0.nativeElementCount = 1296;
  runtime.handleTraceValue(0, false, sample0);
  QCOMPARE(plot.dataPointCount(0), 0);
}

/* A pva:// channel sends its display limits and precision with its value,
 * and a server may send neither, as for an NTScalar without display
 * metadata. Its first value must make the plot ready, autoscaling the
 * axis, instead of leaving it white for good. A Channel Access channel
 * still waits for the control information it always gets. */
void TestObserveOnlyControls::cartesianPlotDrawsPvaChannelWithoutMetadata()
{
  CartesianPlotElement plot;
  plot.resize(200, 150);
  plot.setBackgroundColor(Qt::black);
  plot.setTraceYChannel(0, QStringLiteral("pva://__test:plot_bare"));
  plot.setExecuteMode(true);
  const auto blank = [&plot]() {
    return plot.grab().toImage().pixelColor(100, 75) == QColor(Qt::white);
  };
  CartesianPlotRuntime runtime(&plot);
  runtime.start();
  QCoreApplication::processEvents();
  QVERIFY(blank());

  SharedChannelData data;
  data.connected = true;
  data.canRead = true;
  data.nativeFieldType = DBR_DOUBLE;
  data.nativeElementCount = 1;
  runtime.handleConnection(runtime.yContexts_[0], true, data);
  QVERIFY(!runtime.channelReadyForDisplay(runtime.traces_[0].y));

  data.hasValue = true;
  data.isNumeric = true;
  data.numericValue = 5.0;
  runtime.handleValue(runtime.yContexts_[0], data);
  QVERIFY(runtime.channelReadyForDisplay(runtime.traces_[0].y));
  QVERIFY(!runtime.traces_[0].y.runtimeLimitsValid);
  QTRY_VERIFY(!blank());

  CartesianPlotRuntime::ChannelState ca;
  ca.name = QStringLiteral("__test:plot_ca");
  ca.connected = true;
  ca.readAccessKnown = true;
  ca.canRead = true;
  ca.fieldType = DBR_DOUBLE;
  runtime.updateChannelControlInfo(ca, data);
  QVERIFY(!runtime.channelReadyForDisplay(ca));
  runtime.stop();
}

void TestObserveOnlyControls::init()
{
  PvChannelManager::instance().setObserveOnly(false);
  AuditLogger::instance().initialize(false);
}

void TestObserveOnlyControls::cleanup()
{
  auto &soft = SoftPvRegistry::instance();
  for (const QString &name : registeredNames_) {
    soft.setConnected(name, false);
    soft.unregisterName(name, true);
  }
  registeredNames_.clear();
  PvChannelManager::instance().setObserveOnly(false);
  AuditLogger::instance().shutdown();
  AuditLogger::instance().initialize(false);
  qunsetenv("QTEDM_AUDIT_DIR");
}

void TestObserveOnlyControls::expressionStartupPreservesCalculation_data()
{
  QTest::addColumn<bool>("sourceFirst");
  QTest::addColumn<bool>("firstChangeOnly");
  QTest::newRow("source-first-any") << true << false;
  QTest::newRow("source-last-any") << false << false;
  QTest::newRow("source-first-once") << true << true;
  QTest::newRow("source-last-once") << false << true;
}

void TestObserveOnlyControls::expressionStartupPreservesCalculation()
{
  QFETCH(bool, sourceFirst);
  QFETCH(bool, firstChangeOnly);
  auto &soft = SoftPvRegistry::instance();
  const QString sourceName = QStringLiteral("__test:expression_source");
  const QString resultName = QStringLiteral("__test:expression_result");
  soft.prepareName(sourceName);
  const auto releasePrepared = qScopeGuard([&]() {
    soft.releasePreparedName(sourceName);
  });

  ExpressionChannelElement source;
  source.setVariable(sourceName);
  source.setCalc(QStringLiteral("0"));
  source.setInitialValue(1.0);
  source.setEventSignalMode(ExpressionChannelEventSignalMode::kNever);
  ExpressionChannelElement result;
  result.setVariable(resultName);
  result.setChannel(0, sourceName);
  result.setCalc(QStringLiteral("A*2"));
  result.setInitialValue(0.0);
  result.setEventSignalMode(firstChangeOnly
      ? ExpressionChannelEventSignalMode::kOnFirstChange
      : ExpressionChannelEventSignalMode::kOnAnyChange);
  ExpressionChannelRuntime sourceRuntime(&source);
  ExpressionChannelRuntime resultRuntime(&result);
  if (sourceFirst) {
    sourceRuntime.start();
    resultRuntime.start();
  } else {
    resultRuntime.start();
    sourceRuntime.start();
  }
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(resultName, snapshot));
  QVERIFY(snapshot.connected);
  QVERIFY(snapshot.hasValue);
  QCOMPARE(snapshot.value, 2.0);

  /* Exercise subsequent publications and the one-shot latch, too. */
  soft.publishValue(sourceName, 3.0);
  QTest::qWait(250);
  QVERIFY(soft.infoSnapshot(resultName, snapshot));
  QCOMPARE(snapshot.value, firstChangeOnly ? 2.0 : 6.0);
}

void TestObserveOnlyControls::registryContainsSafetyControlObjects()
{
  auto &registry = ExtensionObjectRegistry::instance();
  const auto *symbol = registry.descriptor(QStringLiteral("qtedm_symbol"));
  const auto *toggle = registry.descriptor(CreateTool::kQtedmToggle);
  const auto *spinbox = registry.descriptor(QStringLiteral("qtedm_spinbox"));

  QVERIFY(symbol);
  QCOMPARE(symbol->createTool, CreateTool::kQtedmSymbol);
  QVERIFY(toggle);
  QCOMPARE(toggle->typeId, QStringLiteral("qtedm_toggle"));
  QVERIFY(spinbox);
  QCOMPARE(spinbox->createTool, CreateTool::kQtedmSpinBox);
  QVERIFY(registry.descriptors().size() >= 3);
}

void TestObserveOnlyControls::observeOnlyBlocksEverySoftPvWriteKind()
{
  auto &soft = SoftPvRegistry::instance();
  auto registerWritable = [this, &soft](const QString &name) {
    soft.registerName(name, true);
    soft.setConnected(name, true);
    registeredNames_.append(name);
  };

  const QString numericName = QStringLiteral("__test:readonly_numeric");
  const QString stringName = QStringLiteral("__test:readonly_string");
  const QString enumName = QStringLiteral("__test:readonly_enum");
  const QString charName = QStringLiteral("__test:readonly_char");
  const QString arrayName = QStringLiteral("__test:readonly_array");
  for (const QString &name :
       {numericName, stringName, enumName, charName, arrayName}) {
    registerWritable(name);
  }

  soft.publishValue(numericName, 1.0);
  soft.publishStringValue(stringName, QStringLiteral("before"));
  soft.publishEnumValue(enumName, 0, {QStringLiteral("Off"),
                                     QStringLiteral("On")});
  soft.publishCharArrayValue(charName, QByteArray("old", 3));
  soft.publishArrayValue(arrayName, {1.0, 2.0});

  auto &manager = PvChannelManager::instance();
  QVERIFY(manager.putValue(numericName, 2.0));
  QVERIFY(manager.putValue(stringName, QStringLiteral("normal")));
  QVERIFY(manager.putValue(enumName, static_cast<dbr_enum_t>(1)));
  QVERIFY(manager.putCharArrayValue(charName, QByteArray("normal", 6)));
  QVERIFY(manager.putArrayValue(arrayName, {3.0, 4.0}));

  manager.setObserveOnly(true);
  bool observedCanWrite = true;
  SubscriptionHandle subscription = manager.subscribe(numericName,
      DBR_TIME_DOUBLE, 1, [](const SharedChannelData &) {}, nullptr,
      [&observedCanWrite](bool, bool canWrite) {
        observedCanWrite = canWrite;
      });
  QVERIFY(subscription.isValid());
  QVERIFY(!observedCanWrite);

  QTemporaryDir auditDirectory;
  QVERIFY(auditDirectory.isValid());
  qputenv("QTEDM_AUDIT_DIR", auditDirectory.path().toLocal8Bit());
  AuditLogger::instance().initialize(true);
  QVERIFY(!manager.putValue(numericName, 99.0));
  QVERIFY(!manager.putValue(stringName, QStringLiteral("blocked")));
  QVERIFY(!manager.putValue(enumName, static_cast<dbr_enum_t>(0)));
  QVERIFY(!manager.putCharArrayValue(charName, QByteArray("blocked", 7)));
  QVERIFY(!manager.putArrayValue(arrayName, {9.0, 9.0}));
  QVERIFY(!manager.putValue(QStringLiteral("ca:__test:readonly_transport"),
      1.0));
  QVERIFY(!manager.putValue(QStringLiteral(
      "pva://__test:readonly_transport"), 1.0));

  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(numericName, snapshot));
  QCOMPARE(snapshot.value, 2.0);
  QVERIFY(soft.infoSnapshot(stringName, snapshot));
  QCOMPARE(snapshot.stringValue, QStringLiteral("normal"));
  QVERIFY(soft.infoSnapshot(enumName, snapshot));
  QCOMPARE(snapshot.enumValue, static_cast<dbr_enum_t>(1));
  QVERIFY(soft.infoSnapshot(charName, snapshot));
  QCOMPARE(snapshot.charArrayValue, QByteArray("normal", 6));
  QVERIFY(soft.infoSnapshot(arrayName, snapshot));
  QCOMPARE(snapshot.arrayValues, QVector<double>({3.0, 4.0}));

  QVERIFY(AuditLogger::instance().waitForWrites());
  const QDir auditDir(auditDirectory.path());
  const QStringList logs = auditDir.entryList(
      {QStringLiteral("audit_*.log")}, QDir::Files, QDir::Time);
  QVERIFY(!logs.isEmpty());
  QFile logFile(auditDir.filePath(logs.first()));
  QVERIFY(logFile.open(QIODevice::ReadOnly | QIODevice::Text));
  const QByteArray audit = logFile.readAll();
  QCOMPARE(audit.count("BLOCKED:ObserveOnly"), 7);
  QVERIFY(audit.contains("ca:__test:readonly_transport"));
  QVERIFY(audit.contains("pva://__test:readonly_transport"));
  logFile.close();
  AuditLogger::instance().shutdown();
}

void TestObserveOnlyControls::setpointRejectsNumericArrays_data()
{
  QTest::addColumn<int>("arrayLength");
  QTest::addColumn<bool>("initiallyScalar");
  QTest::newRow("empty-array") << 0 << false;
  QTest::newRow("single-element-array") << 1 << false;
  QTest::newRow("multiple-element-array") << 2 << false;
  QTest::newRow("scalar-to-empty-array") << 0 << true;
  QTest::newRow("scalar-to-single-element-array") << 1 << true;
  QTest::newRow("scalar-to-multiple-element-array") << 2 << true;
}

void TestObserveOnlyControls::setpointRejectsNumericArrays()
{
  QFETCH(int, arrayLength);
  QFETCH(bool, initiallyScalar);
  auto &soft = SoftPvRegistry::instance();
  const QString setpointName = QStringLiteral("__test:setpoint_array");
  const QString readbackName = QStringLiteral("__test:readback_array");
  QVector<double> setpointValues;
  QVector<double> readbackValues;
  for (int index = 0; index < arrayLength; ++index) {
    setpointValues.append(index + 1.0);
    readbackValues.append(index + 3.0);
  }
  for (const QString &name : {setpointName, readbackName}) {
    soft.registerName(name, true);
    registeredNames_.append(name);
    soft.setConnected(name, true);
    soft.setControlInfo(name, -10.0, 100.0, 1);
  }
  if (initiallyScalar) {
    soft.publishValue(setpointName, 1.0);
    soft.publishValue(readbackName, 3.0);
  } else {
    soft.publishArrayValue(setpointName, setpointValues);
    soft.publishArrayValue(readbackName, readbackValues);
  }

  SetpointControlElement spinbox;
  spinbox.resize(400, 60);
  spinbox.setQtedmSpinBox(true);
  spinbox.setSetpointChannel(setpointName);
  spinbox.setReadbackChannel(readbackName);
  spinbox.setExecuteMode(true);
  SetpointControlRuntime runtime(&spinbox);
  runtime.start();
  spinbox.show();
  QCoreApplication::processEvents();

  auto *incrementButton = spinbox.findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxIncrementButton"));
  auto *setpointEdit = spinbox.findChild<QLineEdit *>();
  QVERIFY(incrementButton);
  QVERIFY(setpointEdit);

  if (initiallyScalar) {
    QVERIFY(spinbox.runtimeSetpointConnected());
    QVERIFY(spinbox.runtimeReadbackConnected());
    QVERIFY(incrementButton->isEnabled());
    soft.publishArrayValue(setpointName, setpointValues);
    soft.publishArrayValue(readbackName, readbackValues);
    QTRY_VERIFY(!spinbox.runtimeSetpointConnected());
    QTRY_VERIFY(!spinbox.runtimeReadbackConnected());
  }

  /* A numeric monitor must not undo the scalar-type rejection from the
   * connection callback. Even an attempted step must preserve the array. */
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(setpointName, snapshot));
  QCOMPARE(snapshot.arrayValues, setpointValues);
  QTest::mouseClick(incrementButton, Qt::LeftButton);
  QVERIFY(soft.infoSnapshot(setpointName, snapshot));
  QVERIFY(snapshot.isArray);
  QCOMPARE(snapshot.arrayValues, setpointValues);
  QVERIFY(soft.infoSnapshot(readbackName, snapshot));
  QCOMPARE(snapshot.arrayValues, readbackValues);
  QVERIFY(!spinbox.runtimeSetpointConnected());
  QVERIFY(!spinbox.runtimeReadbackConnected());
  QVERIFY(setpointEdit->isReadOnly());
  QVERIFY(!incrementButton->isEnabled());

  /* Restoring scalar data must restore normal writable operation. */
  soft.publishValue(setpointName, 1.0);
  soft.publishValue(readbackName, 3.0);
  QTRY_VERIFY(spinbox.runtimeSetpointConnected());
  QTRY_VERIFY(spinbox.runtimeReadbackConnected());
  QTRY_VERIFY(incrementButton->isEnabled());
  QVERIFY(!setpointEdit->isReadOnly());
  QTest::mouseClick(incrementButton, Qt::LeftButton);
  QVERIFY(soft.infoSnapshot(setpointName, snapshot));
  QVERIFY(!snapshot.isArray);
  QCOMPARE(snapshot.value, 2.0);
}

void TestObserveOnlyControls::rejectedSetpointShowsError_data()
{
  QTest::addColumn<QString>("input");
  QTest::addColumn<QString>("message");
  QTest::newRow("above-limit") << QStringLiteral("95")
      << QStringLiteral("Above high limit");
  QTest::newRow("below-limit") << QStringLiteral("5")
      << QStringLiteral("Below low limit");
  QTest::newRow("invalid-number") << QStringLiteral("invalid")
      << QStringLiteral("Invalid numeric input");
}

void TestObserveOnlyControls::rejectedSetpointShowsError()
{
  QFETCH(QString, input);
  QFETCH(QString, message);
  const QString name = QStringLiteral("__test:setpoint_rejection");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(name, true);
  registeredNames_.append(name);
  soft.setConnected(name, true);
  soft.setControlInfo(name, 10.0, 90.0, 1);
  soft.publishValue(name, 75.0);

  SetpointControlElement element;
  element.resize(400, 40);
  element.setSetpointChannel(name);
  element.setShowReadback(false);
  element.setExecuteMode(true);
  SetpointControlRuntime runtime(&element);
  runtime.start();
  element.show();
  auto *edit = element.findChild<QLineEdit *>();
  QVERIFY(edit);
  QTRY_VERIFY(!edit->isReadOnly());
  const QString confirmedText = edit->text();
  const QColor normalBase = edit->palette().color(QPalette::Base);
  edit->selectAll();
  QTest::keyClicks(edit, input);
  QTest::keyClick(edit, Qt::Key_Return);
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 75.0);
  QCOMPARE(edit->text(), confirmedText);
  QVERIFY(edit->toolTip().contains(message));
  QVERIFY(edit->accessibleDescription().contains(message));
  QVERIFY(edit->palette().color(QPalette::Base) != normalBase);
  QVERIFY(!element.isDirty());

  edit->selectAll();
  QTest::keyClicks(edit, QStringLiteral("80"));
  QTest::keyClick(edit, Qt::Key_Return);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 80.0);
  QTRY_COMPARE(element.runtimeSetpointValue(), 80.0);
  QCOMPARE(edit->palette().color(QPalette::Base), normalBase);
  QVERIFY(!edit->toolTip().contains(message));
  QVERIFY(!edit->accessibleDescription().contains(message));
}

/* The + and - buttons clamped every step to the limits, so + on a value
 * above the high limit wrote the high limit, moving the setpoint down, and
 * - wrote it too; Enter refuses the same value. Without a value from the
 * channel, a step went from 0. */
void TestObserveOnlyControls::spinBoxStepsNeedValueWithinLimits()
{
  const QString name = QStringLiteral("__test:spinbox_step_limits");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(name, true);
  registeredNames_.append(name);
  soft.setConnected(name, true);
  soft.setControlInfo(name, 10.0, 90.0, 0);
  soft.publishValue(name, 95.0);

  SetpointControlElement element;
  element.resize(400, 40);
  element.setQtedmSpinBox(true);
  element.setStepSize(1.0);
  element.setSetpointChannel(name);
  element.setShowReadback(false);
  element.setExecuteMode(true);
  SetpointControlRuntime runtime(&element);
  runtime.start();
  element.show();
  auto *edit = element.findChild<QLineEdit *>();
  QVERIFY(edit);
  QTRY_VERIFY(!edit->isReadOnly());
  QTRY_COMPARE(element.runtimeSetpointValue(), 95.0);
  auto *up = element.findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxIncrementButton"));
  auto *down = element.findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxDecrementButton"));
  QVERIFY(up);
  QVERIFY(down);
  SoftPvInfoSnapshot snapshot;
  up->click();
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 95.0);
  QVERIFY(edit->toolTip().contains(QStringLiteral("Above high limit")));
  down->click();
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 95.0);

  soft.publishValue(name, 89.0);
  QTRY_COMPARE(element.runtimeSetpointValue(), 89.0);
  up->click();
  up->click();
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 90.0);

  SetpointControlElement bare;
  bare.setQtedmSpinBox(true);
  bare.setStepSize(1.0);
  bare.setSetpointChannel(QStringLiteral("__test:spinbox:no-value"));
  QStringList sent;
  bare.setActivationCallback([&sent](const QString &value) {
    sent.append(value);
  });
  bare.setExecuteMode(true);
  bare.setSetpointConnected(true);
  bare.setSetpointWriteAccess(true);
  auto *bareUp = bare.findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxIncrementButton"));
  QVERIFY(bareUp);
  bareUp->click();
  QVERIFY2(sent.isEmpty(), qPrintable(sent.value(0)));
}

void TestObserveOnlyControls::menuLabelsUseMedmFont_data()
{
  QTest::addColumn<QSize>("size");
  QTest::newRow("narrow-tall") << QSize(150, 80);
  QTest::newRow("narrower-tall") << QSize(100, 80);
  QTest::newRow("wide") << QSize(260, 40);
}

void TestObserveOnlyControls::menuLabelsUseMedmFont()
{
  QFETCH(QSize, size);
  MenuElement element;
  element.resize(size);
  element.setChannel(QStringLiteral("__test:menu_fitting"));
  element.setExecuteMode(true);
  element.setRuntimeLabels({QStringLiteral("OFF"), QStringLiteral("ON"),
      QStringLiteral("AUTO"), QStringLiteral("ERROR")});
  element.setRuntimeConnected(true);
  element.setRuntimeReadAccess(true);
  element.setRuntimeWriteAccess(true);
  element.setRuntimeValue(3);
  element.show();
  QCoreApplication::processEvents();
  auto *combo = element.findChild<QComboBox *>();
  QVERIFY(combo);
  /* As in MEDM, the font depends on the menu height only. */
  const QFont initial = combo->font();
  element.resize(size.width() * 3 / 4, size.height());
  element.setRuntimeLabels({QStringLiteral("OFF"), QStringLiteral("ON"),
      QStringLiteral("AUTOMATIC"), QStringLiteral("ERROR")});
  element.setRuntimeValue(2);
  QCoreApplication::processEvents();
  QCOMPARE(combo->font(), initial);
  int activated = -1;
  element.setActivationCallback([&activated](int index) { activated = index; });
  element.setRuntimeValue(3);
  QCoreApplication::processEvents();
  QTest::keyClick(combo, Qt::Key_Up);
  QCOMPARE(activated, 2);
}

/* As MEDM's option menu, a menu changes its channel only when the operator
 * picks an item. Scrolling the mouse wheel over it must not write. */
void TestObserveOnlyControls::menuIgnoresMouseWheel()
{
  MenuElement element;
  element.resize(150, 40);
  element.setChannel(QStringLiteral("__test:menu_wheel"));
  element.setExecuteMode(true);
  element.setRuntimeLabels({QStringLiteral("OFF"), QStringLiteral("ON"),
      QStringLiteral("AUTO")});
  element.setRuntimeConnected(true);
  element.setRuntimeReadAccess(true);
  element.setRuntimeWriteAccess(true);
  element.setRuntimeValue(1);
  int activated = -1;
  element.setActivationCallback([&activated](int index) { activated = index; });
  element.show();
  QCoreApplication::processEvents();
  auto *combo = element.findChild<QComboBox *>();
  QVERIFY(combo);
  const QPointF center = QRectF(combo->rect()).center();
  const QPointF global = combo->mapToGlobal(center.toPoint());
  for (int delta : {-120, 120, 120}) {
    QWheelEvent wheel(center, global, QPoint(), QPoint(0, delta),
        Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(combo, &wheel);
  }
  QCOMPARE(activated, -1);
  QCOMPARE(combo->currentIndex(), 1);
}

/* MEDM's Xc WheelSwitch binds no wheel buttons. Scrolling the mouse wheel
 * over a wheel switch, as when scrolling a display past it, must not step
 * its value or write its channel. */
void TestObserveOnlyControls::wheelSwitchIgnoresMouseWheel()
{
  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(160, 40);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 10.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 1;
  element.setLimits(limits);
  QList<double> writes;
  element.setActivationCallback([&writes](double value) {
    writes.append(value);
  });
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);
  element.setRuntimeValue(5.0);
  parent.show();
  QCoreApplication::processEvents();
  const QPointF center = QRectF(element.rect()).center();
  const QPointF global = element.mapToGlobal(center.toPoint());
  for (int delta : {-120, 120, 120}) {
    QWheelEvent wheel(center, global, QPoint(), QPoint(0, delta),
        Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&element, &wheel);
  }
  QVERIFY(writes.isEmpty());
  QTest::keyClick(&element, Qt::Key_PageUp);
  QCOMPARE(writes.size(), 1);
}

void TestObserveOnlyControls::wheelSwitchRepeatEndsWhenWritesStop_data()
{
  QTest::addColumn<bool>("disconnect");

  QTest::newRow("disconnect") << true;
  QTest::newRow("write-access-lost") << false;
}

/* The release of a held button or arrow key is ignored while the switch
 * cannot write. Its repeat timer kept running, so once the channel came
 * back with write access the switch stepped and wrote every 90 ms by
 * itself until it reached a bound. */
void TestObserveOnlyControls::wheelSwitchRepeatEndsWhenWritesStop()
{
  QFETCH(bool, disconnect);
  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(160, 40);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 100.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 0;
  element.setLimits(limits);
  QList<double> writes;
  element.setActivationCallback([&writes](double value) {
    writes.append(value);
  });
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);
  element.setRuntimeValue(50.0);
  parent.show();
  QCoreApplication::processEvents();

  QTest::keyPress(&element, Qt::Key_Up);
  QCOMPARE(writes.size(), 1);
  if (disconnect) {
    element.setRuntimeConnected(false);
  } else {
    element.setRuntimeWriteAccess(false);
  }
  QTest::keyRelease(&element, Qt::Key_Up);
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);
  QTest::qWait(700);
  QCOMPARE(writes.size(), 1);
}

/* A channel that is connected and writable but has sent no finite value,
 * as while it reports NaN, has no value to step from. The slider stepped
 * from 60% of the file's default limits and the wheel switch from its
 * sample value: here an arrow key wrote 1.6 to a channel with limits 100
 * to 200, and PageUp wrote a value the switch did not show. */
void TestObserveOnlyControls::stepsWaitForChannelValue()
{
  SliderElement slider;
  slider.resize(160, 24);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:no-value"));
  slider.setIncrement(1.0);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(100.0, 200.0);
  QList<double> sliderWrites;
  slider.setActivationCallback([&](double next) { sliderWrites.append(next); });
  slider.show();
  QTest::keyClick(&slider, Qt::Key_Right);
  QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier, QPoint(155, 12));
  QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier, QPoint(5, 12));
  QVERIFY2(sliderWrites.isEmpty(),
      qPrintable(QString::number(sliderWrites.value(0))));
  slider.setRuntimeValue(150.0);
  QTest::keyClick(&slider, Qt::Key_Right);
  QCOMPARE(sliderWrites, QList<double>({151.0}));

  QWidget parent;
  WheelSwitchElement wheel(&parent);
  wheel.resize(160, 40);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 100.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 0;
  wheel.setLimits(limits);
  QList<double> wheelWrites;
  wheel.setActivationCallback([&](double next) { wheelWrites.append(next); });
  wheel.setExecuteMode(true);
  wheel.setRuntimeConnected(true);
  wheel.setRuntimeWriteAccess(true);
  parent.show();
  QCoreApplication::processEvents();
  QTest::keyClick(&wheel, Qt::Key_PageUp);
  QTest::keyClick(&wheel, Qt::Key_PageDown);
  QVERIFY2(wheelWrites.isEmpty(),
      qPrintable(QString::number(wheelWrites.value(0))));
  wheel.setRuntimeValue(50.0);
  QTest::keyClick(&wheel, Qt::Key_PageUp);
  QCOMPARE(wheelWrites, QList<double>({60.0}));
  /* MEDM's wheel switch has no Home or End key: one stray press must not
   * send the setpoint to its low or high limit. */
  QTest::keyClick(&wheel, Qt::Key_Home);
  QTest::keyClick(&wheel, Qt::Key_End);
  QCOMPARE(wheelWrites, QList<double>({60.0}));
}

void TestObserveOnlyControls::toggleWritesAlternatingValuesThroughSoftPv()
{
  const QString channelName = QStringLiteral("__test:toggle_interaction");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(channelName, true);
  registeredNames_.append(channelName);
  soft.setConnected(channelName, true);
  soft.setControlInfo(channelName, 0.0, 1.0, 0);
  soft.publishValue(channelName, 0.0);

  MessageButtonElement toggle;
  toggle.resize(180, 44);
  toggle.setQtedmToggle(true);
  toggle.setChannel(channelName);
  toggle.setOffValue(QStringLiteral("0"));
  toggle.setOnValue(QStringLiteral("1"));
  toggle.setOffLabel(QStringLiteral("Disabled"));
  toggle.setOnLabel(QStringLiteral("Enabled"));
  toggle.setExecuteMode(true);

  MessageButtonRuntime runtime(&toggle);
  runtime.start();
  toggle.show();
  QCoreApplication::processEvents();

  auto *button = toggle.findChild<QPushButton *>();
  QVERIFY(button);
  QTRY_VERIFY(button->isEnabled());
  QTRY_COMPARE(button->text(), QStringLiteral("Disabled"));
  QVERIFY(!button->isChecked());

  QTest::mouseClick(button, Qt::LeftButton);
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(channelName, snapshot));
  QCOMPARE(snapshot.value, 1.0);
  QTRY_COMPARE(button->text(), QStringLiteral("Enabled"));
  QVERIFY(button->isChecked());

  QTest::mouseClick(button, Qt::LeftButton);
  QVERIFY(soft.infoSnapshot(channelName, snapshot));
  QCOMPARE(snapshot.value, 0.0);
  QTRY_COMPARE(button->text(), QStringLiteral("Disabled"));
  QVERIFY(!button->isChecked());

  toggle.setConfirmationRequired(true);
  bool confirmationOpenedWhilePressed = false;
  QTimer::singleShot(10, &toggle, [&]() {
    auto *messageBox = qobject_cast<QMessageBox *>(
        QApplication::activeModalWidget());
    if (!messageBox) {
      return;
    }
    confirmationOpenedWhilePressed = button->isDown();
    messageBox->done(QMessageBox::No);
  });
  QTest::mousePress(button, Qt::LeftButton);
  if (!confirmationOpenedWhilePressed) {
    QTest::mouseRelease(button, Qt::LeftButton);
  }
  QVERIFY(!confirmationOpenedWhilePressed);
  QVERIFY(!button->isDown());
  QVERIFY(soft.infoSnapshot(channelName, snapshot));
  QCOMPARE(snapshot.value, 0.0);
}

void TestObserveOnlyControls::toggleMatchesNormalizedEnumAndStringValues()
{
  auto &soft = SoftPvRegistry::instance();

  const QString enumName = QStringLiteral("__test:toggle_enum_matching");
  soft.registerName(enumName, true);
  registeredNames_.append(enumName);
  soft.setConnected(enumName, true);
  soft.publishEnumValue(enumName, 1,
      {QStringLiteral("Off"), QStringLiteral("On")});

  MessageButtonElement enumToggle;
  enumToggle.setQtedmToggle(true);
  enumToggle.setChannel(enumName);
  enumToggle.setOffValue(QStringLiteral("0"));
  enumToggle.setOnValue(QStringLiteral("0.6"));
  enumToggle.setOffLabel(QStringLiteral("Off"));
  enumToggle.setOnLabel(QStringLiteral("On"));
  enumToggle.setExecuteMode(true);
  MessageButtonRuntime enumRuntime(&enumToggle);
  enumRuntime.start();
  enumToggle.show();
  auto *enumButton = enumToggle.findChild<QPushButton *>();
  QVERIFY(enumButton);
  QTRY_VERIFY(enumButton->isChecked());
  QTest::mouseClick(enumButton, Qt::LeftButton);
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(enumName, snapshot));
  QCOMPARE(snapshot.enumValue, static_cast<dbr_enum_t>(0));
  QTRY_VERIFY(!enumButton->isChecked());

  const QString stringName =
      QStringLiteral("__test:toggle_string_matching");
  soft.registerName(stringName, true);
  registeredNames_.append(stringName);
  soft.setConnected(stringName, true);
  soft.publishStringValue(stringName, QStringLiteral("RUNNING"));

  MessageButtonElement stringToggle;
  stringToggle.setQtedmToggle(true);
  stringToggle.setChannel(stringName);
  stringToggle.setOffValue(QStringLiteral("  STOPPED  "));
  stringToggle.setOnValue(QStringLiteral("  RUNNING  "));
  stringToggle.setExecuteMode(true);
  MessageButtonRuntime stringRuntime(&stringToggle);
  stringRuntime.start();
  stringToggle.show();
  auto *stringButton = stringToggle.findChild<QPushButton *>();
  QVERIFY(stringButton);
  QTRY_VERIFY(stringButton->isChecked());
  QTest::mouseClick(stringButton, Qt::LeftButton);
  QVERIFY(soft.infoSnapshot(stringName, snapshot));
  QCOMPARE(snapshot.stringValue, QStringLiteral("STOPPED"));
  QTRY_VERIFY(!stringButton->isChecked());
}

void TestObserveOnlyControls::oversizedWindowGetsRealOnScreenGeometry()
{
  QScreen *screen = QGuiApplication::primaryScreen();
  QVERIFY(screen);
  const QSize available = screen->availableGeometry().size();
  QVERIFY(available.isValid());

  QWidget window;
  const QSize oversized(available.width() * 2, available.height() + 1);
  window.resize(oversized);
  QVERIFY(fitWindowToAvailableScreen(&window));
  QVERIFY(window.width() <= available.width());
  QVERIFY(window.height() <= available.height());
  QVERIFY(window.size() != oversized);

  const qreal originalAspect =
      static_cast<qreal>(oversized.width()) / oversized.height();
  const qreal fittedAspect =
      static_cast<qreal>(window.width()) / window.height();
  QVERIFY(std::abs(originalAspect - fittedAspect) < 0.01);
  QVERIFY(!fitWindowToAvailableScreen(&window));

  /* Reproduce Cocoa's initial state for an oversized display: the native
   * top-level window is already clamped, while its display canvas still
   * reports the larger ADL dimensions. */
  window.resize(available);
  QVERIFY(fitWindowToAvailableScreen(&window, oversized));
  QVERIFY(window.width() <= available.width());
  QVERIFY(window.height() <= available.height());
  const qreal canvasFittedAspect =
      static_cast<qreal>(window.width()) / window.height();
  QVERIFY(std::abs(originalAspect - canvasFittedAspect) < 0.01);
}

void TestObserveOnlyControls::oversizedForcedExecuteDisplayStaysFitted()
{
#if !defined(Q_OS_MACOS)
  QSKIP("Cocoa oversized-window compositor behavior is macOS-specific");
#else
  if (QGuiApplication::platformName() != QStringLiteral("cocoa")) {
    QSKIP("Requires Qt's native Cocoa platform");
  }
  QScreen *screen = QGuiApplication::primaryScreen();
  QVERIFY(screen);
  const QSize available = screen->availableGeometry().size();
  if (available.width() >= 1560 && available.height() >= 1230) {
    QSKIP("The test screen is large enough for the unscaled demo");
  }

  const QString fixture =
      QFINDTESTDATA("../resources/demo/QtEDM_Demo.adl");
  QVERIFY2(!fixture.isEmpty(), "QtEDM demo ADL fixture was not found");

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture, &error), qPrintable(error));

  window.show();
  window.enterExecuteMode();
  QTest::qWait(150);

  QWidget *displayArea =
      window.findChild<QWidget *>(QStringLiteral("displayArea"));
  QVERIFY(displayArea);
  QVERIFY(window.width() <= available.width());
  QVERIFY(window.height() <= available.height());
  QVERIFY(displayArea->width() <= available.width());
  QVERIFY(displayArea->height() <= available.height());

  MessageButtonElement *toggle = nullptr;
  SetpointControlElement *spinbox = nullptr;
  for (QWidget *widget : window.findChildren<QWidget *>()) {
    if (auto *candidate = dynamic_cast<MessageButtonElement *>(widget);
        candidate && candidate->isQtedmToggle()) {
      toggle = candidate;
    }
    if (auto *candidate = dynamic_cast<SetpointControlElement *>(widget);
        candidate && candidate->isQtedmSpinBox()) {
      spinbox = candidate;
    }
  }
  QVERIFY(toggle);
  QVERIFY(spinbox);
  QVERIFY(displayArea->rect().contains(toggle->geometry()));
  QVERIFY(displayArea->rect().contains(spinbox->geometry()));

  window.close();
#endif
}

void TestObserveOnlyControls::modeSwitchReactivatesActiveDisplay()
{
#if !defined(Q_OS_MACOS)
  QSKIP("Inactive-window first-click behavior is specific to macOS");
#else
  auto state = std::make_shared<DisplayState>();
  QMainWindow controlWindow;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow displayWindow(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  controlWindow.resize(240, 120);
  displayWindow.resize(320, 180);
  controlWindow.show();
  displayWindow.show();
  state->displays.append(&displayWindow);
  state->activeDisplay = &displayWindow;

  MainWindowController controller(&controlWindow,
      std::weak_ptr<DisplayState>(state));
  controlWindow.raise();
  controlWindow.activateWindow();
  QTRY_VERIFY(controlWindow.isActiveWindow());

  controller.reactivateActiveDisplayAfterModeChange();
  QTRY_VERIFY(displayWindow.isActiveWindow());
#endif
}

void TestObserveOnlyControls::forcedExecuteDisplayActivatesSafetyControls()
{
  auto &soft = SoftPvRegistry::instance();
  auto registerNumeric = [this, &soft](const QString &name, double value,
                             double low, double high, short precision) {
    soft.registerName(name, true);
    registeredNames_.append(name);
    soft.setConnected(name, true);
    soft.setControlInfo(name, low, high, precision);
    soft.publishValue(name, value);
  };
  registerNumeric(QStringLiteral("led:test:discrete"), 2.0, 0.0, 10.0, 0);
  registerNumeric(QStringLiteral("led:test:binary_live"), 0.0, 0.0, 1.0, 0);
  registerNumeric(QStringLiteral("sp:test:compact:setpoint"), 42.0,
      -10.0, 100.0, 2);

  const QString fixture =
      QFINDTESTDATA("../../tests/test_QtEDMSafetyControls.adl");
  QVERIFY2(!fixture.isEmpty(), "Safety-controls ADL fixture was not found");

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture, &error), qPrintable(error));

  /* Match the built-in demo path: show the display while the shared
   * application remains in Edit, then force only this display to execute. */
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();

  MessageButtonElement *toggle = nullptr;
  SetpointControlElement *spinbox = nullptr;
  LedMonitorElement *symbol = nullptr;
  for (QWidget *widget : window.findChildren<QWidget *>()) {
    if (auto *candidate = dynamic_cast<MessageButtonElement *>(widget);
        candidate && candidate->isQtedmToggle()) {
      toggle = candidate;
    }
    if (auto *candidate = dynamic_cast<SetpointControlElement *>(widget);
        candidate && candidate->isQtedmSpinBox()) {
      spinbox = candidate;
    }
    if (auto *candidate = dynamic_cast<LedMonitorElement *>(widget);
        candidate && candidate->isQtedmSymbol()) {
      symbol = candidate;
    }
  }

  QVERIFY(toggle);
  QVERIFY(spinbox);
  QVERIFY(symbol);
  QVERIFY(state->editMode);
  QVERIFY(toggle->isExecuteMode());
  QVERIFY(spinbox->isExecuteMode());
  QVERIFY(symbol->isExecuteMode());

  auto *toggleButton = toggle->findChild<QPushButton *>();
  auto *incrementButton = spinbox->findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxIncrementButton"));
  QVERIFY(toggleButton);
  QVERIFY(incrementButton);
  QTRY_VERIFY(toggleButton->isEnabled());
  QTRY_VERIFY(incrementButton->isEnabled());

  QWidget *toggleHit = QApplication::widgetAt(
      toggleButton->mapToGlobal(toggleButton->rect().center()));
  QCOMPARE(toggleHit, static_cast<QWidget *>(toggleButton));
  auto acceptToggleConfirmation = [] {
    QTimer::singleShot(0, [] {
      if (auto *messageBox =
              qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
        if (QAbstractButton *yesButton =
                messageBox->button(QMessageBox::Yes)) {
          yesButton->click();
        }
      }
    });
  };
  acceptToggleConfirmation();
  QVERIFY(window.windowHandle());
  QTest::mouseClick(window.windowHandle(), Qt::LeftButton,
      Qt::NoModifier,
      window.mapFromGlobal(toggleButton->mapToGlobal(
          toggleButton->rect().center())));
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(QStringLiteral("led:test:binary_live"), snapshot));
  QCOMPARE(snapshot.value, 1.0);
  QTRY_COMPARE(toggleButton->text(), QStringLiteral("Enabled"));

  QWidget *incrementHit = QApplication::widgetAt(
      incrementButton->mapToGlobal(incrementButton->rect().center()));
  QCOMPARE(incrementHit, static_cast<QWidget *>(incrementButton));
  QTest::mouseClick(window.windowHandle(), Qt::LeftButton,
      Qt::NoModifier,
      window.mapFromGlobal(incrementButton->mapToGlobal(
          incrementButton->rect().center())));
  QVERIFY(soft.infoSnapshot(QStringLiteral("sp:test:compact:setpoint"),
      snapshot));
  QCOMPARE(snapshot.value, 42.25);
  QTRY_COMPARE(spinbox->runtimeSetpointText(), QStringLiteral("42.25"));

  state->editMode = false;
  window.handleEditModeChanged(false);
  state->editMode = true;
  window.handleEditModeChanged(true);
  state->editMode = false;
  window.handleEditModeChanged(false);
  QCoreApplication::processEvents();
  QTRY_VERIFY(toggleButton->isEnabled());
  QTRY_VERIFY(incrementButton->isEnabled());

  acceptToggleConfirmation();
  QTest::mouseClick(window.windowHandle(), Qt::LeftButton,
      Qt::NoModifier,
      window.mapFromGlobal(toggleButton->mapToGlobal(
          toggleButton->rect().center())));
  QVERIFY(soft.infoSnapshot(QStringLiteral("led:test:binary_live"), snapshot));
  QCOMPARE(snapshot.value, 0.0);
  QTRY_COMPARE(toggleButton->text(), QStringLiteral("Disabled"));

  QTest::mouseClick(window.windowHandle(), Qt::LeftButton,
      Qt::NoModifier,
      window.mapFromGlobal(incrementButton->mapToGlobal(
          incrementButton->rect().center())));
  QVERIFY(soft.infoSnapshot(QStringLiteral("sp:test:compact:setpoint"),
      snapshot));
  QCOMPARE(snapshot.value, 42.5);
  QTRY_COMPARE(spinbox->runtimeSetpointText(), QStringLiteral("42.50"));
}

void TestObserveOnlyControls::globalUpdatePauseIsReferenceCounted()
{
  QVERIFY(!HeatmapRuntime::isGlobalUpdatesPaused());
  {
    HeatmapRuntime::UpdatePause firstPause;
    QVERIFY(HeatmapRuntime::isGlobalUpdatesPaused());
    {
      HeatmapRuntime::UpdatePause secondPause;
      QVERIFY(HeatmapRuntime::isGlobalUpdatesPaused());
    }
    QVERIFY(HeatmapRuntime::isGlobalUpdatesPaused());
  }
  QVERIFY(!HeatmapRuntime::isGlobalUpdatesPaused());
}

void TestObserveOnlyControls::globalUpdatePauseRetainsHeatmapValues()
{
  const QString dataName = QStringLiteral("__test:heatmap_pause_data");
  const QString xName = QStringLiteral("__test:heatmap_pause_x");
  const QString yName = QStringLiteral("__test:heatmap_pause_y");
  auto &soft = SoftPvRegistry::instance();
  for (const QString &name : {dataName, xName, yName}) {
    soft.registerName(name, true);
    registeredNames_.append(name);
    soft.setConnected(name, true);
  }
  soft.publishArrayValue(dataName, QVector<double>{0.0});
  soft.publishValue(xName, 1.0);
  soft.publishValue(yName, 1.0);

  HeatmapElement heatmap;
  heatmap.setDataChannel(dataName);
  heatmap.setXDimensionSource(HeatmapDimensionSource::kChannel);
  heatmap.setXDimensionChannel(xName);
  heatmap.setYDimensionSource(HeatmapDimensionSource::kChannel);
  heatmap.setYDimensionChannel(yName);
  HeatmapRuntime runtime(&heatmap);
  runtime.start();

  QVector<double> expectedData(1201, 42.0);
  expectedData.last() = 7.0;
  {
    HeatmapRuntime::UpdatePause pause;
    auto &manager = PvChannelManager::instance();
    QVERIFY(manager.putArrayValue(dataName, expectedData));
    QVERIFY(manager.putValue(xName, 11.0));
    QVERIFY(manager.putValue(yName, 109.0));
    QTRY_COMPARE(heatmap.runtimeValues_, expectedData);
    QTRY_COMPARE(heatmap.runtimeXDimension_, 11);
    QTRY_COMPARE(heatmap.runtimeYDimension_, 109);
  }

  runtime.stop();
}

void TestObserveOnlyControls::recursiveExternalCompositeIncludesAreRejected()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString firstPath =
      directory.filePath(QStringLiteral("first.adl"));
  const QString secondPath =
      directory.filePath(QStringLiteral("second.adl"));

  auto writeCompositeDisplay = [](const QString &path,
                                   const QString &name,
                                   const QString &includedFile) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
      return false;
    }
    const QByteArray contents = QStringLiteral(
        "file { name=\"%1\" version=040004 }\n"
        "display { object { x=0 y=0 width=240 height=160 }"
        " clr=1 bclr=0 }\n"
        "color map { ncolors=2 colors { ffffff, 000000, } }\n"
        "composite {\n"
        "  object { x=10 y=10 width=100 height=80 }\n"
        "  \"composite file\"=\"%2\"\n"
        "}\n").arg(name, includedFile).toLatin1();
    return file.write(contents) == static_cast<qint64>(contents.size());
  };

  QVERIFY(writeCompositeDisplay(firstPath, QStringLiteral("first.adl"),
      QStringLiteral("second.adl")));
  QVERIFY(writeCompositeDisplay(secondPath, QStringLiteral("second.adl"),
      QStringLiteral("first.adl")));

  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(firstPath, &error), qPrintable(error));

  QCOMPARE(window.compositeElements_.size(), 2);
  QVERIFY(window.compositeElements_.constLast()->childWidgets().isEmpty());
  QCOMPARE(window.loadAncestry_,
      QStringList{QFileInfo(firstPath).canonicalFilePath()});
}

void TestObserveOnlyControls::waterfallBufferIsBoundedForHugeWaveforms()
{
  WaterfallPlotElement waterfall;
  waterfall.setHistoryCount(1);
  waterfall.setRuntimeWaveformLength(std::numeric_limits<int>::max());

  QCOMPARE(waterfall.waveformLength(), kWaterfallMaxColumns);
  QCOMPARE(waterfallMaximumColumnsForHistory(waterfall.historyCount()),
      kWaterfallMaxColumns);
  QVERIFY(static_cast<qint64>(waterfall.historyCount())
      * waterfall.waveformLength() <= kWaterfallMaxBufferedValues);

  const double sample = 3.25;
  waterfall.pushWaveform(&sample, 1, 1234, false);
  QCOMPARE(waterfall.bufferedSampleCount(), 1);
  QCOMPARE(waterfall.sampleLength(0), 1);
  QCOMPARE(waterfall.sampleValue(0, 0), sample);
}

void TestObserveOnlyControls::stripChartPreservesSourceTimestamps()
{
  StripChartElement chart;
  chart.setChannel(0, QStringLiteral("source:timestamp"));
  chart.setExecuteMode(true);
  chart.setRuntimeConnected(0, true);
  chart.setRuntimeReadAccessKnown(0, true);
  chart.setRuntimeReadAccess(0, true);
  chart.updateSamplingGeometry(4);

  constexpr qint64 sourceTimestampMs = 1700000000250LL;
  chart.addRuntimeSample(0, 3.25, sourceTimestampMs);
  chart.appendSampleColumn();

  QCOMPARE(chart.sampleCount(), 1);
  QCOMPARE(chart.sampleValue(0, 0), 3.25);
  QCOMPARE(chart.sampleTimestampMs(0), sourceTimestampMs);
}

/* A channel's limits set the width of the Y labels and so of the chart.
 * Sampling must follow that width, or a chart drawn narrower than its
 * sample buffer shows less than its period under the period's labels. */
/* MEDM raises a strip chart pen's upper limit only when both channel limits
 * are 0. A vacuum gauge whose limits are 1e-11 to 1e-9 Torr keeps them; an
 * absolute 1e-9 threshold replaced them with 1e-11 to 1, which drew the
 * trace along the bottom of the chart. */
void TestObserveOnlyControls::stripChartKeepsNarrowChannelLimits()
{
  StripChartElement chart;
  chart.setChannel(0, QStringLiteral("test:strip:vacuum"));
  chart.setChannel(1, QStringLiteral("test:strip:zero"));
  chart.setRuntimeLimits(0, 1e-11, 1e-9);
  chart.setRuntimeLimits(1, 0.0, 0.0);
  QCOMPARE(chart.effectivePenLow(0), 1e-11);
  QCOMPARE(chart.effectivePenHigh(0), 1e-9);
  QCOMPARE(chart.effectivePenLow(1), 0.0);
  QCOMPARE(chart.effectivePenHigh(1), 1.0);
}

void TestObserveOnlyControls::stripChartResamplesWhenLimitsResizeChart()
{
  StripChartElement chart;
  chart.resize(400, 200);
  chart.setChannel(0, QStringLiteral("source:limits"));
  chart.setExecuteMode(true);
  chart.setRuntimeConnected(0, true);
  chart.setRuntimeReadAccessKnown(0, true);
  chart.setRuntimeReadAccess(0, true);
  chart.setRuntimeLimits(0, 0.0, 1.0);
  constexpr qint64 startMs = 1700000000000LL;
  chart.addRuntimeSample(0, 0.5, startMs);
  QVERIFY(chart.maybeAppendSamples(startMs) > 0);
  const int narrowLabelsWidth = chart.chartRect().width();
  QCOMPARE(chart.cachedChartWidth_, narrowLabelsWidth);

  chart.setRuntimeLimits(0, -12345.678, 98765.4321);
  const int wideLabelsWidth = chart.chartRect().width();
  QVERIFY(wideLabelsWidth < narrowLabelsWidth);
  chart.maybeAppendSamples(startMs + 1);
  QCOMPARE(chart.cachedChartWidth_, wideLabelsWidth);
  QCOMPARE(chart.sampleIntervalMs_,
      std::max(chart.periodMilliseconds() / wideLabelsWidth, 10.0));
}

void TestObserveOnlyControls::waveformCopiesAreBounded()
{
  constexpr int payloadSize = kCartesianPlotMaximumVectorElements + 1;
  double *payload = new double[payloadSize];
  for (int i = 0; i < payloadSize; ++i) {
    payload[i] = static_cast<double>(i);
  }

  SharedChannelData data;
  data.isArray = true;
  data.sharedArrayData = std::shared_ptr<const double>(payload,
      std::default_delete<double[]>());
  data.sharedArraySize = payloadSize;

  const QVector<double> tableValues =
      WaveTableRuntime::numericVectorFromSharedData(data, 10000);
  QCOMPARE(tableValues.size(), 10000);
  QCOMPARE(tableValues.constLast(), 9999.0);

  const QVector<double> plotValues = CartesianPlotRuntime::extractValues(
      data, kCartesianPlotMaximumVectorElements);
  QCOMPARE(plotValues.size(), kCartesianPlotMaximumVectorElements);
  QCOMPARE(plotValues.constLast(),
      static_cast<double>(kCartesianPlotMaximumVectorElements - 1));
}

void TestObserveOnlyControls::waveformCountsTrackPayloadLength()
{
  WaveTableElement table;
  table.setExecuteMode(true);
  WaveTableRuntime runtime(&table);
  runtime.start();
  runtime.channelName_ = QStringLiteral("pva://test:waveform");
  SharedChannelData data;
  data.connected = true;
  data.isNumeric = true;
  data.isArray = true;
  data.hasValue = true;
  data.nativeElementCount = 8;
  data.arrayValues = {1, 2, 3, 4, 5, 6, 7, 8};
  runtime.handleChannelData(data);
  QCOMPARE(table.receivedElementCount(), 8L);
  QTRY_COMPARE(table.displayedElementCount(), 8);
  data.arrayValues = {2, 4};
  runtime.handleChannelData(data);
  QCOMPARE(table.receivedElementCount(), 2L);
  QTRY_COMPARE(table.displayedElementCount(), 2);
  data.arrayValues.clear();
  runtime.handleChannelData(data);
  QCOMPARE(table.receivedElementCount(), 0L);
  QTRY_COMPARE(table.displayedElementCount(), 0);
}

void TestObserveOnlyControls::emptyWaveformStatusFitsViewport_data()
{
  QTest::addColumn<int>("layout");
  QTest::addColumn<int>("width");
  QTest::newRow("wide-grid") << int(WaveTableLayout::kGrid) << 820;
  QTest::newRow("narrow-grid") << int(WaveTableLayout::kGrid) << 330;
  QTest::newRow("column") << int(WaveTableLayout::kColumn) << 330;
  QTest::newRow("row") << int(WaveTableLayout::kRow) << 370;
}

void TestObserveOnlyControls::emptyWaveformStatusFitsViewport()
{
  QFETCH(int, layout);
  QFETCH(int, width);
  WaveTableElement table;
  table.setLayoutMode(static_cast<WaveTableLayout>(layout));
  table.setFontSize(10);
  table.setForegroundColor(Qt::black);
  table.setBackgroundColor(Qt::black);
  table.resize(width, 140);
  table.setExecuteMode(true);
  table.show();
  QCoreApplication::processEvents();

  auto *status = table.findChild<QLabel *>(
      QStringLiteral("qtedmWaveTableStatus"));
  QVERIFY2(status, "Empty waveform status needs the viewport width, not one cell");
  QVERIFY(status->isVisible());
  QCOMPARE(status->text(), table.runtimeStatusText());
  QVERIFY(status->text().contains(QStringLiteral("Disconnected")));
  QCOMPARE(status->geometry(), table.viewport()->rect());
  QVERIFY(status->wordWrap());
  QVERIFY(status->heightForWidth(status->width()) <= status->height());
  QCOMPARE(status->palette().color(status->foregroundRole()),
      table.model()->index(0, 0).data(Qt::ForegroundRole).value<QColor>());

  table.horizontalScrollBar()->setValue(table.horizontalScrollBar()->maximum());
  QCoreApplication::processEvents();
  QCOMPARE(status->geometry(), table.viewport()->rect());
  table.setShowHeaders(false);
  QCoreApplication::processEvents();
  QCOMPARE(status->geometry(), table.viewport()->rect());

  table.resize(260, 140);
  QCoreApplication::processEvents();
  QCOMPARE(status->geometry(), table.viewport()->rect());
  QVERIFY(status->heightForWidth(status->width()) <= status->height());

  table.setConnected(true);
  table.setMetadata(6, 64, QStringLiteral("V"), 2);
  table.setSeverity(0);
  QCOMPARE(status->text(), table.runtimeStatusText());
  QVERIFY(status->text().contains(QStringLiteral("native=64")));
  table.setValues({QStringLiteral("1.25"), QStringLiteral("2.5")}, 2);
  QTRY_COMPARE(table.displayedElementCount(), 2);
  QVERIFY(!status->isVisible());
  QCOMPARE(table.cellText(0, layout == int(WaveTableLayout::kColumn) ? 1 : 0),
      QStringLiteral("1.25"));

  table.clearRuntimeState();
  QVERIFY(status->isVisible());
  QCOMPARE(status->text(), table.runtimeStatusText());
  table.setColorMode(TextColorMode::kStatic);
  table.setForegroundColor(Qt::white);
  QCOMPARE(status->palette().color(QPalette::WindowText), QColor(Qt::white));
  QCOMPARE(status->palette().color(QPalette::Window), QColor(Qt::black));
}

void TestObserveOnlyControls::pvaSnapshotsCopySharedArrays()
{
  SharedChannelData data;
  data.hasValue = true;
  data.isArray = true;
  data.isNumeric = true;
  data.sharedArrayData = std::shared_ptr<const double>(
      new double[3]{1.25, 2.5, 3.75}, std::default_delete<double[]>());
  data.sharedArraySize = 3;
  PvaChannelManager::PvaInfoSnapshot snapshot;
  PvaChannelManager::copySnapshotValue(data, snapshot);
  QVERIFY(snapshot.hasValue);
  QVERIFY(snapshot.isArray);
  data.sharedArrayData.reset();
  data.sharedArraySize = 0;
  QCOMPARE(snapshot.arrayValues, QVector<double>({1.25, 2.5, 3.75}));
  PvaChannelManager::copySnapshotValue(data, snapshot);
  QVERIFY(snapshot.hasValue);
  QVERIFY(snapshot.isArray);
  QVERIFY(snapshot.arrayValues.isEmpty());
  data.arrayValues = {4, 5};
  PvaChannelManager::copySnapshotValue(data, snapshot);
  QCOMPARE(snapshot.arrayValues, data.arrayValues);
}

void TestObserveOnlyControls::disconnectedPvaChannelDoesNotDeliverPendingSample()
{
  PvaChannelManager manager;
  PvaChannelManager::PvaChannel channel;
  channel.cachedData.hasValue = true;
  int deliveries = 0;
  PvaChannelManager::Subscriber subscriber;
  subscriber.valueCallback = [&](const SharedChannelData &) { ++deliveries; };
  channel.subscribers.insert(1, subscriber);
  manager.notifySubscribers(&channel, ChannelDeliveryMode::kPassive);
  QCOMPARE(deliveries, 0);
  channel.connected = true;
  manager.notifySubscribers(&channel, ChannelDeliveryMode::kPassive);
  QCOMPARE(deliveries, 1);
}

/* Saving a snapshot used to wait a second for each PV that did not
 * answer, on the thread that draws the displays: twelve seconds here, and
 * minutes for a real display whose IOC is down. All the PVs now share one
 * wait. */
void TestObserveOnlyControls::snapshotOfUnreachablePvsWaitsOnceNotOncePerPv()
{
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::make_shared<DisplayState>());
  QStringList names;
  for (int index = 0; index < 12; ++index) {
    names.append(QStringLiteral("__qtedm_test:no_such_pv:%1").arg(index));
  }

  QVector<PvSnapshotEntry> entries;
  QStringList warnings;
  QElapsedTimer timer;
  timer.start();
  window.captureSnapshotEntries(names, &entries, &warnings);
  const qint64 elapsedMs = timer.elapsed();

  /* One shared wait of two seconds, where there were twelve of one. */
  QVERIFY2(elapsedMs < 5000,
      qPrintable(QStringLiteral("The snapshot took %1 ms").arg(elapsedMs)));

  /* Each unreachable PV is still recorded, as disconnected and without a
   * value, and named in a warning. */
  QCOMPARE(entries.size(), names.size());
  for (const PvSnapshotEntry &entry : entries) {
    QVERIFY(!entry.connected);
    QVERIFY(entry.value.isNull());
  }
  QCOMPARE(warnings.size(), names.size());
}

/* A PV that a display already monitors and cannot reach is known to be
 * unreachable, so the snapshot spends no time on it at all. */
void TestObserveOnlyControls::snapshotDoesNotWaitForPvsTheDisplaysCannotReach()
{
  QStringList names;
  std::vector<SubscriptionHandle> subscriptions;
  for (int index = 0; index < 12; ++index) {
    const QString name =
        QStringLiteral("__qtedm_test:monitored_no_such_pv:%1").arg(index);
    names.append(name);
    subscriptions.push_back(PvChannelManager::instance().subscribe(name,
        DBR_TIME_DOUBLE, 1, [](const SharedChannelData &) {}));
  }
  QCoreApplication::processEvents();

  QElapsedTimer timer;
  timer.start();
  {
    const PvSnapshotChannels channels(names);
    QCOMPARE(channels.createdChannelCount(), 0);
    for (const QString &name : names) {
      QVERIFY(channels.state(name)
          == PvSnapshotChannels::State::kUnreachable);
    }
  }
  QVERIFY2(timer.elapsed() < 500,
      qPrintable(QStringLiteral("Took %1 ms").arg(timer.elapsed())));

  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::make_shared<DisplayState>());
  QVector<PvSnapshotEntry> entries;
  QStringList warnings;
  timer.restart();
  window.captureSnapshotEntries(names, &entries, &warnings);
  QVERIFY2(timer.elapsed() < 500,
      qPrintable(QStringLiteral("Took %1 ms").arg(timer.elapsed())));
  QCOMPARE(entries.size(), names.size());
  subscriptions.clear();
}

/* PV Info waits once for all of an object's PVs. It looked each one up in
 * turn, a second for each that did not answer, with every display frozen:
 * eight seconds for this strip chart. */
void TestObserveOnlyControls::pvInfoWaitsOnceForUnreachablePvs()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile fixture(directory.filePath(QStringLiteral("pv_info_chart.adl")));
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  QByteArray adl =
      "file {\n\tname=\"pv_info_chart.adl\"\n\tversion=030122\n}\n"
      "display {\n\tobject {\n\t\tx=10\n\t\ty=10\n\t\twidth=300\n"
      "\t\theight=200\n\t}\n\tclr=14\n\tbclr=4\n}\n"
      "\"strip chart\" {\n\tobject {\n\t\tx=10\n\t\ty=10\n"
      "\t\twidth=280\n\t\theight=180\n\t}\n\tplotcom {\n\t\tclr=14\n"
      "\t\tbclr=4\n\t}\n\tperiod=60.000000\n";
  QStringList names;
  for (int pen = 0; pen < 8; ++pen) {
    const QString name =
        QStringLiteral("__qtedm_test:pv_info_no_such_pv:%1").arg(pen);
    names.append(name);
    adl += "\tpen[" + QByteArray::number(pen) + "] {\n\t\tchan=\""
        + name.toLatin1() + "\"\n\t\tclr=14\n\t}\n";
  }
  adl += "}\n";
  QCOMPARE(fixture.write(adl), qint64(adl.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();
  DisplayWindow window(palette, palette, font, font,
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture.fileName(), &error), qPrintable(error));
  QCOMPARE(window.stripChartElements_.size(), 1);

  QElapsedTimer timer;
  timer.start();
  const DisplayWindow::PvInfoContent content =
      window.buildPvInfoContent(window.stripChartElements_.first());
  const qint64 elapsedMs = timer.elapsed();
  QVERIFY2(elapsedMs < 3000,
      qPrintable(QStringLiteral("PV Info took %1 ms").arg(elapsedMs)));

  /* Each PV is still listed, as not connected. */
  for (const QString &name : names) {
    QVERIFY2(content.text.contains(name), qPrintable(name));
  }
  QCOMPARE(content.text.count(QStringLiteral("Channel is not connected.")),
      names.size());
}

void TestObserveOnlyControls::snapshotChannelsLeaveOtherProvidersAlone()
{
  auto &soft = SoftPvRegistry::instance();
  const QString softName = QStringLiteral("__test:snapshot_soft");
  soft.registerName(softName, true);
  registeredNames_.append(softName);
  soft.setConnected(softName, true);
  soft.publishValue(softName, 4.25);

  const QStringList names{softName, QStringLiteral("pva://some:pva:name"),
      QStringLiteral("   ")};
  QElapsedTimer timer;
  timer.start();
  const PvSnapshotChannels channels(names);
  QVERIFY(timer.elapsed() < 500);
  QCOMPARE(channels.createdChannelCount(), 0);
  QVERIFY(channels.state(softName)
      == PvSnapshotChannels::State::kNotManaged);
  QVERIFY(channels.state(QStringLiteral("pva://some:pva:name"))
      == PvSnapshotChannels::State::kNotManaged);
  QVERIFY(channels.state(QStringLiteral("never:listed"))
      == PvSnapshotChannels::State::kNotManaged);

  /* The soft PV is still captured, through the path it always took. */
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::make_shared<DisplayState>());
  PvSnapshotEntry entry;
  QVERIFY(window.captureSnapshotEntry(softName, entry, nullptr, &channels));
  QCOMPARE(entry.value.toDouble(), 4.25);
}

namespace {

bool writeTestDisplay(const QString &path, const QByteArray &body)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    return false;
  }
  file.write(
      "file { name=\"test.adl\" version=030120 }\n"
      "display { object { x=0 y=0 width=200 height=120 } clr=1 bclr=4 }\n"
      "\"color map\" { ncolors=5 colors { ffffff, 000000, ff0000, 00ff00,"
      " bbbbbb, } }\n");
  file.write(body);
  return true;
}

}  // namespace

/* A display asked for with -attach (or by a related display button) that
 * is already open with the same macros is brought forward, as in MEDM.
 * QtEDM used to open another copy for every -attach request. */
void TestObserveOnlyControls::attachFindsTheDisplayAlreadyOpen()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString panelPath = directory.filePath(QStringLiteral("panel.adl"));
  const QString otherPath = directory.filePath(QStringLiteral("other.adl"));
  const QByteArray body(
      "text { object { x=10 y=10 width=100 height=20 }\n"
      "  \"basic attribute\" { clr=1 } textix=\"$(P)\" }\n");
  QVERIFY(writeTestDisplay(panelPath, body));
  QVERIFY(writeTestDisplay(otherPath, body));

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  const QHash<QString, QString> sectorOne{
      {QStringLiteral("P"), QStringLiteral("S1:")}};
  const QHash<QString, QString> sectorTwo{
      {QStringLiteral("P"), QStringLiteral("S2:")}};
  DisplayWindow first(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  first.setAttribute(Qt::WA_DeleteOnClose, false);
  DisplayWindow second(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  second.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(first.loadFromFile(panelPath, &error, sectorOne),
      qPrintable(error));
  QVERIFY2(second.loadFromFile(panelPath, &error, sectorTwo),
      qPrintable(error));
  state->displays.append(QPointer<DisplayWindow>(&first));
  state->displays.append(QPointer<DisplayWindow>(&second));

  /* The same file and the same macros: that display, not a new one. */
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, panelPath, sectorOne),
      &first);
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, panelPath, sectorTwo),
      &second);

  /* The file reached by another spelling of its path is the same file. */
  const QString roundabout = directory.path()
      + QStringLiteral("/./panel.adl");
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, roundabout, sectorOne),
      &first);

  /* Other macros, no macros or another file are a different display. */
  const QHash<QString, QString> sectorThree{
      {QStringLiteral("P"), QStringLiteral("S3:")}};
  DisplayWindow *none = nullptr;
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, panelPath, sectorThree),
      none);
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, panelPath, {}), none);
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, otherPath, sectorOne),
      none);
  QCOMPARE(DisplayWindow::findOpenDisplay(*state,
      directory.filePath(QStringLiteral("missing.adl")), sectorOne), none);
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, QString(), sectorOne),
      none);

  /* A related display button does not find the display it is on. */
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, panelPath, sectorOne,
      &first), none);

  /* A display that has been closed is no longer found. */
  state->displays.removeAll(QPointer<DisplayWindow>(&first));
  QCOMPARE(DisplayWindow::findOpenDisplay(*state, panelPath, sectorOne),
      none);
  state->displays.clear();
}

void TestObserveOnlyControls::bringToFrontShowsAHiddenOrMinimizedDisplay()
{
  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);

  QVERIFY(!window.isVisible());
  window.bringToFront();
  QVERIFY(window.isVisible());

  window.showMinimized();
  QCoreApplication::processEvents();
  window.bringToFront();
  QCoreApplication::processEvents();
  QVERIFY(window.isVisible());
  QVERIFY(!window.isMinimized());
}

/* Retry Connections used to leave and re-enter execute mode in every
 * display, which threw away each strip chart's history and rebuilt every
 * widget's connection. It now only looks again for missing PVs. */
void TestObserveOnlyControls::retryConnectionsLeavesDisplaysRunning()
{
  MessageLog::installQtMessageHandler();
  auto &soft = SoftPvRegistry::instance();
  const QString pvName = QStringLiteral("__test:retry_strip");
  soft.registerName(pvName, true);
  registeredNames_.append(pvName);
  soft.setConnected(pvName, true);
  soft.publishValue(pvName, 3.0);

  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("chart.adl"));
  QVERIFY(writeTestDisplay(path,
      "\"strip chart\" { object { x=10 y=10 width=180 height=100 }\n"
      "  plotcom { clr=1 bclr=4 }\n"
      "  period=1.0 units=\"second\"\n"
      "  pen[0] { chan=\"__test:retry_strip\" clr=2 } }\n"));

  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  state->displays.append(QPointer<DisplayWindow>(&window));
  window.show();
  window.enterExecuteMode();
  QTRY_VERIFY(window.executeModeActive_);
  QCOMPARE(window.stripChartRuntimes_.size(), 1);
  StripChartElement *chart = window.stripChartRuntimes_.constBegin().key();
  StripChartRuntime *runtime = window.stripChartRuntimes_.constBegin().value();
  QVERIFY(chart);
  QVERIFY(runtime);
  QTRY_VERIFY_WITH_TIMEOUT(chart->sampleCount() > 0, 5000);
  const int samplesBefore = chart->sampleCount();

  const quint64 before = MessageLog::lastSequence();
  window.retryChannelConnections();
  QCoreApplication::processEvents();

  /* The same display, still running, with the same strip chart runtime
   * and all the samples it had. */
  QVERIFY(window.executeModeActive_);
  QCOMPARE(window.stripChartRuntimes_.size(), 1);
  QCOMPARE(window.stripChartRuntimes_.constBegin().value(), runtime);
  QVERIFY(chart->sampleCount() >= samplesBefore);

  /* The operator is told what happened. */
  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(before);
  QCOMPARE(entries.size(), 1);
  QVERIFY2(entries.at(0).text.startsWith(
      QStringLiteral("Retry Connections: ")), qPrintable(entries.at(0).text));

  window.leaveExecuteMode();
  state->displays.clear();
}

void TestObserveOnlyControls::retrySearchesAgainOnlyForDisconnectedChannels()
{
  auto &manager = PvChannelManager::instance();
  const int alreadyMissing = manager.retryDisconnectedChannels();

  QStringList names;
  std::vector<SubscriptionHandle> subscriptions;
  for (int index = 0; index < 3; ++index) {
    const QString name =
        QStringLiteral("__qtedm_test:retry_no_such_pv:%1").arg(index);
    names.append(name);
    subscriptions.push_back(manager.subscribe(name, DBR_TIME_DOUBLE, 1,
        [](const SharedChannelData &) {}));
  }
  QCoreApplication::processEvents();

  /* Each missing channel is searched for again, each time it is asked. */
  QCOMPARE(manager.retryDisconnectedChannels(), alreadyMissing + 3);
  QCOMPARE(manager.retryDisconnectedChannels(), alreadyMissing + 3);

  /* They are still the displays' channels. */
  for (const QString &name : names) {
    bool monitored = false;
    QVERIFY(!SharedChannelManager::instance().connectedChannelId(name,
        &monitored));
    QVERIFY(monitored);
  }

  /* Giving them up afterwards releases the replacement channels. */
  subscriptions.clear();
  QCoreApplication::processEvents();
  QCOMPARE(manager.retryDisconnectedChannels(), alreadyMissing);
}

/* A write that is asked for and not made used to end in a line on stderr,
 * which no operator sees. It is now an important message, with the PV,
 * the value and the reason, as MEDM's "ca_put failed" is. */
void TestObserveOnlyControls::failedWriteIsReportedAsImportantWithItsReason()
{
  MessageLog::installQtMessageHandler();
  const quint64 before = MessageLog::lastSequence();
  const QString name = QStringLiteral("__qtedm_test:no_such_pv:write");

  QVERIFY(!PvChannelManager::instance().putValue(name, 3.5, false));

  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(before);
  QCOMPARE(entries.size(), 1);
  QVERIFY(entries.at(0).priority == MessageLog::Priority::kImportant);
  QCOMPARE(entries.at(0).text, QStringLiteral(
      "Write of 3.5 to __qtedm_test:no_such_pv:write failed: "
      "the channel is not connected"));

  /* The other kinds of value report the same way. */
  const quint64 beforeString = MessageLog::lastSequence();
  QVERIFY(!PvChannelManager::instance().putValue(name,
      QStringLiteral("OPEN"), false));
  const QVector<MessageLog::Entry> stringEntries =
      MessageLog::entriesAfter(beforeString);
  QCOMPARE(stringEntries.size(), 1);
  QVERIFY(stringEntries.at(0).priority == MessageLog::Priority::kImportant);
  QVERIFY2(stringEntries.at(0).text.contains(QStringLiteral(
      "Write of OPEN to __qtedm_test:no_such_pv:write failed")),
      qPrintable(stringEntries.at(0).text));
}

/* Observe-only mode refuses writes on purpose: listed, but not a reason to
 * bring the Message Window forward. */
void TestObserveOnlyControls::blockedObserveOnlyWriteIsListedWithoutRaising()
{
  MessageLog::installQtMessageHandler();
  PvChannelManager::instance().setObserveOnly(true);
  const quint64 before = MessageLog::lastSequence();

  QVERIFY(!PvChannelManager::instance().putValue(
      QStringLiteral("__qtedm_test:observe_only:write"), 7.0, false));

  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(before);
  QCOMPARE(entries.size(), 1);
  QVERIFY(entries.at(0).priority == MessageLog::Priority::kNormal);
  QCOMPARE(entries.at(0).text, QStringLiteral(
      "Write of 7 to __qtedm_test:observe_only:write blocked: "
      "QtEDM is observe-only"));
}

void TestObserveOnlyControls::successfulWriteReportsNothing()
{
  MessageLog::installQtMessageHandler();
  auto &soft = SoftPvRegistry::instance();
  const QString name = QStringLiteral("__test:write_ok");
  soft.registerName(name, true);
  registeredNames_.append(name);
  soft.setConnected(name, true);
  soft.publishValue(name, 1.0);
  const quint64 before = MessageLog::lastSequence();

  QVERIFY(PvChannelManager::instance().putValue(name, 2.0, false));

  QCOMPARE(MessageLog::entriesAfter(before).size(), 0);
}

void TestObserveOnlyControls::captureSkipsConnectedPvWithoutSample()
{
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::make_shared<DisplayState>());
  auto &soft = SoftPvRegistry::instance();
  const QString name = QStringLiteral("__test:awaiting_sample");
  soft.registerName(name, true);
  registeredNames_.append(name);
  soft.setConnected(name, true);
  PvSnapshotEntry entry;
  QString warning;
  QVERIFY(!window.captureSnapshotEntry(name, entry, &warning));
  QVERIFY(!warning.isEmpty());
  soft.publishValue(name, 4.25);
  QVERIFY(window.captureSnapshotEntry(name, entry, nullptr));
  QCOMPARE(entry.value.toDouble(), 4.25);
  soft.setConnected(name, false);
  QVERIFY(window.captureSnapshotEntry(name, entry, nullptr));
  QVERIFY(!entry.connected);
  QVERIFY(entry.value.isNull());
}

void TestObserveOnlyControls::shellCommandsDoNotBlockTheGuiThread()
{
  if (qEnvironmentVariableIntValue("QTEDM_TEST_RESTRICTED") == 1) {
    QSKIP("Restricted tests do not execute external shell commands.");
  }
  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);

#ifdef Q_OS_WIN
  const QString command = QStringLiteral("ping -n 2 127.0.0.1");
#else
  const QString command = QStringLiteral("sleep 1");
#endif
  QElapsedTimer elapsed;
  elapsed.start();
  window.runShellCommand(command);
  QVERIFY2(elapsed.elapsed() < 500,
      "Shell command execution blocked the GUI thread");

  QProcess *process = window.findChild<QProcess *>();
  QVERIFY(process);
  QVERIFY(process->state() == QProcess::Running
      || process->waitForStarted(1000));
  process->kill();
  QVERIFY(process->waitForFinished(3000));
}

void TestObserveOnlyControls::shellCommandsOutliveTheirDisplay()
{
  if (qEnvironmentVariableIntValue("QTEDM_TEST_RESTRICTED") == 1) {
    QSKIP("Restricted tests do not execute external shell commands.");
  }
  /* MEDM's commands carry on when the display that started them closes.
   * A QProcess deleted with its display would kill the command. */
  const QString name = QStringLiteral("qtedmShellCommand");
  QPointer<QProcess> process;
  {
    auto state = std::make_shared<DisplayState>();
    DisplayWindow window(QApplication::palette(), QApplication::palette(),
        QApplication::font(), QApplication::font(), state);
    window.setAttribute(Qt::WA_DeleteOnClose, false);
#ifdef Q_OS_WIN
    window.runShellCommand(QStringLiteral("ping -n 30 127.0.0.1"));
#else
    window.runShellCommand(QStringLiteral("sleep 30"));
#endif
    process = window.findChild<QProcess *>(name);
    QVERIFY(process);
    QVERIFY(process->state() == QProcess::Running
        || process->waitForStarted(1000));
  }
  QVERIFY2(process, "The command's process was deleted with its display");
  QCOMPARE(process->state(), QProcess::Running);
  QCOMPARE(process->parent(), static_cast<QObject *>(qApp));
  process->kill();
  QVERIFY(process->waitForFinished(3000));
  /* A finished command deletes its own QProcess. */
  QTRY_VERIFY(!process);
}

void TestObserveOnlyControls::observeOnlyBlocksShellCommands()
{
  auto state = std::make_shared<DisplayState>();
  state->observeOnly = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.runShellCommand(QStringLiteral("echo blocked"));
  QVERIFY(window.findChildren<QProcess *>().isEmpty());
}

void TestObserveOnlyControls::shellCommandMacroChecksUseSubstitutionSites()
{
  /* Observe-only mode stops an accepted command in runShellCommand, so no
   * command runs. A command the macro check refuses shows a message. */
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("shell.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray contents =
      "file { name=\"shell.adl\" version=030122 }\n"
      "display { object { width=200 height=100 } }\n"
      "\"shell command\" { object { x=0 y=0 width=60 height=20 }\n"
      "  command[0] { label=\"$(L)\" name=\"echo $(M)\" }\n"
      "  command[1] { name=\"date +%T\" }\n"
      "  command[2] { name=\"caget '$(P)Pos:X-I'\" args=\"$(P)Pos:Y-I\" }\n"
      "  clr=14 bclr=4 }\n";
  QCOMPARE(file.write(contents), qint64(contents.size()));
  file.close();

  enum Outcome { kLoadFailed, kStarted, kAccepted, kRefused };
  const auto activate = [&path](const QHash<QString, QString> &macros,
      int index, ShellCommandEntry *loaded = nullptr,
      const QString &editedCommand = QString()) {
    auto state = std::make_shared<DisplayState>();
    state->observeOnly = true;
    DisplayWindow window(QApplication::palette(), QApplication::palette(),
        QApplication::font(), QApplication::font(), state);
    window.setAttribute(Qt::WA_DeleteOnClose, false);
    QString error;
    if (!window.loadFromFile(path, &error, macros)
        || window.shellCommandElements_.size() != 1) {
      return kLoadFailed;
    }
    ShellCommandElement *element = window.shellCommandElements_.first();
    if (!editedCommand.isNull()) {
      element->setEntryCommand(index, editedCommand);
    }
    if (loaded) {
      *loaded = element->entry(index);
    }
    window.enterExecuteMode();
    window.handleShellCommandActivation(element, index, Qt::NoModifier);
    if (!window.findChildren<QProcess *>().isEmpty()) {
      return kStarted;
    }
    return window.findChild<QMessageBox *>(
        QStringLiteral("qtedmShellCommandBlocked")) ? kRefused : kAccepted;
  };

  /* Escapes in a macro value are not decoded, so shell syntax hidden in
   * them reaches the check unchanged (F-001). */
  ShellCommandEntry entry;
  for (const QString &value : {QStringLiteral("a\\;touch x"),
           QStringLiteral("a$(id)"),
           QStringLiteral("a\";touch x")}) {
    QCOMPARE(activate({{QStringLiteral("M"), value}}, 0, &entry), kRefused);
    QCOMPARE(entry.command, QStringLiteral("echo ") + value);
  }
  const QString hexEscape = QStringLiteral("a\\x3btouch x");
#ifdef Q_OS_WIN
  /* cmd.exe preserves this literal path-like sequence; it does not decode
   * a backslash-x escape into a semicolon. */
  QCOMPARE(activate({{QStringLiteral("M"), hexEscape}}, 0, &entry), kAccepted);
#else
  QCOMPARE(activate({{QStringLiteral("M"), hexEscape}}, 0, &entry), kRefused);
#endif
  QCOMPARE(entry.command, QStringLiteral("echo ") + hexEscape);
  QVERIFY(activate({{QStringLiteral("M"), QStringLiteral("C:\\temp")}}, 0,
      &entry) != kLoadFailed);
  QCOMPARE(entry.command, QStringLiteral("echo C:\\temp"));
  QCOMPARE(activate({{QStringLiteral("M"), QStringLiteral("S35:current")}}, 0),
      kAccepted);

  /* A quote in a macro value cannot add elements to the display. */
  const QString injectedLabel = QStringLiteral(
      "x\" } command[3] { name=\"touch injected");
  QCOMPARE(activate({{QStringLiteral("L"), injectedLabel},
      {QStringLiteral("M"), QStringLiteral("ok")}}, 3, &entry), kAccepted);
  QVERIFY(entry.command.isEmpty());
  QCOMPARE(activate({{QStringLiteral("L"), injectedLabel}}, 0, &entry),
      kAccepted);
  QCOMPARE(entry.label, injectedLabel);

  /* Macros the command does not use never block it, and quoted values may
   * contain characters such as braces (F-002). */
  QCOMPARE(activate({{QStringLiteral("EGU"), QStringLiteral("%")},
      {QStringLiteral("OPT"), QStringLiteral("-e")}}, 1), kAccepted);
#ifndef Q_OS_WIN
  QCOMPARE(activate({{QStringLiteral("P"),
      QStringLiteral("SR:C01-BI{BPM:1}")}}, 2), kAccepted);
#endif
  QCOMPARE(activate({{QStringLiteral("P"), QStringLiteral("SR{a,-rf}")}}, 2),
      kRefused);

  /* An edited command no longer records where macros went, so every macro
   * value it contains is checked. */
  QCOMPARE(activate({{QStringLiteral("M"), QStringLiteral("ok")},
      {QStringLiteral("EGU"), QStringLiteral("%")}}, 0, &entry,
      QStringLiteral("date +%T")), kRefused);
  QVERIFY(!entry.macroUsesKnown);
  QCOMPARE(activate({{QStringLiteral("M"), QStringLiteral("ok")}}, 0, &entry,
      QStringLiteral("echo ok")), kAccepted);
}

void TestObserveOnlyControls::auditLogCodecRoundTripsEscapedFields()
{
  const QStringList expected{
      QStringLiteral("2026-08-21T12:34:56"),
      QStringLiteral("operator"),
      QStringLiteral("Text|Entry"),
      QStringLiteral("test:pv"),
      QStringLiteral("value|with\\slashes\nand\rreturns"),
      QStringLiteral("/tmp/a|b\\display.adl")};
  QStringList encoded;
  for (const QString &field : expected) {
    encoded.append(AuditLogger::encodeLogField(field));
  }

  QStringList decoded;
  QVERIFY(AuditLogger::decodeLogRecord(
      encoded.join(QLatin1Char('|')), &decoded));
  QCOMPARE(decoded, expected);

  /* Older writers escaped value pipes but did not escape pipes in the
   * trailing display field.  Preserve that recoverable case. */
  QVERIFY(AuditLogger::decodeLogRecord(
      QStringLiteral("time|user|widget|pv|a\\|b|/tmp/a|b.adl"),
      &decoded));
  QCOMPARE(decoded.size(), 6);
  QCOMPARE(decoded.at(4), QStringLiteral("a|b"));
  QCOMPARE(decoded.at(5), QStringLiteral("/tmp/a|b.adl"));

  QVERIFY(AuditLogger::decodeLogRecord(
      QStringLiteral("time|user|widget|pv|value|C:\\new\\display.adl"),
      &decoded));
  QCOMPARE(decoded.at(5), QStringLiteral("C:\\new\\display.adl"));

  QVERIFY(!AuditLogger::decodeLogRecord(
      QStringLiteral("not|enough|fields"), &decoded));
}

void TestObserveOnlyControls::findPvIncludesEverySafetyControlFamily()
{
  const QString fixture =
      QFINDTESTDATA("../../tests/test_QtEDMSafetyControls.adl");
  QVERIFY2(!fixture.isEmpty(), "Safety-controls ADL fixture was not found");

  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture, &error), qPrintable(error));
  state->displays.append(&window);
  state->activeDisplay = &window;

  FindPvDialog dialog(QApplication::palette(), QApplication::font(), state);
  auto *searchEdit = dialog.findChild<QLineEdit *>();
  auto *results = dialog.findChild<QListWidget *>();
  QVERIFY(searchEdit);
  QVERIFY(results);

  searchEdit->setText(QStringLiteral("led:test:discrete"));
  QVERIFY(QMetaObject::invokeMethod(&dialog, "handleSearchClicked",
      Qt::DirectConnection));
  QCOMPARE(results->count(), 1);
  QVERIFY2(results->item(0)->text().contains(
      QStringLiteral("Multi-State Symbol")),
      qPrintable(results->item(0)->text()));

  searchEdit->setText(QStringLiteral("led:test:binary_live"));
  QVERIFY(QMetaObject::invokeMethod(&dialog, "handleSearchClicked",
      Qt::DirectConnection));
  QCOMPARE(results->count(), 1);
  QVERIFY2(results->item(0)->text().contains(QStringLiteral("Toggle")),
      qPrintable(results->item(0)->text()));

  searchEdit->setText(QStringLiteral("sp:test:compact:setpoint"));
  QVERIFY(QMetaObject::invokeMethod(&dialog, "handleSearchClicked",
      Qt::DirectConnection));
  QCOMPARE(results->count(), 1);
  QVERIFY2(results->item(0)->text().contains(QStringLiteral("Spin Box")),
      qPrintable(results->item(0)->text()));

  state->displays.removeAll(&window);
  state->activeDisplay.clear();
}

void TestObserveOnlyControls::findPvIncludesRuleOnlyWidgets()
{
  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);

  auto *shellCommand = new ShellCommandElement(window.displayArea_);
  auto *relatedDisplay = new RelatedDisplayElement(window.displayArea_);
  window.shellCommandElements_.append(shellCommand);
  window.relatedDisplayElements_.append(relatedDisplay);

  auto rulesForChannel = [](const QString &channel) {
    QtedmPropertyRule rule;
    rule.id = QStringLiteral("visible_rule");
    rule.expression = QStringLiteral("A>0");
    rule.inputs = {{QLatin1Char('A'), channel,
        QtedmRuleInputType::kNumber}};
    QtedmRuleSet rules;
    rules.rules.append(rule);
    return rules;
  };
  const QString shellPv = QStringLiteral("rule:shell");
  const QString relatedPv = QStringLiteral("rule:related");
  window.propertyRuleSets_.insert(shellCommand, rulesForChannel(shellPv));
  window.propertyRuleSets_.insert(relatedDisplay, rulesForChannel(relatedPv));

  const QList<QWidget *> widgets = window.findPvWidgets();
  QVERIFY(widgets.contains(shellCommand));
  QVERIFY(widgets.contains(relatedDisplay));
  QCOMPARE(window.channelsForWidget(shellCommand), QStringList{shellPv});
  QCOMPARE(window.channelsForWidget(relatedDisplay), QStringList{relatedPv});
}

void TestObserveOnlyControls::readOnlyPvInfoPickFindsSafetyControls()
{
  auto &soft = SoftPvRegistry::instance();
  auto registerNumeric = [this, &soft](const QString &name, double value,
                             double low, double high, short precision) {
    soft.registerName(name, true);
    registeredNames_.append(name);
    soft.setConnected(name, true);
    soft.setControlInfo(name, low, high, precision);
    soft.publishValue(name, value);
  };
  registerNumeric(QStringLiteral("led:test:discrete"), 2.0, 0.0, 10.0, 0);
  registerNumeric(QStringLiteral("led:test:binary_live"), 0.0, 0.0, 1.0, 0);
  registerNumeric(QStringLiteral("sp:test:compact:setpoint"), 42.0,
      -10.0, 100.0, 2);
  registerNumeric(QStringLiteral("mb:stat:01"), 0.0, 0.0, 1.0, 0);

  const QString fixture =
      QFINDTESTDATA("../../tests/test_QtEDMSafetyControls.adl");
  QVERIFY2(!fixture.isEmpty(), "Safety-controls ADL fixture was not found");

  PvChannelManager::instance().setObserveOnly(true);
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  state->observeOnly = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixture, &error), qPrintable(error));
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();

  MessageButtonElement *toggle = nullptr;
  SetpointControlElement *spinbox = nullptr;
  LedMonitorElement *symbol = nullptr;
  for (QWidget *widget : window.findChildren<QWidget *>()) {
    if (auto *candidate = dynamic_cast<MessageButtonElement *>(widget);
        candidate && candidate->isQtedmToggle()) {
      toggle = candidate;
    } else if (auto *candidate =
                   dynamic_cast<SetpointControlElement *>(widget);
               candidate && candidate->isQtedmSpinBox()) {
      spinbox = candidate;
    } else if (auto *candidate = dynamic_cast<LedMonitorElement *>(widget);
               candidate && candidate->isQtedmSymbol()) {
      symbol = candidate;
    }
  }
  QVERIFY(toggle);
  QVERIFY(spinbox);
  QVERIFY(symbol);

  auto *toggleButton = toggle->findChild<QPushButton *>();
  auto *incrementButton = spinbox->findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxIncrementButton"));
  QVERIFY(toggleButton);
  QVERIFY(incrementButton);
  QTRY_VERIFY(!toggleButton->isEnabled());
  QTRY_VERIFY(!incrementButton->isEnabled());

  window.startPvInfoPickMode();
  QVERIFY(window.isPvInfoPickingActive());
  QString text = pickPvInfoText(&window, toggleButton);
  QVERIFY2(text.contains(QStringLiteral("Object: Toggle")),
      qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("led:test:binary_live")),
      qPrintable(text));

  window.startPvInfoPickMode();
  QVERIFY(window.isPvInfoPickingActive());
  text = pickPvInfoText(&window, incrementButton);
  QVERIFY2(text.contains(QStringLiteral("Object: Spin Box")),
      qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("sp:test:compact:setpoint")),
      qPrintable(text));

  window.startPvInfoPickMode();
  QVERIFY(window.isPvInfoPickingActive());
  text = pickPvInfoText(&window, symbol);
  QVERIFY2(text.contains(QStringLiteral("Object: Multi-State Symbol")),
      qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("led:test:discrete")),
      qPrintable(text));

  const QString messageFixture =
      QFINDTESTDATA("../../tests/test_MessageButton.adl");
  QVERIFY2(!messageFixture.isEmpty(),
      "Message Button ADL fixture was not found");
  DisplayWindow messageWindow(QApplication::palette(),
      QApplication::palette(), QApplication::font(), QApplication::font(),
      state);
  messageWindow.setAttribute(Qt::WA_DeleteOnClose, false);
  error.clear();
  QVERIFY2(messageWindow.loadFromFile(messageFixture, &error),
      qPrintable(error));
  messageWindow.show();
  messageWindow.enterExecuteMode();
  QCoreApplication::processEvents();

  MessageButtonElement *message = nullptr;
  for (QWidget *widget : messageWindow.findChildren<QWidget *>()) {
    if (auto *candidate = dynamic_cast<MessageButtonElement *>(widget);
        candidate && candidate->channel() == QStringLiteral("mb:stat:01")) {
      message = candidate;
      break;
    }
  }
  QVERIFY(message);
  auto *messageButton = message->findChild<QPushButton *>();
  QVERIFY(messageButton);
  QTRY_VERIFY(!messageButton->isEnabled());

  messageWindow.startPvInfoPickMode();
  QVERIFY(messageWindow.isPvInfoPickingActive());
  text = pickPvInfoText(&messageWindow, messageButton);
  QVERIFY2(text.contains(QStringLiteral("Object: Message Button")),
      qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("mb:stat:01")),
      qPrintable(text));

}

void TestObserveOnlyControls::embeddedDisplayTraversalKeepsSoftPvsLocal()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString pvName = QStringLiteral("__qtedm:embedded:expression");
  const QString childPath = directory.filePath(QStringLiteral("child.adl"));
  const QString parentPath = directory.filePath(QStringLiteral("parent.adl"));

  QFile childFile(childPath);
  QVERIFY(childFile.open(QIODevice::WriteOnly | QIODevice::Text));
  const QString childText = QStringLiteral(
      "file { name=\"child.adl\" version=040004 }\n"
      "display { object { x=0 y=0 width=240 height=160 } clr=1 bclr=0 }\n"
      "color map { ncolors=2 colors { ffffff, 000000, } }\n"
      "meter {\n"
      "  object { x=20 y=20 width=80 height=80 }\n"
      "  monitor { chan=\"%1\" clr=1 bclr=0 }\n"
      "  limits { loprDefault=0 hoprDefault=10 precDefault=1 }\n"
      "}\n"
      "expression_channel {\n"
      "  object { x=130 y=20 width=80 height=40 }\n"
      "  variable=\"%1\" calc=\"1\" initialValue=1\n"
      "}\n").arg(pvName);
  const QByteArray childAdl = childText.toUtf8();
  QCOMPARE(childFile.write(childAdl), qint64(childAdl.size()));
  childFile.close();

  QFile parentFile(parentPath);
  QVERIFY(parentFile.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray parentAdl =
      "file { name=\"parent.adl\" version=040004 }\n"
      "display { object { x=0 y=0 width=300 height=220 } clr=1 bclr=0 }\n"
      "color map { ncolors=2 colors { ffffff, 000000, } }\n"
      "qtedm_tabbed_display {\n"
      "  object { x=10 y=10 width=280 height=200 }\n"
      "  mode=\"tabs\" active_page=\"child\"\n"
      "  page { id=\"child\" label=\"Child\" display=\"child.adl\""
      " keepAlive=\"true\" }\n"
      "}\n";
  QCOMPARE(parentFile.write(parentAdl), qint64(parentAdl.size()));
  parentFile.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(parentPath, &error), qPrintable(error));
  state->displays.append(&window);
  state->activeDisplay = &window;
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();

  QCOMPARE(window.tabbedDisplayElements_.size(), 1);
  TabbedDisplayElement *tabbed = window.tabbedDisplayElements_.front();
  QVERIFY(tabbed);
  QTRY_VERIFY(tabbed->pageContent(0));
  QObject *childObject = tabbed->pageContent(0)
      ->property("_qtedmChildDisplay").value<QObject *>();
  auto *child = dynamic_cast<DisplayWindow *>(childObject);
  QVERIFY(child);
  QTRY_VERIFY(child->executeModeActive_);

  SoftPvInfoSnapshot snapshot;
  QTRY_VERIFY(SoftPvRegistry::instance().infoSnapshot(pvName, snapshot));
  QTRY_COMPARE(snapshot.producerCount, 1);
  QTRY_VERIFY(snapshot.subscriberCount >= 1);

  FindPvDialog dialog(QApplication::palette(), QApplication::font(), state);
  auto *searchEdit = dialog.findChild<QLineEdit *>();
  auto *results = dialog.findChild<QListWidget *>();
  QVERIFY(searchEdit);
  QVERIFY(results);
  searchEdit->setText(pvName);
  QVERIFY(QMetaObject::invokeMethod(&dialog, "handleSearchClicked",
      Qt::DirectConnection));
  QVERIFY(results->count() >= 2);

  QCOMPARE(child->meterElements_.size(), 1);
  MeterElement *meter = child->meterElements_.front();
  QVERIFY(meter);
  QTest::mousePress(meter, Qt::MiddleButton, Qt::NoModifier,
      meter->rect().center());
  QTRY_VERIFY(child->executeDragTooltipVisible_);
  QCOMPARE(child->executeDragTooltipText_, pvName);
  QTest::mouseRelease(meter, Qt::MiddleButton, Qt::NoModifier,
      meter->rect().center());
  QTRY_VERIFY(!child->executeDragTooltipVisible_);
  QVERIFY(!child->executeDragPending_);

  auto menuShown = std::make_shared<bool>(false);
  QTimer::singleShot(0, [menuShown]() {
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if (!menu) {
      return;
    }
    *menuShown = menu->objectName()
        == QStringLiteral("executeModeContextMenu");
    menu->close();
  });
  QTest::mouseClick(meter, Qt::RightButton, Qt::NoModifier,
      meter->rect().center());
  QCoreApplication::processEvents();
  QVERIFY(*menuShown);

  window.retryChannelConnections();
  QCoreApplication::processEvents();
  QTRY_VERIFY(tabbed->pageContent(0));
  childObject = tabbed->pageContent(0)
      ->property("_qtedmChildDisplay").value<QObject *>();
  child = dynamic_cast<DisplayWindow *>(childObject);
  QVERIFY(child);
  QTRY_VERIFY(child->executeModeActive_);
  QTRY_VERIFY(SoftPvRegistry::instance().infoSnapshot(pvName, snapshot));
  QTRY_VERIFY(snapshot.subscriberCount >= 1);

  window.leaveExecuteMode();
  state->displays.removeAll(&window);
  state->activeDisplay.clear();
  QCoreApplication::processEvents();
}

void TestObserveOnlyControls::sliderTrackEnclosesHandle_data()
{
  QTest::addColumn<int>("direction");
  QTest::addColumn<double>("value");
  QTest::addColumn<int>("length");
  for (auto direction : {BarDirection::kRight, BarDirection::kLeft,
           BarDirection::kUp, BarDirection::kDown}) {
    for (double value : {0.0, 50.0, 100.0}) {
      for (int length : {60, 200, 500}) {
        const QByteArray name = QStringLiteral("direction-%1-value-%2-size-%3")
            .arg(static_cast<int>(direction)).arg(value).arg(length).toLatin1();
        QTest::newRow(name.constData())
            << static_cast<int>(direction) << value << length;
      }
    }
  }
}

void TestObserveOnlyControls::sliderTrackEnclosesHandle()
{
  QFETCH(int, direction);
  QFETCH(double, value);
  QFETCH(int, length);
  SliderElement slider;
  const auto orientation = static_cast<BarDirection>(direction);
  const bool vertical = orientation == BarDirection::kUp
      || orientation == BarDirection::kDown;
  slider.resize(vertical ? QSize(40, length) : QSize(length, 40));
  slider.setDirection(orientation);
  slider.setLabel(MeterLabel::kNone);
  const QColor background(160, 160, 160);
  slider.setBackgroundColor(background);
  slider.setChannel(QStringLiteral("test:slider:geometry"));
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeValue(value);
  QImage rendered(slider.size(), QImage::Format_ARGB32);
  rendered.fill(Qt::transparent);
  slider.render(&rendered);

  /* The thumb's outer edges reach 3 and length-4 at the limits. The
   * recessed track border must remain visible just outside those edges,
   * including when the thumb is at the opposite limit or in the middle. */
  for (int end : {2, length - 3}) {
    const QPoint point = vertical ? QPoint(20, end) : QPoint(end, 20);
    QVERIFY2(rendered.pixelColor(point) != background,
        "Track must extend beyond the entire handle at both limits");
  }
}

void TestObserveOnlyControls::shortSliderDrawsAndDrags_data()
{
  QTest::addColumn<int>("direction");
  QTest::addColumn<QSize>("size");
  for (int length : {20, 30, 36}) {
    const QByteArray right = QStringLiteral("right-%1").arg(length).toLatin1();
    QTest::newRow(right.constData())
        << int(BarDirection::kRight) << QSize(length, 20);
    const QByteArray up = QStringLiteral("up-%1").arg(length).toLatin1();
    QTest::newRow(up.constData())
        << int(BarDirection::kUp) << QSize(20, length);
  }
}

/* MEDM draws and moves the thumb of an XmScale shorter than the thumb.
 * Such a slider must not draw nothing and ignore the mouse. */
void TestObserveOnlyControls::shortSliderDrawsAndDrags()
{
  QFETCH(int, direction);
  QFETCH(QSize, size);
  SliderElement slider;
  slider.resize(size);
  slider.setDirection(static_cast<BarDirection>(direction));
  slider.setLabel(MeterLabel::kNone);
  const QColor background(160, 160, 160);
  slider.setBackgroundColor(background);
  slider.setChannel(QStringLiteral("test:slider:short"));
  slider.setLimits(PvLimits{});
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, 10.0);
  slider.setRuntimeValue(5.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();

  QImage rendered(slider.size(), QImage::Format_ARGB32);
  rendered.fill(Qt::transparent);
  slider.render(&rendered);
  int drawn = 0;
  for (int y = 0; y < rendered.height(); ++y) {
    for (int x = 0; x < rendered.width(); ++x) {
      if (rendered.pixelColor(x, y) != background) {
        ++drawn;
      }
    }
  }
  QVERIFY2(drawn > 0, "A short slider must draw its scale");

  const bool vertical = direction == int(BarDirection::kUp);
  const QPoint center(size.width() / 2, size.height() / 2);
  const QPoint end = vertical ? QPoint(center.x(), 0)
                              : QPoint(size.width() - 1, center.y());
  QTest::mousePress(&slider, Qt::LeftButton, Qt::NoModifier, center);
  QTest::mouseMove(&slider, end);
  QTest::mouseRelease(&slider, Qt::LeftButton, Qt::NoModifier, end);
  QVERIFY2(!writes.isEmpty(), "Dragging a short slider's thumb must write");
  QVERIFY(writes.last() > 5.0);
}

/* As MEDM's limitsAttributeInit(), a slider, wheel switch, or scale monitor
 * created in the editor takes its limits and precision from the channel,
 * so it is saved without default sources and reopens the same way. */
void TestObserveOnlyControls::newValuatorsTakeChannelLimits()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.createSliderElement(QRect(10, 10, 120, 30));
  window.createWheelSwitchElement(QRect(10, 50, 120, 40));
  window.createScaleMonitorElement(QRect(10, 100, 120, 40));
  QCOMPARE(window.sliderElements_.size(), 1);
  QCOMPARE(window.wheelSwitchElements_.size(), 1);
  QCOMPARE(window.scaleMonitorElements_.size(), 1);
  const auto channelSources = [](const PvLimits &limits) {
    return limits.lowSource == PvLimitSource::kChannel
        && limits.highSource == PvLimitSource::kChannel
        && limits.precisionSource == PvLimitSource::kChannel;
  };
  QVERIFY(channelSources(window.sliderElements_.first()->limits()));
  QVERIFY(channelSources(window.wheelSwitchElements_.first()->limits()));
  QVERIFY(channelSources(window.scaleMonitorElements_.first()->limits()));

  const QString path = directory.filePath(QStringLiteral("new.adl"));
  QVERIFY(window.writeAdlFile(path));
  QFile saved(path);
  QVERIFY(saved.open(QIODevice::ReadOnly | QIODevice::Text));
  const QByteArray contents = saved.readAll();
  QVERIFY2(!contents.contains("Src="), contents.constData());

  DisplayWindow reopened(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  reopened.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(reopened.loadFromFile(path, &error), qPrintable(error));
  QCOMPARE(reopened.sliderElements_.size(), 1);
  QVERIFY(channelSources(reopened.sliderElements_.first()->limits()));
  QVERIFY(channelSources(reopened.wheelSwitchElements_.first()->limits()));
  QVERIFY(channelSources(reopened.scaleMonitorElements_.first()->limits()));
}

void TestObserveOnlyControls::sliderTroughClicks_data()
{
  QTest::addColumn<int>("direction");
  QTest::addColumn<int>("label");
  QTest::addColumn<QSize>("size");
  QTest::addColumn<QPoint>("point");
  QTest::addColumn<double>("low");
  QTest::addColumn<double>("high");
  QTest::addColumn<double>("value");
  QTest::addColumn<double>("increment");
  QTest::addColumn<double>("delta");

  /* liRf.adl's K4 slider and its live display limits. Its remaining
   * trough near 8.4 lies beyond the thumb center's travel rectangle. As in
   * MEDM, the trough is the bottom half of a horizontal limits slider. */
  QTest::newRow("K4-phase-above-8")
      << int(BarDirection::kRight) << int(MeterLabel::kLimits)
      << QSize(160, 24) << QPoint(156, 18)
      << -1.5 << 10.0 << 8.4 << 0.05 << 0.05;
  QTest::newRow("K5-phase")
      << int(BarDirection::kRight) << int(MeterLabel::kLimits)
      << QSize(165, 25) << QPoint(161, 18)
      << -200.0 << 200.0 << 160.0 << 0.2 << 0.2;

  for (auto direction : {BarDirection::kRight, BarDirection::kLeft,
           BarDirection::kUp, BarDirection::kDown}) {
    const bool vertical = direction == BarDirection::kUp
        || direction == BarDirection::kDown;
    const bool inverted = direction == BarDirection::kLeft
        || direction == BarDirection::kDown;
    for (auto label : {MeterLabel::kNone, MeterLabel::kLimits,
             MeterLabel::kChannel}) {
      for (int length : {60, 160, 500}) {
        /* A short vertical channel slider uses most of its length for
         * the channel label, leaving no exposed trough beside the thumb. */
        if (vertical && label == MeterLabel::kChannel && length == 60) {
          continue;
        }
        for (bool increase : {false, true}) {
          const bool farEnd = vertical ? increase == inverted
                                       : increase != inverted;
          const int nearEnd = vertical && label == MeterLabel::kChannel
              ? 31 : 3;
          const int end = farEnd ? length - 4 : nearEnd;
          /* Horizontal labeled sliders keep MEDM's scale in the bottom
           * half (limits) or third (channel) below their labels. */
          const int y = label == MeterLabel::kNone ? 30
              : label == MeterLabel::kLimits ? 45 : 50;
          const QPoint point = vertical ? QPoint(57, end) : QPoint(end, y);
          const QByteArray name = QStringLiteral("dir-%1-label-%2-size-%3-%4")
              .arg(int(direction)).arg(int(label)).arg(length)
              .arg(increase ? "increase" : "decrease").toLatin1();
          QTest::newRow(name.constData()) << int(direction) << int(label)
              << (vertical ? QSize(60, length) : QSize(length, 60)) << point
              << -1.5 << 10.0 << (increase ? 8.4 : 0.1) << 0.05
              << (increase ? 0.05 : -0.05);
        }
      }
    }
  }
}

void TestObserveOnlyControls::sliderTroughClicks()
{
  QFETCH(int, direction);
  QFETCH(int, label);
  QFETCH(QSize, size);
  QFETCH(QPoint, point);
  QFETCH(double, low);
  QFETCH(double, high);
  QFETCH(double, value);
  QFETCH(double, increment);
  QFETCH(double, delta);
  SliderElement slider;
  slider.resize(size);
  slider.setDirection(static_cast<BarDirection>(direction));
  slider.setLabel(static_cast<MeterLabel>(label));
  const QColor background(160, 160, 160);
  slider.setBackgroundColor(background);
  slider.setChannel(QStringLiteral("test:slider:click"));
  slider.setLimits(PvLimits{});
  slider.setIncrement(increment);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(low, high);
  slider.setRuntimeValue(value);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();

  QImage rendered(slider.size(), QImage::Format_ARGB32);
  rendered.fill(Qt::transparent);
  slider.render(&rendered);
  QVERIFY2(rendered.pixelColor(point) != background,
      "Click point must lie on the painted trough");

  for (int click = 1; click <= 3; ++click) {
    QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(writes.size(), click);
    QVERIFY(std::abs(writes.last() - (value + click * delta)) < 1e-9);
  }
}

void TestObserveOnlyControls::sliderThumbClickDoesNotStep_data()
{
  QTest::addColumn<int>("direction");
  for (auto direction : {BarDirection::kRight, BarDirection::kLeft,
           BarDirection::kUp, BarDirection::kDown}) {
    const QByteArray name = QByteArray::number(int(direction));
    QTest::newRow(name.constData()) << int(direction);
  }
}

void TestObserveOnlyControls::sliderThumbClickDoesNotStep()
{
  QFETCH(int, direction);
  const auto orientation = static_cast<BarDirection>(direction);
  const bool vertical = orientation == BarDirection::kUp
      || orientation == BarDirection::kDown;
  SliderElement slider;
  slider.resize(vertical ? QSize(40, 160) : QSize(160, 40));
  slider.setDirection(orientation);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:thumb"));
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeValue(orientation == BarDirection::kLeft
      || orientation == BarDirection::kUp ? 100.0 : 0.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();

  /* These points lie on the visible thumb, outside the old inset used
   * only for hit testing. A stationary thumb click must not step the PV. */
  QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier,
      vertical ? QPoint(37, 30) : QPoint(30, 36));
  QVERIFY(writes.isEmpty());
}

void TestObserveOnlyControls::sliderWithoutLabelsFitsMedmScale_data()
{
  QTest::addColumn<int>("direction");
  QTest::addColumn<int>("label");
  QTest::addColumn<QSize>("size");
  QTest::addColumn<QRect>("trough");

  /* The 80x14 valuators of LinacphasedetectorsBrief.adl, and their
   * troughs as MEDM 3.1.20 draws them. */
  QTest::newRow("right-none") << int(BarDirection::kRight)
      << int(MeterLabel::kNone) << QSize(80, 14) << QRect(1, 6, 78, 7);
  QTest::newRow("left-no-decorations") << int(BarDirection::kLeft)
      << int(MeterLabel::kNoDecorations) << QSize(150, 30)
      << QRect(1, 6, 148, 23);
  QTest::newRow("up-none") << int(BarDirection::kUp)
      << int(MeterLabel::kNone) << QSize(14, 80) << QRect(6, 1, 7, 78);
  QTest::newRow("down-no-decorations") << int(BarDirection::kDown)
      << int(MeterLabel::kNoDecorations) << QSize(30, 150)
      << QRect(6, 1, 23, 148);
}

/* MEDM makes the XmScale of a valuator without labels BORDER_WIDTH less
 * than its object across the trough, on the side away from the labels, and
 * the trough sits inside the scale's one-pixel highlight border. */
void TestObserveOnlyControls::sliderWithoutLabelsFitsMedmScale()
{
  QFETCH(int, direction);
  QFETCH(int, label);
  QFETCH(QSize, size);
  QFETCH(QRect, trough);
  SliderElement slider;
  slider.resize(size);
  slider.setDirection(static_cast<BarDirection>(direction));
  slider.setLabel(static_cast<MeterLabel>(label));
  const QColor background(187, 187, 187);
  slider.setBackgroundColor(background);
  slider.setChannel(QStringLiteral("test:slider:scale"));
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeLimits(0.0, 300.0);
  slider.setRuntimeValue(130.0);
  slider.show();

  QImage rendered(slider.size(), QImage::Format_ARGB32);
  rendered.fill(Qt::transparent);
  slider.render(&rendered);
  QRect painted;
  for (int y = 0; y < rendered.height(); ++y) {
    for (int x = 0; x < rendered.width(); ++x) {
      if (rendered.pixelColor(x, y) != background) {
        painted |= QRect(x, y, 1, 1);
      }
    }
  }
  QCOMPARE(painted, trough);
}

void TestObserveOnlyControls::sliderTroughRespectsAccess_data()
{
  QTest::addColumn<bool>("execute");
  QTest::addColumn<bool>("connected");
  QTest::addColumn<bool>("writable");
  QTest::newRow("edit-mode") << false << true << true;
  QTest::newRow("disconnected") << true << false << true;
  QTest::newRow("read-only") << true << true << false;
}

void TestObserveOnlyControls::sliderTroughRespectsAccess()
{
  QFETCH(bool, execute);
  QFETCH(bool, connected);
  QFETCH(bool, writable);
  SliderElement slider;
  slider.resize(160, 24);
  slider.setLabel(MeterLabel::kLimits);
  slider.setChannel(QStringLiteral("test:slider:access"));
  slider.setExecuteMode(execute);
  slider.setRuntimeConnected(connected);
  slider.setRuntimeWriteAccess(writable);
  slider.setRuntimeValue(50.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();
  QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier, QPoint(156, 5));
  QVERIFY(writes.isEmpty());
}

void TestObserveOnlyControls::sliderStepsFromOutOfRangeValue_data()
{
  QTest::addColumn<double>("value");
  QTest::addColumn<int>("key");
  QTest::addColumn<double>("expected");

  QTest::newRow("above-down") << 50.0 << int(Qt::Key_Left) << 49.0;
  QTest::newRow("above-up") << 50.0 << int(Qt::Key_Right) << 1.0;
  QTest::newRow("below-up") << -50.0 << int(Qt::Key_Right) << -49.0;
  QTest::newRow("below-down") << -50.0 << int(Qt::Key_Left) << 0.0;
  QTest::newRow("inside-up") << 0.0 << int(Qt::Key_Right) << 1.0;
  QTest::newRow("above-down-into-range") << 1.4 << int(Qt::Key_Left) << 0.4;
}

/* MEDM's valuatorValueChanged() bounds a step only by the limit it moves
 * toward: MAX(lopr, value - increment) or MIN(hopr, value + increment).
 * A slider at 50 with limits 0 to 1, as for a channel whose HOPR and LOPR
 * are both 0, steps down to 49 instead of jumping to the upper limit. */
void TestObserveOnlyControls::sliderStepsFromOutOfRangeValue()
{
  QFETCH(double, value);
  QFETCH(int, key);
  QFETCH(double, expected);
  SliderElement slider;
  slider.resize(160, 24);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:out-of-range"));
  slider.setIncrement(1.0);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, 1.0);
  slider.setRuntimeValue(value);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();
  QTest::keyClick(&slider, static_cast<Qt::Key>(key));
  QCOMPARE(writes.size(), 1);
  QCOMPARE(writes.first(), expected);
}

void TestObserveOnlyControls::sliderStepsByExactIncrement_data()
{
  QTest::addColumn<double>("value");
  QTest::addColumn<int>("key");
  QTest::addColumn<double>("expected");

  QTest::newRow("half-up") << 3.5 << int(Qt::Key_Right) << 4.5;
  QTest::newRow("fraction-up") << 3.3 << int(Qt::Key_Right) << 4.3;
  QTest::newRow("fraction-down") << 3.3 << int(Qt::Key_Left) << 2.3;
  QTest::newRow("stops-at-high") << 9.5 << int(Qt::Key_Right) << 10.0;
}

/* A step no larger than a millionth of the span was dropped as no change,
 * so with limits 0 to 1000 and an increment of 0.001 neither arrow keys
 * nor clicks in the trough wrote anything. MEDM sends value + increment. */
void TestObserveOnlyControls::sliderSendsStepsSmallAgainstSpan()
{
  SliderElement slider;
  slider.resize(160, 24);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:fine-step"));
  slider.setIncrement(0.001);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, 1000.0);
  slider.setRuntimeValue(500.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();
  QTest::keyClick(&slider, Qt::Key_Right);
  QTest::keyClick(&slider, Qt::Key_Left);
  QTest::keyClick(&slider, Qt::Key_Left);
  QCOMPARE(writes.size(), 3);
  QCOMPARE(writes.at(0), 500.001);
  QCOMPARE(writes.at(1), 500.0);
  QCOMPARE(writes.at(2), 499.999);

  slider.setRuntimeValue(1000.0);
  QTest::keyClick(&slider, Qt::Key_Right);
  QCOMPARE(writes.size(), 3);
}

/* MEDM's valuatorValueChanged() adds or subtracts exactly the increment.
 * Snapping the result to multiples of the increment from the lower limit
 * wrote 5 for a step up from 3.5. */
void TestObserveOnlyControls::sliderStepsByExactIncrement()
{
  QFETCH(double, value);
  QFETCH(int, key);
  QFETCH(double, expected);
  SliderElement slider;
  slider.resize(160, 24);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:exact"));
  slider.setIncrement(1.0);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, 10.0);
  slider.setRuntimeValue(value);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();
  QTest::keyClick(&slider, static_cast<Qt::Key>(key));
  QCOMPARE(writes.size(), 1);
  QCOMPARE(writes.first(), expected);
}

/* As MEDM's XmScale, a click on the thumb changes nothing. The thumb of a
 * slider at 50 with limits 0 to 1 is drawn at 1, but the click must leave
 * 50 shown, so the next step writes 49 instead of 0. */
void TestObserveOnlyControls::sliderThumbClickKeepsOutOfRangeValue()
{
  SliderElement slider;
  slider.resize(160, 40);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:thumb-out-of-range"));
  slider.setIncrement(1.0);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, 1.0);
  slider.setRuntimeValue(50.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();

  QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier, QPoint(129, 36));
  QVERIFY(writes.isEmpty());
  QTest::keyClick(&slider, Qt::Key_Left);
  QCOMPARE(writes, QList<double>({49.0}));
}

/* MEDM sends every step. After a step writes 6 and another client puts
 * the channel back to 5, the same step must write 6 again instead of
 * being dropped as a repeat while the slider shows 6. */
void TestObserveOnlyControls::sliderRepeatsStepAfterChannelMovesBack()
{
  SliderElement slider;
  slider.resize(160, 24);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:repeat"));
  slider.setIncrement(1.0);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, 10.0);
  slider.setRuntimeValue(5.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();
  QTest::keyClick(&slider, Qt::Key_Right);
  slider.setRuntimeValue(5.0);
  QTest::keyClick(&slider, Qt::Key_Right);
  QCOMPARE(writes, QList<double>({6.0, 6.0}));
}

/* As Motif's XmScale, a drag keeps the point where the thumb was grabbed
 * under the pointer. Grabbing the thumb 6 pixels right of its center and
 * moving 1 pixel must move the value by about 1 pixel's worth, not jump
 * the thumb's center to the pointer, which wrote about 7 pixels' worth. */
void TestObserveOnlyControls::sliderDragKeepsGrabOffset()
{
  SliderElement slider;
  slider.resize(200, 30);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:grab"));
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, 100.0);
  slider.setRuntimeValue(50.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();
  const QPoint grab(slider.width() / 2 + 6, slider.height() / 2);
  QTest::mousePress(&slider, Qt::LeftButton, Qt::NoModifier, grab);
  QVERIFY(writes.isEmpty());
  QTest::mouseMove(&slider, grab + QPoint(1, 0));
  QTest::mouseRelease(&slider, Qt::LeftButton, Qt::NoModifier,
      grab + QPoint(1, 0));
  QVERIFY(!writes.isEmpty());
  QVERIFY2(writes.last() > 50.0 && writes.last() < 52.0,
      qPrintable(QString::number(writes.last())));
}

void TestObserveOnlyControls::sliderRightClickRespectsActualStacking()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(400, 300);
  window.show();
  window.executeModeActive_ = true;

  const QString name = QStringLiteral("slider:rightclick:soft");
  auto &soft = SoftPvRegistry::instance();
  registeredNames_.append(name);
  soft.registerName(name, true);
  soft.setConnected(name, true);
  soft.publishValue(name, 1.0);

  auto *slider = new SliderElement(window.displayArea_);
  slider->setGeometry(30, 40, 165, 25);
  slider->setChannel(name);
  slider->setExecuteMode(true);
  window.sliderElements_.append(slider);
  window.ensureElementInStack(slider);
  slider->show();
  auto *runtime = new SliderRuntime(slider);
  window.sliderRuntimes_.insert(slider, runtime);
  runtime->start();

  /* liRf.adl places an alarm rectangle after the sliders it surrounds. */
  auto *outline = new RectangleElement(window.displayArea_);
  outline->setGeometry(20, 20, 190, 100);
  outline->setColorMode(TextColorMode::kAlarm);
  window.rectangleElements_.append(outline);
  window.ensureElementInStack(outline);
  outline->show();
  window.refreshStackingOrder();
  QCoreApplication::processEvents();
  const QPoint point = slider->mapToGlobal(slider->rect().center());
  QCOMPARE(window.elementAt(window.mapFromGlobal(point)),
      static_cast<QWidget *>(slider));
  QCOMPARE(window.displayArea_->childAt(
      window.displayArea_->mapFromGlobal(point)),
      static_cast<QWidget *>(slider));

  bool dialogShown = false;
  QTimer::singleShot(0, &window, [&]() {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    if (!dialog) {
      return;
    }
    auto *group = dialog->findChild<QGroupBox *>(
        QStringLiteral("sliderIncrementGroup"));
    dialogShown = dialog->windowTitle() == name && group;
    dialog->reject();
  });
  QVERIFY(window.showExecuteSliderDialogForRightClick(point));
  QVERIFY(dialogShown);

  /* A real control in front must block the underlying slider. */
  auto *button = new QPushButton(window.displayArea_);
  button->setGeometry(slider->geometry());
  button->show();
  button->raise();
  QVERIFY(!window.showExecuteSliderDialogForRightClick(point));
  button->hide();
  slider->hide();
  QVERIFY(!window.showExecuteSliderDialogForRightClick(point));
  slider->show();
  runtime->stop();
  /* Disconnected sliders consume the click without opening a dialog. */
  QVERIFY(window.showExecuteSliderDialogForRightClick(point));
  QVERIFY(!QApplication::activeModalWidget());
}

void TestObserveOnlyControls::sliderIncrementDialogMatchesMedm_data()
{
  QTest::addColumn<bool>("useChannel");
  QTest::addColumn<double>("low");
  QTest::addColumn<double>("high");
  QTest::addColumn<int>("precision");
  QTest::addColumn<QStringList>("expectedPresets");
  QTest::newRow("channel-limits") << true << -12.5 << 84.3 << 2
      << QStringList({"1", "0", ".", "-1", "-2"});
  QTest::newRow("configured-limits") << false << 0.0 << 360.0 << 3
      << QStringList({"2", "1", "0", ".", "-1", "-2", "-3"});
  QTest::newRow("subunit-limits") << true << -0.5 << 0.5 << 3
      << QStringList({"0", ".", "-1", "-2", "-3"});
  QTest::newRow("small-limits") << true << 0.0 << 0.03 << 4
      << QStringList({".", "-1", "-2", "-3", "-4"});
  QTest::newRow("integer-precision") << true << 0.0 << 42.0 << 0
      << QStringList({"1", "0", "."});
  QTest::newRow("bounded-preset-row") << true << 0.0 << 1e20 << 17
      << QStringList({"1", "0", ".", "-1", "-2", "-3", "-4", "-5",
          "-6", "-7", "-8", "-9", "-10", "-11", "-12", "-13", "-14",
          "-15", "-16", "-17"});
}

void TestObserveOnlyControls::sliderIncrementDialogMatchesMedm()
{
  QFETCH(bool, useChannel);
  QFETCH(double, low);
  QFETCH(double, high);
  QFETCH(int, precision);
  QFETCH(QStringList, expectedPresets);
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  QPalette uiPalette = QApplication::palette();
  for (auto role : {QPalette::Window, QPalette::Base, QPalette::Button}) {
    uiPalette.setColor(role, QColor(0xb0, 0xc3, 0xca));
  }
  DisplayWindow window(uiPalette, uiPalette,
      LegacyFonts::fontOrDefault(QStringLiteral("widgetDM_10"),
          QApplication::font()), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(400, 300);
  window.show();
  window.executeModeActive_ = true;

  const QString name = QStringLiteral("slider:dialog:soft");
  auto &soft = SoftPvRegistry::instance();
  registeredNames_.append(name);
  soft.registerName(name, true);
  soft.setConnected(name, true);
  soft.setControlInfo(name, useChannel ? low : -12.5,
      useChannel ? high : 84.3, useChannel ? precision : 2);
  soft.publishValue(name, 1.25);
  auto *slider = new SliderElement(window.displayArea_);
  slider->setGeometry(30, 40, 165, 25);
  slider->setChannel(name);
  PvLimits limits;
  /* Deliberately disagree with channel metadata to catch the original bug. */
  limits.lowDefault = useChannel ? 0.0 : low;
  limits.highDefault = useChannel ? 100.0 : high;
  limits.precisionDefault = useChannel ? 0 : precision;
  if (!useChannel) {
    limits.lowSource = limits.highSource = limits.precisionSource
        = PvLimitSource::kUser;
  }
  slider->setLimits(limits);
  slider->setIncrement(0.01);
  slider->setExecuteMode(true);
  window.sliderElements_.append(slider);
  window.ensureElementInStack(slider);
  slider->show();
  auto *runtime = new SliderRuntime(slider);
  window.sliderRuntimes_.insert(slider, runtime);
  runtime->start();
  QCoreApplication::processEvents();

  bool inspected = false;
  QTimer::singleShot(0, &window, [&]() {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    const auto closeDialog = qScopeGuard([dialog]() { dialog->reject(); });
    QCOMPARE(dialog->windowTitle(), name);
    QVERIFY(!dialog->findChild<QComboBox *>());
    auto *group = dialog->findChild<QGroupBox *>(
        QStringLiteral("sliderIncrementGroup"));
    auto *incrementEdit = dialog->findChild<QLineEdit *>(
        QStringLiteral("sliderIncrementEdit"));
    auto *valueEdit = dialog->findChild<QLineEdit *>(
        QStringLiteral("sliderValueEdit"));
    QVERIFY(group);
    QVERIFY(incrementEdit);
    QVERIFY(valueEdit);
    QCOMPARE(valueEdit->text(), QString::number(1.25, 'f', precision));
    QCOMPARE(incrementEdit->text(), QStringLiteral("0.01"));
    QVERIFY(group->geometry().bottom() < valueEdit->geometry().top());
    auto *presetLayout = qobject_cast<QHBoxLayout *>(
        group->layout()->itemAt(0)->layout());
    QVERIFY(presetLayout);
    QStringList actualPresets;
    for (int i = 0; i < presetLayout->count(); ++i) {
      QWidget *widget = presetLayout->itemAt(i)->widget();
      if (auto *button = qobject_cast<QPushButton *>(widget)) {
        actualPresets.append(button->text());
        QCOMPARE(button->isChecked(), button->text() == QStringLiteral("-2"));
      } else {
        auto *decimal = qobject_cast<QLabel *>(widget);
        QVERIFY(decimal);
        actualPresets.append(decimal->text());
      }
    }
    QCOMPARE(actualPresets, expectedPresets);
    QStringList actions;
    for (auto *button : dialog->findChildren<QPushButton *>(QString(),
             Qt::FindDirectChildrenOnly)) {
      actions.append(button->text());
    }
    QCOMPARE(actions, QStringList({"OK", "Cancel", "Help"}));

    /* Optional rendered artifact for reviewing this dialog's appearance. */
    const QString artifactDir = qEnvironmentVariable("QTEDM_TEST_ARTIFACT_DIR");
    if (!artifactDir.isEmpty()
        && QByteArray(QTest::currentDataTag()) == "channel-limits") {
      QVERIFY(QDir().mkpath(artifactDir));
      QVERIFY(dialog->grab().save(QDir(artifactDir).filePath(
          QStringLiteral("slider_increment_dialog.png"))));
    }
    inspected = true;
  });
  QVERIFY(window.showExecuteSliderDialogForRightClick(
      slider->mapToGlobal(slider->rect().center())));
  QVERIFY(inspected);
  QCOMPARE(slider->increment(), 0.01);
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 1.25);
}

void TestObserveOnlyControls::sliderIncrementDialogActions_data()
{
  QTest::addColumn<QString>("action");
  QTest::addColumn<QString>("typedIncrement");
  QTest::addColumn<double>("initialIncrement");
  QTest::addColumn<double>("expectedIncrement");
  QTest::addColumn<double>("expectedValue");
  QTest::newRow("preset-closes-without-write")
      << QString("preset") << QString("0.25") << 0.1 << 0.01 << 1.25;
  QTest::newRow("custom-enter-closes-without-write")
      << QString("increment-enter") << QString("0.25") << 0.1 << 0.25 << 1.25;
  QTest::newRow("keypad-enter-closes-without-write")
      << QString("increment-keypad-enter") << QString("0.25")
      << 0.1 << 0.25 << 1.25;
  QTest::newRow("invalid-keypad-enter-keeps-dialog-open")
      << QString("invalid-keypad-enter") << QString("0")
      << 0.1 << 0.1 << 1.25;
  QTest::newRow("small-increment-change")
      << QString("increment-enter") << QString("1e-10")
      << 1e-9 << 1e-10 << 1.25;
  QTest::newRow("focus-loss-discards-increment")
      << QString("cancel") << QString("0.25") << 0.1 << 0.1 << 1.25;
  QTest::newRow("ok-writes-value-only")
      << QString("ok") << QString("0.25") << 0.1 << 0.1 << 3.75;
  QTest::newRow("ok-discards-invalid-increment")
      << QString("ok") << QString("nan") << 0.1 << 0.1 << 3.75;
  QTest::newRow("value-enter-writes-value-only")
      << QString("value-enter") << QString("0.25") << 0.1 << 0.1 << 3.75;
  QTest::newRow("help-keeps-dialog-open")
      << QString("help") << QString("0.25") << 0.1 << 0.1 << 1.25;
  for (const QString &invalid : {QString("0"), QString("-1"),
           QString("nan"), QString("abc"), QString("1e309")}) {
    const QByteArray rowName = "invalid-increment-" + invalid.toLatin1();
    QTest::newRow(rowName.constData()) << QString("invalid-enter")
        << invalid << 0.1 << 0.1 << 1.25;
  }
}

void TestObserveOnlyControls::sliderIncrementDialogActions()
{
  QFETCH(QString, action);
  QFETCH(QString, typedIncrement);
  QFETCH(double, initialIncrement);
  QFETCH(double, expectedIncrement);
  QFETCH(double, expectedValue);
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(400, 300);
  window.show();
  window.executeModeActive_ = true;

  const QString name = QStringLiteral("slider:dialog:actions:soft");
  auto &soft = SoftPvRegistry::instance();
  registeredNames_.append(name);
  soft.registerName(name, true);
  soft.setConnected(name, true);
  soft.setControlInfo(name, -12.5, 84.3, 2);
  soft.publishValue(name, 1.25);
  auto *slider = new SliderElement(window.displayArea_);
  slider->setGeometry(30, 40, 165, 25);
  slider->setChannel(name);
  slider->setLimits(PvLimits{});
  slider->setIncrement(initialIncrement);
  slider->setExecuteMode(true);
  window.sliderElements_.append(slider);
  window.ensureElementInStack(slider);
  slider->show();
  auto *runtime = new SliderRuntime(slider);
  window.sliderRuntimes_.insert(slider, runtime);
  runtime->start();
  QCoreApplication::processEvents();

  bool exercised = false;
  QTimer::singleShot(0, &window, [&]() {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    const auto closeDialog = qScopeGuard([dialog]() {
      if (dialog->isVisible()) {
        dialog->reject();
      }
    });
    dialog->activateWindow();
    QCoreApplication::processEvents();
    auto *incrementEdit = dialog->findChild<QLineEdit *>(
        QStringLiteral("sliderIncrementEdit"));
    auto *valueEdit = dialog->findChild<QLineEdit *>(
        QStringLiteral("sliderValueEdit"));
    QVERIFY(incrementEdit);
    QVERIFY(valueEdit);
    valueEdit->setText(QStringLiteral("3.75"));
    incrementEdit->setFocus();
    incrementEdit->selectAll();
    QTest::keyClicks(incrementEdit, typedIncrement);
    if (action == QStringLiteral("increment-enter")
        || action == QStringLiteral("invalid-enter")
        || action == QStringLiteral("increment-keypad-enter")
        || action == QStringLiteral("invalid-keypad-enter")) {
      QTest::keyClick(incrementEdit, action.contains(QStringLiteral("keypad"))
          ? Qt::Key_Enter : Qt::Key_Return);
      if (action.startsWith(QStringLiteral("invalid-"))) {
        QVERIFY(dialog->isVisible());
        QCOMPARE(incrementEdit->text(), QStringLiteral("0.1"));
      } else {
        QVERIFY(!dialog->isVisible());
      }
    } else if (action == QStringLiteral("preset")) {
      auto *preset = dialog->findChild<QPushButton *>(
          QStringLiteral("sliderIncrementExponent_-2"));
      QVERIFY(preset);
      QTest::mouseClick(preset, Qt::LeftButton);
      QVERIFY(!dialog->isVisible());
    } else if (action == QStringLiteral("value-enter")) {
      valueEdit->setFocus();
      QCOMPARE(incrementEdit->text(), QStringLiteral("0.1"));
      QTest::keyClick(valueEdit, Qt::Key_Return);
      QVERIFY(!dialog->isVisible());
    } else {
      QString buttonText = action == QStringLiteral("ok")
          ? QStringLiteral("OK") : action == QStringLiteral("help")
              ? QStringLiteral("Help") : QStringLiteral("Cancel");
      QPushButton *target = nullptr;
      for (auto *button : dialog->findChildren<QPushButton *>(QString(),
               Qt::FindDirectChildrenOnly)) {
        if (button->text() == buttonText) {
          target = button;
        }
      }
      QVERIFY(target);
      QTest::mouseClick(target, Qt::LeftButton);
      if (action == QStringLiteral("help")) {
        QVERIFY(dialog->isVisible());
        auto *help = dialog->findChild<QDialog *>();
        QVERIFY(help);
        QVERIFY(help->isVisible());
        help->close();
      } else {
        QVERIFY(!dialog->isVisible());
      }
    }
    exercised = true;
  });
  QVERIFY(window.showExecuteSliderDialogForRightClick(
      slider->mapToGlobal(slider->rect().center())));
  QVERIFY(exercised);
  QCOMPARE(slider->increment(), expectedIncrement);
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, expectedValue);
}

void TestObserveOnlyControls::executePickingFollowsVisibleStacking()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(500, 400);
  window.show();
  window.executeModeActive_ = true;

  auto *slider = new SliderElement(window.displayArea_);
  slider->setGeometry(30, 40, 165, 25);
  slider->setChannel(QStringLiteral("pick:slider"));
  window.sliderElements_.append(slider);
  window.ensureElementInStack(slider);
  slider->show();
  auto *outline = new RectangleElement(window.displayArea_);
  outline->setGeometry(20, 20, 190, 100);
  outline->setChannel(0, QStringLiteral("pick:alarm"));
  outline->setColorMode(TextColorMode::kAlarm);
  window.rectangleElements_.append(outline);
  window.ensureElementInStack(outline);
  outline->show();
  window.refreshStackingOrder();
  QCoreApplication::processEvents();
  const QPoint point = window.mapFromGlobal(
      slider->mapToGlobal(slider->rect().center()));
  QCOMPARE(window.elementAt(point), static_cast<QWidget *>(slider));
  QVERIFY(window.prepareExecuteChannelDrag(point));
  QCOMPARE(window.executeDragChannels_, QStringList{slider->channel()});

  window.startPvInfoPickMode();
  window.completePvInfoPick(point, slider);
  auto *info = window.findChild<QDialog *>(QStringLiteral("qtedmPvInfoDialog"));
  QVERIFY(info);
  auto *text = info->findChild<QPlainTextEdit *>();
  QVERIFY(text);
  QVERIFY(text->toPlainText().contains(slider->channel()));
  QVERIFY(!text->toPlainText().contains(QStringLiteral("pick:alarm")));
  info->hide();

  window.startPvLimitsPickMode();
  window.completePvLimitsPick(point, slider);
  QVERIFY(window.pvLimitsDialog_);
  bool sliderLimits = false;
  for (QLabel *label : window.pvLimitsDialog_->findChildren<QLabel *>()) {
    sliderLimits |= label->text() == slider->channel();
  }
  QVERIFY(sliderLimits);
  window.pvLimitsDialog_->hide();

  /* Dynamic, mouse-transparent graphics must remain pickable. Hidden
   * controls and graphics must not block the visible object underneath. */
  slider->hide();
  QCOMPARE(window.elementAt(point), static_cast<QWidget *>(outline));
  QVERIFY(window.prepareExecuteChannelDrag(point));
  QCOMPARE(window.executeDragChannels_, QStringList{QStringLiteral("pick:alarm")});
  outline->hide();
  QVERIFY(!window.elementAt(point));
  slider->show();
  QCOMPARE(window.elementAt(point), static_cast<QWidget *>(slider));
  outline->show();

  /* Editing still selects the later ADL rectangle. */
  window.executeModeActive_ = false;
  QCOMPARE(window.elementAt(point), static_cast<QWidget *>(outline));
  window.executeModeActive_ = true;

  auto *plot = new CartesianPlotElement(window.displayArea_);
  plot->setGeometry(slider->geometry());
  window.cartesianPlotElements_.append(plot);
  window.ensureElementInStack(plot);
  plot->show();
  /* Put the rectangle last in ADL order, but below controls on screen. */
  window.elementStack_.removeAll(QPointer<QWidget>(outline));
  window.elementStack_.append(outline);
  window.refreshStackingOrder();
  QCOMPARE(window.elementAt(point), static_cast<QWidget *>(plot));
  bool axisMenuShown = false;
  QTimer::singleShot(0, &window, [&]() {
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if (menu) {
      for (QAction *action : menu->actions()) {
        axisMenuShown |= action->text() == QStringLiteral("Modify Axis Values...");
      }
      menu->close();
    }
  });
  window.showExecuteContextMenu(window.mapToGlobal(point));
  QVERIFY(axisMenuShown);
}

void TestObserveOnlyControls::disconnectedWidgetsStackInDisplayOrder()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(500, 400);
  window.show();
  window.executeModeActive_ = true;

  /* In ADL order: a static frame, a slider, a dynamic rectangle over the
   * slider, a plot, a slider over the plot, and a slider clear of all. */
  auto *frame = new RectangleElement(window.displayArea_);
  frame->setGeometry(10, 10, 220, 120);
  window.rectangleElements_.append(frame);
  window.ensureElementInStack(frame);
  frame->show();
  auto *slider = new SliderElement(window.displayArea_);
  slider->setGeometry(30, 40, 165, 25);
  slider->setChannel(QStringLiteral("stack:slider"));
  window.sliderElements_.append(slider);
  window.ensureElementInStack(slider);
  slider->show();
  auto *cover = new RectangleElement(window.displayArea_);
  cover->setGeometry(20, 20, 190, 100);
  cover->setChannel(0, QStringLiteral("stack:cover"));
  window.rectangleElements_.append(cover);
  window.ensureElementInStack(cover);
  cover->show();
  auto *plot = new CartesianPlotElement(window.displayArea_);
  plot->setGeometry(250, 150, 200, 120);
  window.cartesianPlotElements_.append(plot);
  window.ensureElementInStack(plot);
  plot->show();
  auto *onPlot = new SliderElement(window.displayArea_);
  onPlot->setGeometry(260, 160, 150, 25);
  onPlot->setChannel(QStringLiteral("stack:onPlot"));
  window.sliderElements_.append(onPlot);
  window.ensureElementInStack(onPlot);
  onPlot->show();
  auto *clear = new SliderElement(window.displayArea_);
  clear->setGeometry(300, 330, 150, 25);
  clear->setChannel(QStringLiteral("stack:clear"));
  window.sliderElements_.append(clear);
  window.ensureElementInStack(clear);
  clear->show();

  slider->setExecuteMode(true);
  onPlot->setExecuteMode(true);
  clear->setExecuteMode(true);
  window.refreshStackingOrder();
  QCoreApplication::processEvents();
  QVERIFY(window.unmanagedStackingWidgets_.contains(slider));
  QVERIFY(window.unmanagedStackingWidgets_.contains(onPlot));
  QVERIFY(!window.unmanagedStackingWidgets_.contains(clear));

  const auto stackIndex = [&window](QWidget *widget) {
    return window.displayArea_->children().indexOf(widget);
  };
  /* MEDM paints a disconnected widget's object in display order. */
  QVERIFY(stackIndex(frame) < stackIndex(slider));
  QVERIFY(stackIndex(slider) < stackIndex(cover));

  /* A connected widget is a window above the graphics. */
  slider->setRuntimeConnected(true);
  QCoreApplication::processEvents();
  QVERIFY(stackIndex(slider) > stackIndex(cover));
  slider->setRuntimeConnected(false);
  QCoreApplication::processEvents();
  QVERIFY(stackIndex(slider) < stackIndex(cover));
  QVERIFY(stackIndex(frame) < stackIndex(slider));

  /* A disconnected widget is drawn below an earlier widget it overlaps. */
  QVERIFY(stackIndex(onPlot) < stackIndex(plot));
  onPlot->setRuntimeConnected(true);
  QCoreApplication::processEvents();
  QVERIFY(stackIndex(onPlot) > stackIndex(plot));

  /* Moving only the changed elements gives the order a full restack does. */
  clear->setRuntimeConnected(true);
  slider->setRuntimeConnected(true);
  window.refreshStackingOrder();
  const QObjectList moved = window.displayArea_->children();
  window.appliedStackingOrder_.clear();
  window.refreshStackingOrder();
  QCOMPARE(window.displayArea_->children(), moved);

  /* Restacks that change nothing move nothing, so they repaint nothing. */
  ZOrderChangeCounter counter;
  for (QWidget *widget : {static_cast<QWidget *>(frame),
           static_cast<QWidget *>(slider), static_cast<QWidget *>(cover),
           static_cast<QWidget *>(plot), static_cast<QWidget *>(onPlot),
           static_cast<QWidget *>(clear)}) {
    widget->installEventFilter(&counter);
  }
  window.refreshStackingOrder();
  cover->hide();
  cover->show();
  QCoreApplication::processEvents();
  QCOMPARE(counter.count, 0);
  QCOMPARE(window.displayArea_->children(), moved);
}

void TestObserveOnlyControls::disconnectedCompositeChildrenStackInOrder()
{
  QWidget parent;
  parent.resize(300, 200);
  auto *composite = new CompositeElement(&parent);
  composite->setGeometry(0, 0, 250, 150);
  auto *slider = new SliderElement;
  slider->setGeometry(30, 40, 165, 25);
  slider->setChannel(QStringLiteral("stack:slider"));
  composite->adoptChild(slider);
  auto *cover = new RectangleElement;
  cover->setGeometry(20, 20, 190, 100);
  cover->setChannel(0, QStringLiteral("stack:cover"));
  composite->adoptChild(cover);
  parent.show();
  composite->setExecuteMode(true);
  slider->setExecuteMode(true);
  QCoreApplication::processEvents();

  const auto stackIndex = [composite](QWidget *widget) {
    return composite->children().indexOf(widget);
  };
  QVERIFY(stackIndex(slider) < stackIndex(cover));
  slider->setRuntimeConnected(true);
  QCoreApplication::processEvents();
  QVERIFY(stackIndex(slider) > stackIndex(cover));
  slider->setRuntimeConnected(false);
  QCoreApplication::processEvents();
  QVERIFY(stackIndex(slider) < stackIndex(cover));
}

/* MEDM's compositeDraw() draws a disconnected composite's white rectangle
 * from its update task, in display order, and a later composite whose
 * channel has static visibility draws its children over it from its own
 * (TFBamplifier.adl's On/Off labels). */
void TestObserveOnlyControls::disconnectedCompositeUnderLaterChannelComposite()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("compstack.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  file.write(
      "file { name=\"compstack.adl\" version=030114 }\n"
      "display { object { x=0 y=0 width=120 height=80 } clr=1 bclr=2 }\n"
      "\"color map\" { ncolors=4 colors { ffffff, 000000, 339900, fd0000,"
      " } }\n"
      "composite { object { x=10 y=10 width=60 height=60 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    \"choice button\" { object { x=10 y=10 width=60 height=20 }\n"
      "      control { chan=\"compstack:ctl\" clr=1 bclr=0 }\n"
      "      stacking=\"column\" }\n"
      "  }\n"
      "  \"dynamic attribute\" { vis=\"if not zero\""
      " chan=\"compstack:remote\" }\n"
      "}\n"
      "composite { object { x=10 y=10 width=60 height=60 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    rectangle { object { x=20 y=14 width=40 height=12 }\n"
      "      \"basic attribute\" { clr=3 } }\n"
      "  }\n"
      "  \"dynamic attribute\" { chan=\"compstack:remote\" }\n"
      "}\n");
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  QCOMPARE(window.compositeElements_.size(), 2);
  CompositeElement *controls = window.compositeElements_.first();
  CompositeElement *labels = window.compositeElements_.last();
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();
  QCoreApplication::processEvents();

  const QImage image = window.displayArea_->grab().toImage();
  QCOMPARE(image.pixelColor(15, 12), QColor(Qt::white));
  QCOMPARE(image.pixelColor(40, 20), QColor(0xfd, 0x00, 0x00));

  const auto stackIndex = [&window](QWidget *widget) {
    return window.displayArea_->children().indexOf(widget);
  };
  QVERIFY(stackIndex(controls) < stackIndex(labels));
  /* A connected composite's widgets are windows above the graphics. */
  controls->setChannelConnected(true);
  QCoreApplication::processEvents();
  QVERIFY(stackIndex(controls) > stackIndex(labels));
  window.leaveExecuteMode();
}

void TestObserveOnlyControls::compositeShapePicking_data()
{
  QTest::addColumn<int>("shapeKind");
  QTest::addColumn<bool>("execute");
  for (int kind = 0; kind < 3; ++kind) {
    QTest::newRow(qPrintable(QStringLiteral("shape-%1-execute").arg(kind)))
        << kind << true;
    QTest::newRow(qPrintable(QStringLiteral("shape-%1-edit").arg(kind)))
        << kind << false;
  }
}

void TestObserveOnlyControls::compositeShapePicking()
{
  QFETCH(int, shapeKind);
  QFETCH(bool, execute);
  auto state = std::make_shared<DisplayState>();
  state->editMode = !execute;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(600, 450);
  window.show();
  window.executeModeActive_ = execute;
  auto *outer = new CompositeElement(window.displayArea_);
  outer->setGeometry(100, 90, 300, 250);
  window.compositeElements_.append(outer);
  window.ensureElementInStack(outer);
  auto *inner = new CompositeElement(outer);
  inner->setGeometry(40, 30, 180, 150);
  outer->adoptChild(inner);
  GraphicShapeElement *shape = nullptr;
  if (shapeKind == 0) {
    auto *oval = new OvalElement(inner);
    oval->setGeometry(20, 20, 80, 80);
    oval->setFill(RectangleFill::kSolid);
    shape = oval;
  } else if (shapeKind == 1) {
    auto *polygon = new PolygonElement(inner);
    polygon->setAbsolutePoints({QPoint(20, 20), QPoint(100, 20),
        QPoint(100, 100), QPoint(20, 100)});
    shape = polygon;
  } else {
    auto *line = new PolylineElement(inner);
    line->setAbsolutePoints({QPoint(20, 20), QPoint(100, 100)});
    shape = line;
  }
  shape->setColorMode(TextColorMode::kAlarm);
  shape->setChannel(0, QStringLiteral("pick:shape"));
  inner->adoptChild(shape);
  outer->show();
  inner->show();
  shape->show();
  QCoreApplication::processEvents();
  const QPoint point = window.mapFromGlobal(
      shape->mapToGlobal(shape->rect().center()));
  const auto include = DisplayWindow::CompositeHitMode::kIncludeChildren;
  QCOMPARE(window.elementAt(point, include), static_cast<QWidget *>(shape));
  if (shapeKind != 1) {
    const QPoint outsideShape = window.mapFromGlobal(
        shape->mapToGlobal(QPoint(shape->width() - 2, 1)));
    QVERIFY(window.elementAt(outsideShape, include) != shape);
  }
  if (execute) {
    inner->hide();
    QVERIFY(!window.elementAt(point));
    inner->show();
    outer->hide();
    QVERIFY(!window.elementAt(point));
    outer->show();

    /* Nested controls also draw above later alarm graphics. */
    auto *slider = new SliderElement(inner);
    slider->setGeometry(shape->geometry());
    slider->setChannel(QStringLiteral("pick:nested-slider"));
    inner->adoptChild(slider);
    slider->show();
    shape->raise();
    inner->setExecuteMode(true);
    QCOMPARE(window.elementAt(point), static_cast<QWidget *>(slider));
  } else {
    QCOMPARE(window.elementAt(point), static_cast<QWidget *>(outer));
  }
}

void TestObserveOnlyControls::pvLimitsPickerRoutesEverySupportedControl()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(640, 360);
  window.show();
  QCoreApplication::processEvents();

  auto *slider = new SliderElement(window.displayArea_);
  slider->setGeometry(20, 20, 180, 45);
  slider->setChannel(QStringLiteral("limits:test:slider"));
  slider->setActivationCallback([](double) {});
  slider->setExecuteMode(true);
  slider->setRuntimeConnected(true);
  slider->setRuntimeWriteAccess(true);
  window.sliderElements_.append(slider);
  window.ensureElementInStack(slider);
  slider->show();

  auto *wheel = new WheelSwitchElement(window.displayArea_);
  wheel->setGeometry(220, 20, 180, 45);
  wheel->setChannel(QStringLiteral("limits:test:wheel"));
  wheel->setActivationCallback([](double) {});
  wheel->setExecuteMode(true);
  wheel->setRuntimeConnected(true);
  wheel->setRuntimeWriteAccess(true);
  window.wheelSwitchElements_.append(wheel);
  window.ensureElementInStack(wheel);
  wheel->show();

  auto *textArea = new TextAreaElement(window.displayArea_);
  textArea->setGeometry(20, 90, 260, 100);
  textArea->setChannel(QStringLiteral("limits:test:text_area"));
  textArea->setActivationCallback([](const QByteArray &) {});
  textArea->setExecuteMode(true);
  textArea->setRuntimeConnected(true);
  textArea->setRuntimeWriteAccess(true);
  window.textAreaElements_.append(textArea);
  window.ensureElementInStack(textArea);
  textArea->show();

  auto *setpoint = new SetpointControlElement(window.displayArea_);
  setpoint->setGeometry(310, 90, 260, 100);
  setpoint->setQtedmSpinBox(true);
  setpoint->setSetpointChannel(QStringLiteral("limits:test:setpoint"));
  setpoint->setActivationCallback([](const QString &) {});
  setpoint->setExecuteMode(true);
  setpoint->setSetpointConnected(true);
  setpoint->setSetpointWriteAccess(true);
  window.setpointControlElements_.append(setpoint);
  window.ensureElementInStack(setpoint);
  setpoint->show();

  window.executeModeActive_ = true;
  window.displayArea_->setExecuteMode(true);
  QCoreApplication::processEvents();

  auto pickLimits = [&window](QWidget *target, const QString &channel) {
    window.startPvLimitsPickMode();
    if (!window.isPvLimitsPickingActive()) {
      return false;
    }
    QTest::mouseClick(target, Qt::LeftButton, Qt::NoModifier,
        target->rect().center());
    QCoreApplication::processEvents();
    PvLimitsDialog *dialog = window.pvLimitsDialog_.data();
    bool foundChannel = false;
    if (dialog && dialog->isVisible()) {
      for (QLabel *label : dialog->findChildren<QLabel *>()) {
        if (label && label->text() == channel) {
          foundChannel = true;
          break;
        }
      }
      dialog->hide();
    }
    return foundChannel && !window.isPvLimitsPickingActive();
  };

  QVERIFY(pickLimits(slider, slider->channel()));
  QVERIFY(pickLimits(wheel, wheel->channel()));
  auto *editor = textArea->findChild<QTextEdit *>();
  QVERIFY(editor);
  QVERIFY(pickLimits(editor->viewport(), textArea->channel()));
  auto *setpointEdit = setpoint->findChild<QLineEdit *>();
  QVERIFY(setpointEdit);
  QVERIFY(pickLimits(setpointEdit, setpoint->setpointChannel()));

  window.cancelPvLimitsPickMode();
  window.executeModeActive_ = false;
  window.displayArea_->setExecuteMode(false);
}

void TestObserveOnlyControls::middleButtonTooltipRoutesThroughChildControls()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(680, 360);

  auto *setpoint = new SetpointControlElement(window.displayArea_);
  setpoint->setGeometry(20, 20, 260, 90);
  setpoint->setQtedmSpinBox(true);
  setpoint->setSetpointChannel(QStringLiteral("middle:test:setpoint"));
  setpoint->setReadbackChannel(QStringLiteral("middle:test:readback"));
  setpoint->setActivationCallback([](const QString &) {});
  window.setpointControlElements_.append(setpoint);
  window.ensureElementInStack(setpoint);
  setpoint->show();

  auto *pvTable = new PvTableElement(window.displayArea_);
  pvTable->setGeometry(310, 20, 330, 120);
  pvTable->setRows({{QStringLiteral("PV"),
      QStringLiteral("middle:test:pv_table")}});
  window.pvTableElements_.append(pvTable);
  window.ensureElementInStack(pvTable);
  pvTable->show();

  auto *waveTable = new WaveTableElement(window.displayArea_);
  waveTable->setGeometry(20, 150, 280, 150);
  waveTable->setChannel(QStringLiteral("middle:test:wave_table"));
  window.waveTableElements_.append(waveTable);
  window.ensureElementInStack(waveTable);
  waveTable->show();

  auto *plugin = new PluginElement(window.displayArea_);
  plugin->setGeometry(330, 170, 240, 80);
  auto *pluginButton = new QToolButton(plugin);
  pluginButton->setGeometry(plugin->rect());
  pluginButton->setText(QStringLiteral("Plugin Child"));
  pluginButton->show();
  window.pluginElements_.append(plugin);
  window.ensureElementInStack(plugin);
  plugin->show();
  QtedmPropertyRule rule;
  rule.inputs.append({QLatin1Char('A'),
      QStringLiteral("middle:test:plugin"),
      QtedmRuleInputType::kNumber});
  QtedmRuleSet ruleSet;
  ruleSet.rules.append(rule);

  state->displays.append(&window);
  state->activeDisplay = &window;
  window.show();
  window.enterExecuteMode();
  QCoreApplication::processEvents();
  QVERIFY(window.executeMiddleButtonApplicationFilterInstalled_);
  window.propertyRuleSets_.insert(plugin, ruleSet);

  auto verifyMiddleButton = [&window](QWidget *target,
      const QString &expectedText) {
    if (!target) {
      return false;
    }
    QTest::mousePress(target, Qt::MiddleButton, Qt::NoModifier,
        target->rect().center());
    QCoreApplication::processEvents();
    const bool shown = window.executeDragPending_
        && window.executeDragTooltipVisible_
        && window.executeDragTooltipText_ == expectedText;
    QTest::mouseRelease(target, Qt::MiddleButton, Qt::NoModifier,
        target->rect().center());
    QCoreApplication::processEvents();
    return shown && !window.executeDragPending_
        && !window.executeDragTooltipVisible_;
  };

  auto *setpointEdit = setpoint->findChild<QLineEdit *>();
  QVERIFY(setpointEdit);
  const QString setpointChannels = QStringLiteral(
      "middle:test:setpoint middle:test:readback");
  QVERIFY(verifyMiddleButton(setpointEdit, setpointChannels));
  auto *decrement = setpoint->findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxDecrementButton"));
  auto *increment = setpoint->findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxIncrementButton"));
  QVERIFY(verifyMiddleButton(decrement, setpointChannels));
  QVERIFY(verifyMiddleButton(increment, setpointChannels));
  QVERIFY(verifyMiddleButton(pvTable->viewport(),
      QStringLiteral("middle:test:pv_table")));
  QVERIFY(verifyMiddleButton(waveTable->viewport(),
      QStringLiteral("middle:test:wave_table")));
  QVERIFY(verifyMiddleButton(pluginButton,
      QStringLiteral("middle:test:plugin")));

  auto verifyRightButton = [](QWidget *target) {
    auto menuShown = std::make_shared<bool>(false);
    auto actions = std::make_shared<QStringList>();
    QTimer::singleShot(0, [menuShown, actions]() {
      auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
      if (!menu) {
        return;
      }
      *menuShown = menu->objectName()
          == QStringLiteral("executeModeContextMenu");
      for (QAction *action : menu->actions()) {
        actions->append(action->text());
      }
      menu->close();
    });
    QTest::mouseClick(target, Qt::RightButton, Qt::NoModifier,
        target->rect().center());
    QCoreApplication::processEvents();
    return *menuShown && actions->contains(QStringLiteral("Print"));
  };
  QVERIFY(verifyRightButton(setpointEdit));
  QVERIFY(verifyRightButton(pluginButton));

  window.leaveExecuteMode();
  QVERIFY(!window.executeMiddleButtonApplicationFilterInstalled_);
  state->displays.removeAll(&window);
  state->activeDisplay.clear();
}

void TestObserveOnlyControls::editorOperationsCoverExtensionInventories()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  window.resize(700, 500);
  window.show();
  QCoreApplication::processEvents();

  auto prepareWidget = [&window](QWidget *widget, const QRect &geometry) {
    widget->setGeometry(geometry);
    window.ensureElementInStack(widget);
    widget->show();
  };

  auto *pvTable = new PvTableElement(window.displayArea_);
  prepareWidget(pvTable, QRect(420, 20, 100, 80));
  window.pvTableElements_.append(pvTable);
  auto *waveTable = new WaveTableElement(window.displayArea_);
  prepareWidget(waveTable, QRect(540, 20, 100, 80));
  window.waveTableElements_.append(waveTable);
  QCoreApplication::processEvents();

  /* A table-only display must still enable editor selection operations. */
  QVERIFY(window.hasSelectableElements());
  QVERIFY(window.selectWidgetForEditing(pvTable));
  QVERIFY(window.hasAnyElementSelection());
  window.clearSelection();

  auto *plugin = new PluginElement(window.displayArea_);
  prepareWidget(plugin, QRect(420, 120, 100, 60));
  window.pluginElements_.append(plugin);
  window.selectAllElements();
  QVERIFY(window.isWidgetInMultiSelection(pvTable));
  QVERIFY(window.isWidgetInMultiSelection(waveTable));
  QVERIFY(window.isWidgetInMultiSelection(plugin));
  window.clearSelection();

  auto *setpoint = new SetpointControlElement(window.displayArea_);
  prepareWidget(setpoint, QRect(420, 200, 160, 60));
  window.setpointControlElements_.append(setpoint);
  QVERIFY(window.selectWidgetForEditing(setpoint));
  QVERIFY(setpoint->isSelected());
  window.clearSelection();
  QVERIFY(!setpoint->isSelected());

  auto *expression = new ExpressionChannelElement(window.displayArea_);
  prepareWidget(expression, QRect(20, 20, 80, 50));
  window.expressionChannelElements_.append(expression);
  auto *composite = new CompositeElement(window.displayArea_);
  prepareWidget(composite, QRect(120, 20, 80, 50));
  window.compositeElements_.append(composite);
  auto *tabbed = new TabbedDisplayElement(window.displayArea_);
  prepareWidget(tabbed, QRect(20, 100, 180, 100));
  window.tabbedDisplayElements_.append(tabbed);
  plugin->setGeometry(220, 100, 80, 50);
  QCoreApplication::processEvents();

  window.applySelectionRect(QRect(0, 0, 320, 220));
  QVERIFY(window.isWidgetInMultiSelection(expression));
  QVERIFY(window.isWidgetInMultiSelection(composite));
  QVERIFY(window.isWidgetInMultiSelection(tabbed));
  QVERIFY(window.isWidgetInMultiSelection(plugin));
  window.clearSelection();

  QVERIFY(window.selectWidgetForEditing(plugin));
  QVERIFY(plugin->isSelected());
  window.handleDisplayBackgroundClick();
  QVERIFY(!plugin->isSelected());
  QVERIFY(window.displaySelected_);
  window.handleDisplayBackgroundClick();
  QVERIFY(!window.displaySelected_);

  expression->setGeometry(10, 10, 20, 20);
  tabbed->setGeometry(20, 20, 30, 30);
  plugin->setGeometry(30, 30, 40, 40);
  window.scaleAllElements(100, 100, 200, 300);
  QCOMPARE(expression->geometry(), QRect(20, 30, 40, 60));
  QCOMPARE(tabbed->geometry(), QRect(40, 60, 60, 90));
  QCOMPARE(plugin->geometry(), QRect(60, 90, 80, 120));

  pvTable->setGeometry(20, 250, 100, 80);
  waveTable->setGeometry(140, 250, 100, 80);
  setpoint->setGeometry(260, 250, 160, 60);
  expression->setGeometry(20, 350, 80, 50);
  composite->setGeometry(120, 350, 80, 50);
  tabbed->setGeometry(220, 330, 180, 100);
  plugin->setGeometry(window.displayArea_->width() + 20, 20, 80, 60);
  QTimer::singleShot(0, []() {
    for (QWidget *widget : QApplication::topLevelWidgets()) {
      if (auto *box = qobject_cast<QMessageBox *>(widget)) {
        box->accept();
      }
    }
  });
  window.findOutliers();
  QVERIFY(plugin->isSelected());
  QVERIFY(window.hasAnyElementSelection());
  QCOMPARE(window.pvInfoElementLabel(plugin),
      QStringLiteral("Plugin Object"));
  QCOMPARE(window.pvInfoElementLabel(tabbed),
      QStringLiteral("Tabbed Display"));

  auto regressionState = std::make_shared<DisplayState>();
  regressionState->editMode = true;
  DisplayWindow regression(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), regressionState);
  regression.setAttribute(Qt::WA_DeleteOnClose, false);
  regression.resize(640, 420);
  regression.show();

  auto addRegressionWidget = [&regression](QWidget *widget,
                                 const QRect &geometry) {
    widget->setGeometry(geometry);
    regression.ensureElementInStack(widget);
    widget->show();
  };
  auto *heatmap = new HeatmapElement(regression.displayArea_);
  addRegressionWidget(heatmap, QRect(20, 200, 120, 80));
  regression.heatmapElements_.append(heatmap);
  auto *waterfall = new WaterfallPlotElement(regression.displayArea_);
  addRegressionWidget(waterfall, QRect(160, 200, 120, 80));
  regression.waterfallPlotElements_.append(waterfall);
  auto *textA = new TextElement(regression.displayArea_);
  textA->setText(QStringLiteral("A"));
  addRegressionWidget(textA, QRect(20, 20, 60, 30));
  regression.textElements_.append(textA);
  auto *textB = new TextElement(regression.displayArea_);
  textB->setText(QStringLiteral("B"));
  addRegressionWidget(textB, QRect(100, 20, 60, 30));
  regression.textElements_.append(textB);

  regression.selectHeatmapElement(heatmap);
  QVERIFY(regression.selectedWidgets().contains(heatmap));
  regression.selectTextElement(textA);
  QVERIFY(!heatmap->isSelected());
  QVERIFY(!regression.selectedWidgets().contains(heatmap));
  regression.selectWaterfallPlotElement(waterfall);
  QVERIFY(regression.selectedWidgets().contains(waterfall));
  regression.handleResourcePaletteClosed();
  QVERIFY(!waterfall->isSelected());
  QVERIFY(regression.selectedWidgets().isEmpty());

  auto *selectionTabbed = new TabbedDisplayElement(regression.displayArea_);
  addRegressionWidget(selectionTabbed, QRect(300, 200, 120, 80));
  regression.tabbedDisplayElements_.append(selectionTabbed);
  regression.selectTabbedDisplayElement(selectionTabbed);
  regression.removeWidgetFromSelection(selectionTabbed);
  QVERIFY(!selectionTabbed->isSelected());
  QVERIFY(!regression.selectedTabbedDisplayElement_);
  auto *selectionPlugin = new PluginElement(regression.displayArea_);
  addRegressionWidget(selectionPlugin, QRect(440, 200, 100, 60));
  regression.pluginElements_.append(selectionPlugin);
  regression.selectPluginElement(selectionPlugin);
  regression.removeWidgetFromSelection(selectionPlugin);
  QVERIFY(!selectionPlugin->isSelected());
  QVERIFY(!regression.selectedPluginElement_);
  QVERIFY(regression.cutWidgetFromDisplay(selectionTabbed));
  QVERIFY(regression.cutWidgetFromDisplay(selectionPlugin));

  QtedmPropertyRule textRule;
  textRule.id = QStringLiteral("copy-rule");
  textRule.expression = QStringLiteral("A>0");
  textRule.inputs.append({QLatin1Char('A'),
      QStringLiteral("__test:clipboard_rule"),
      QtedmRuleInputType::kNumber});
  QtedmRuleSet textRules;
  textRules.rules.append(textRule);
  regression.propertyRuleSets_.insert(textA, textRules);
  regression.propertyRuleSets_.insert(textB, textRules);

  regression.clearSelections();
  regression.addWidgetToMultiSelection(textA);
  regression.addWidgetToMultiSelection(textB);
  QCOMPARE(regression.multiSelection_.size(), 2);
  regression.copySelection();
  regression.pasteSelection();
  QCOMPARE(regression.textElements_.size(), 4);
  QCOMPARE(regression.multiSelection_.size(), 2);
  QCOMPARE(regression.propertyRuleSets_.size(), 4);
  regression.cutSelection();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCOMPARE(regression.textElements_.size(), 2);
  QCOMPARE(regression.propertyRuleSets_.size(), 2);

  auto *polyline = new PolylineElement(regression.displayArea_);
  const QVector<QPoint> originalPoints = {
      QPoint(300, 20), QPoint(320, 35), QPoint(340, 45)};
  polyline->setAbsolutePoints(originalPoints);
  regression.polylineElements_.append(polyline);
  regression.ensureElementInStack(polyline);
  polyline->show();
  regression.clearSelections();
  regression.addWidgetToMultiSelection(textA);
  regression.addWidgetToMultiSelection(polyline);
  regression.copySelection();
  regression.pasteSelection();
  QCOMPARE(regression.textElements_.size(), 3);
  QCOMPARE(regression.polylineElements_.size(), 2);
  const QVector<QPoint> pastedPoints =
      regression.polylineElements_.last()->absolutePoints();
  QCOMPARE(pastedPoints, QVector<QPoint>({QPoint(310, 30), QPoint(330, 45),
          QPoint(350, 55)}));
  regression.cutSelection();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCOMPARE(regression.textElements_.size(), 2);
  QCOMPARE(regression.polylineElements_.size(), 1);
  QCOMPARE(regression.propertyRuleSets_.size(), 2);

  regression.selectTextElement(textA);
  regression.copySelection();
  regression.pasteSelection();
  QCOMPARE(regression.textElements_.size(), 3);
  TextElement *singleCopy = regression.textElements_.last();
  QVERIFY(regression.propertyRuleSets_.contains(singleCopy));
  regression.cutSelection();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCOMPARE(regression.textElements_.size(), 2);

  regression.clearSelections();
  regression.addWidgetToMultiSelection(textA);
  regression.addWidgetToMultiSelection(textB);
  regression.groupSelectedElements();
  QCOMPARE(regression.compositeElements_.size(), 1);
  CompositeElement *group = regression.compositeElements_.front();
  QCOMPARE(group->childWidgets().size(), 2);
  QVERIFY(regression.propertyRuleSets_.contains(textA));
  QVERIFY(regression.propertyRuleSets_.contains(textB));

  const QByteArray groupedState = regression.serializeStateForUndo();
  DisplayWindow restored(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), regressionState);
  QVERIFY(restored.restoreSerializedState(groupedState));
  QCOMPARE(restored.compositeElements_.size(), 1);
  QCOMPARE(restored.compositeElements_.front()->childWidgets().size(), 2);
  QCOMPARE(restored.propertyRuleSets_.size(), 2);

  QtedmPropertyRule compositeRule = textRule;
  compositeRule.id = QStringLiteral("group-rule");
  QtedmRuleSet compositeRules;
  compositeRules.rules.append(compositeRule);
  regression.propertyRuleSets_.insert(group, compositeRules);
  regression.selectCompositeElement(group);
  regression.ungroupSelectedElements();
  QCOMPARE(regression.compositeElements_.size(), 0);
  QCOMPARE(regression.textElements_.size(), 2);
  QCOMPARE(regression.propertyRuleSets_.size(), 2);
  for (TextElement *text : std::as_const(regression.textElements_)) {
    QCOMPARE(regression.propertyRuleSets_.value(text).rules.size(), 2);
  }
}

void TestObserveOnlyControls::editorGeometryCommandsTrackDirtyUndoAndRedo()
{
  QTemporaryDir fixtureDirectory;
  QVERIFY(fixtureDirectory.isValid());
  const QString fixturePath =
      fixtureDirectory.filePath(QStringLiteral("editor_geometry.adl"));
  QFile fixture(fixturePath);
  QVERIFY(fixture.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray contents = QByteArrayLiteral(
      "file { name=\"editor_geometry.adl\" version=040004 }\n"
      "display { object { x=0 y=0 width=420 height=260 } clr=14 bclr=4 "
      "cmap=\"\" gridSpacing=5 gridOn=0 snapToGrid=0 }\n"
      "rectangle { object { x=13 y=17 width=20 height=20 } "
      "\"basic attribute\" { clr=20 fill=\"solid\" } }\n"
      "rectangle { object { x=73 y=50 width=30 height=20 } "
      "\"basic attribute\" { clr=25 fill=\"solid\" } }\n"
      "rectangle { object { x=150 y=90 width=40 height=40 } "
      "\"basic attribute\" { clr=30 fill=\"solid\" } }\n"
      "polygon { object { x=230 y=30 width=80 height=60 } "
      "\"basic attribute\" { clr=35 fill=\"outline\" } "
      "points { (230,80) (270,30) (310,80) (230,80) } }\n");
  QCOMPARE(fixture.write(contents), contents.size());
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(fixturePath, &error), qPrintable(error));
  QCOMPARE(window.rectangleElements_.size(), 3);
  QCOMPARE(window.polygonElements_.size(), 1);
  QVERIFY(!window.isDirty());

  auto selectRectangles = [&window]() {
    window.clearSelections();
    for (RectangleElement *rectangle : window.rectangleElements_) {
      window.addWidgetToMultiSelection(rectangle);
    }
  };

  selectRectangles();
  window.alignSelectionLeft();
  for (RectangleElement *rectangle : window.rectangleElements_) {
    QCOMPARE(rectangle->x(), 13);
  }
  QVERIFY(window.isDirty());
  QCOMPARE(window.undoStack()->undoText(), QStringLiteral("Align Left"));
  window.triggerUndo();
  QCOMPARE(window.rectangleElements_.at(1)->x(), 73);
  QVERIFY(!window.isDirty());
  window.triggerRedo();
  QCOMPARE(window.rectangleElements_.at(2)->x(), 13);
  QVERIFY(window.isDirty());
  window.triggerUndo();

  selectRectangles();
  window.spaceSelectionHorizontal();
  QCOMPARE(window.rectangleElements_.at(0)->x(), 13);
  QCOMPARE(window.rectangleElements_.at(1)->x(),
      window.rectangleElements_.at(0)->x()
          + window.rectangleElements_.at(0)->width() + window.gridSpacing());
  QCOMPARE(window.rectangleElements_.at(2)->x(),
      window.rectangleElements_.at(1)->x()
          + window.rectangleElements_.at(1)->width() + window.gridSpacing());
  window.triggerUndo();

  selectRectangles();
  int totalWidth = 0;
  int totalHeight = 0;
  for (RectangleElement *rectangle : window.rectangleElements_) {
    totalWidth += rectangle->width();
    totalHeight += rectangle->height();
  }
  const int rectangleCount = window.rectangleElements_.size();
  const QSize expectedAverageSize(
      (totalWidth + rectangleCount / 2) / rectangleCount,
      (totalHeight + rectangleCount / 2) / rectangleCount);
  window.sizeSelectionSameSize();
  for (RectangleElement *rectangle : window.rectangleElements_) {
    QCOMPARE(rectangle->size(), expectedAverageSize);
  }
  window.triggerUndo();

  window.clearSelections();
  window.selectRectangleElement(window.rectangleElements_.at(0));
  window.alignSelectionPositionToGrid();
  QCOMPARE(window.rectangleElements_.at(0)->pos(), QPoint(15, 15));
  window.triggerUndo();

  window.clearSelections();
  window.selectRectangleElement(window.rectangleElements_.at(1));
  const QSize sizeBeforeRotation = window.rectangleElements_.at(1)->size();
  window.rotateSelectionClockwise();
  QCOMPARE(window.rectangleElements_.at(1)->size(),
      QSize(sizeBeforeRotation.height(), sizeBeforeRotation.width()));
  window.triggerUndo();

  RectangleElement *first = window.rectangleElements_.at(0);
  window.clearSelections();
  window.selectRectangleElement(first);
  window.raiseSelection();
  QCOMPARE(window.elementStack_.last().data(), first);
  window.triggerUndo();
  QCOMPARE(window.elementStack_.first().data(),
      static_cast<QWidget *>(window.rectangleElements_.at(0)));

  window.clearSelections();
  PolygonElement *polygon = window.polygonElements_.front();
  const QVector<QPoint> originalPoints = polygon->absolutePoints();
  window.selectPolygonElement(polygon);
  window.orientSelectionFlipHorizontal();
  QVERIFY(window.polygonElements_.front()->absolutePoints() != originalPoints);
  window.triggerUndo();
  const QVector<QPoint> restoredPoints =
      window.polygonElements_.front()->absolutePoints();
  QCOMPARE(restoredPoints.size(), originalPoints.size());
  for (const QPoint &point : originalPoints) {
    QVERIFY(restoredPoints.contains(point));
  }
}

void TestObserveOnlyControls::testActionsRejectInvalidAndAmbiguousSelectors()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);

  auto *first = new TextEntryElement(window.displayArea_);
  first->setChannel(QStringLiteral("action:test:duplicate"));
  first->setGeometry(10, 10, 100, 24);
  window.textEntryElements_.append(first);
  auto *second = new TextEntryElement(window.displayArea_);
  second->setChannel(QStringLiteral("action:test:duplicate"));
  second->setGeometry(10, 50, 100, 24);
  window.textEntryElements_.append(second);

  QString error;
  QJsonObject action{
      {QStringLiteral("selector"), QJsonObject{
          {QStringLiteral("type"), QStringLiteral("text_entry")},
          {QStringLiteral("channel"),
              QStringLiteral("action:test:duplicate")}}},
      {QStringLiteral("operation"), QStringLiteral("commit_text")},
      {QStringLiteral("value"), QStringLiteral("42")}};
  QCOMPARE(window.applyTestAction(action, &error), -1);
  QVERIFY(error.contains(QStringLiteral("matched 2 widgets")));

  QJsonObject selector = action.value(QStringLiteral("selector")).toObject();
  selector[QStringLiteral("geometry")] = QJsonObject{
      {QStringLiteral("x"), 10}, {QStringLiteral("y"), 10},
      {QStringLiteral("width"), 100}, {QStringLiteral("height"), 24}};
  action[QStringLiteral("selector")] = selector;
  action[QStringLiteral("operation")] = QStringLiteral("unsupported");
  error.clear();
  QCOMPARE(window.applyTestAction(action, &error), -1);
  QVERIFY(error.contains(QStringLiteral("unsupported")));

  selector[QStringLiteral("channel")] = QStringLiteral("action:test:missing");
  action[QStringLiteral("selector")] = selector;
  error.clear();
  QCOMPARE(window.applyTestAction(action, &error), 0);

  action.remove(QStringLiteral("selector"));
  QCOMPARE(window.applyTestAction(action, &error), -1);
  QVERIFY(error.contains(QStringLiteral("requires an object selector")));

  const QString waterfallChannel =
      QStringLiteral("__test:waterfall_action_reset");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(waterfallChannel, true);
  registeredNames_.append(waterfallChannel);
  soft.setConnected(waterfallChannel, true);
  soft.publishArrayValue(waterfallChannel, {1.0, 2.0, 3.0});

  auto *waterfall = new WaterfallPlotElement(window.displayArea_);
  waterfall->setGeometry(150, 100, 220, 120);
  waterfall->setDataChannel(waterfallChannel);
  window.waterfallPlotElements_.append(waterfall);
  auto *waterfallRuntime = new WaterfallPlotRuntime(waterfall);
  window.waterfallPlotRuntimes_.insert(waterfall, waterfallRuntime);
  waterfallRuntime->start();
  QTRY_COMPARE(waterfall->bufferedSampleCount(), 1);
  soft.publishArrayValue(waterfallChannel, {4.0, 5.0, 6.0});
  QTRY_COMPARE(waterfall->bufferedSampleCount(), 2);

  QJsonObject waterfallAction{
      {QStringLiteral("selector"), QJsonObject{
          {QStringLiteral("type"), QStringLiteral("waterfall_plot")},
          {QStringLiteral("channel"), waterfallChannel},
          {QStringLiteral("geometry"), QJsonObject{
              {QStringLiteral("x"), 150}, {QStringLiteral("y"), 100},
              {QStringLiteral("width"), 220},
              {QStringLiteral("height"), 120}}}}},
      {QStringLiteral("operation"), QStringLiteral("reset_samples")}};
  error.clear();
  QCOMPARE(window.applyTestAction(waterfallAction, &error), 1);
  QCOMPARE(waterfall->bufferedSampleCount(), 1);
  QCOMPARE(waterfall->sampleLength(0), 3);
  QCOMPARE(waterfall->sampleValue(0, 0), 4.0);
  /* The window never entered execute mode, so it does not stop the runtime
   * it did not start. Stopped while its element is destroyed, the runtime
   * called into the partly destroyed element, which UBSan reports. */
  waterfallRuntime->stop();
}

void TestObserveOnlyControls::
    reopenedExecuteDisplayDeliversMessageButtonReleaseBeforeMove()
{
  const QString channelName =
      QStringLiteral("__test:reopened_message_button");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(channelName, true);
  registeredNames_.append(channelName);
  soft.setConnected(channelName, true);
  soft.setControlInfo(channelName, 0.0, 1.0, 0);
  soft.publishValue(channelName, 0.0);

  QTemporaryDir fixtureDirectory;
  QVERIFY(fixtureDirectory.isValid());
  const QString fixturePath =
      fixtureDirectory.filePath(QStringLiteral("reopened_message_button.adl"));
  QFile fixture(fixturePath);
  QVERIFY(fixture.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray fixtureContents = QByteArrayLiteral(
      "file {\n"
      "  name=\"reopened_message_button.adl\"\n"
      "  version=030122\n"
      "}\n"
      "display {\n"
      "  object { x=100 y=100 width=320 height=180 }\n"
      "  clr=14\n"
      "  bclr=4\n"
      "  cmap=\"\"\n"
      "  gridSpacing=5\n"
      "  gridOn=0\n"
      "  snapToGrid=0\n"
      "}\n"
      "\"message button\" {\n"
      "  object { x=70 y=60 width=180 height=44 }\n"
      "  control {\n"
      "    chan=\"__test:reopened_message_button\"\n"
      "    clr=14\n"
      "    bclr=4\n"
      "  }\n"
      "  label=\"Press\"\n"
      "  press_msg=\"1\"\n"
      "  release_msg=\"0\"\n"
      "}\n");
  QCOMPARE(fixture.write(fixtureContents), fixtureContents.size());
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  const QPalette palette = QApplication::palette();
  const QFont font = QApplication::font();

  auto exerciseOpenDisplay = [&]() {
    DisplayWindow window(palette, palette, font, font,
        std::weak_ptr<DisplayState>(state));
    window.setAttribute(Qt::WA_DeleteOnClose, false);
    QString error;
    QVERIFY2(window.loadFromFile(fixturePath, &error), qPrintable(error));
    state->displays.append(&window);

    window.show();
    activateWindowWhenExposed(&window);
    QPointer<DisplayWindow> delayedDisplay(&window);
    runWhenWindowExposed(&window, [delayedDisplay]() {
      if (delayedDisplay) {
        delayedDisplay->handleEditModeChanged(false);
      }
    });

    QTRY_VERIFY(window.windowHandle());
    QTRY_VERIFY(window.windowHandle()->isExposed());
#if defined(Q_OS_MACOS)
    QTRY_VERIFY(window.isActiveWindow());
#endif

    MessageButtonElement *message = nullptr;
    for (QWidget *widget : window.findChildren<QWidget *>()) {
      if (auto *candidate = dynamic_cast<MessageButtonElement *>(widget);
          candidate && !candidate->isQtedmToggle()) {
        message = candidate;
        break;
      }
    }
    QVERIFY(message);
    auto *button = message->findChild<QPushButton *>();
    QVERIFY(button);
    QTRY_VERIFY(message->isExecuteMode());
    QTRY_VERIFY(button->isEnabled());

    const QPoint originalPosition = window.pos();
    const QPoint clickPosition = window.mapFromGlobal(
        button->mapToGlobal(button->rect().center()));
    QSignalSpy pressedSpy(button, &QPushButton::pressed);
    QSignalSpy releasedSpy(button, &QPushButton::released);

    QTest::mousePress(window.windowHandle(), Qt::LeftButton,
        Qt::NoModifier, clickPosition);
    QTRY_COMPARE(pressedSpy.count(), 1);
    SoftPvInfoSnapshot snapshot;
    QVERIFY(soft.infoSnapshot(channelName, snapshot));
    QCOMPARE(snapshot.value, 1.0);

    QTest::mouseRelease(window.windowHandle(), Qt::LeftButton,
        Qt::NoModifier, clickPosition);
    QTRY_COMPARE(releasedSpy.count(), 1);
    QVERIFY(soft.infoSnapshot(channelName, snapshot));
    QCOMPARE(snapshot.value, 0.0);
    QCOMPARE(window.pos(), originalPosition);

    state->displays.removeAll(&window);
    window.close();
    QCoreApplication::processEvents();
  };

  exerciseOpenDisplay();
  exerciseOpenDisplay();
}

void TestObserveOnlyControls::symbolMappingRejectsInvalidRanges_data()
{
  QTest::addColumn<int>("column");
  QTest::addColumn<QString>("invalidText");
  QTest::newRow("minimum-text") << 0 << QStringLiteral("not-a-number");
  QTest::newRow("maximum-text") << 1 << QStringLiteral("bad");
  QTest::newRow("empty-minimum") << 0 << QString();
  QTest::newRow("empty-maximum") << 1 << QString();
  QTest::newRow("nan") << 0 << QStringLiteral("nan");
  QTest::newRow("infinity") << 1 << QStringLiteral("inf");
  QTest::newRow("overflow") << 0 << QStringLiteral("1e309");
}

void TestObserveOnlyControls::symbolMappingRejectsInvalidRanges()
{
  QFETCH(int, column);
  QFETCH(QString, invalidText);
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  const QString fixture = QDir(QCoreApplication::applicationDirPath())
      .absoluteFilePath(QStringLiteral("../../tests/test_QtEDMSafetyControls.adl"));
  QVERIFY2(window.loadFromFile(fixture, &error), qPrintable(error));
  auto *symbol = window.ledMonitorElements_.first();
  QVERIFY(symbol->isQtedmSymbol());
  const int undoIndex = window.undoStack()->index();
  bool checked = false;
  QTimer::singleShot(0, &window, [&]() {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    const auto closeDialog = qScopeGuard([dialog]() {
      if (dialog->isVisible()) {
        dialog->reject();
      }
    });
    auto *table = dialog->findChild<QTableWidget *>();
    auto *buttons = dialog->findChild<QDialogButtonBox *>();
    QVERIFY(table);
    QVERIFY(buttons);
    table->setCurrentCell(2, column);
    table->editItem(table->item(2, column));
    auto *editor = table->findChild<QLineEdit *>();
    QVERIFY(editor);
    editor->setText(invalidText);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY2(dialog->isVisible(), "Invalid endpoints must not close the editor");
    auto *notice = dialog->findChild<QLabel *>(
        QStringLiteral("qtedmSymbolValidationError"));
    QVERIFY(notice);
    QVERIFY(notice->isVisible());
    QVERIFY(notice->text().contains(QStringLiteral("State 3")));
    QVERIFY(notice->text().contains(column == 0 ? QStringLiteral("minimum")
                                              : QStringLiteral("maximum")));
    QCOMPARE(symbol->symbolStates().at(2).minimum, 3.0);
    QCOMPARE(symbol->symbolStates().at(2).maximum, 10.0);
    QVERIFY(!window.isDirty());
    QCOMPARE(window.undoStack()->index(), undoIndex);
    editor = qobject_cast<QLineEdit *>(table->indexWidget(table->currentIndex()));
    if (!editor) {
      table->editItem(table->item(2, column));
      editor = qobject_cast<QLineEdit *>(table->indexWidget(table->currentIndex()));
    }
    QVERIFY(editor);
    editor->setFocus();
    editor->setText(column == 0 ? QStringLiteral("4.5")
                               : QStringLiteral("12.5"));
    buttons->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog->result(), int(QDialog::Accepted));
    checked = true;
  });
  window.showQtedmExtensionProperties(symbol);
  QVERIFY(checked);
  QVERIFY(window.isDirty());
  QCOMPARE(symbol->symbolStates().at(2).minimum, column == 0 ? 4.5 : 3.0);
  QCOMPARE(symbol->symbolStates().at(2).maximum, column == 1 ? 12.5 : 10.0);
  window.triggerUndo();
  QVERIFY(!window.isDirty());
  QCOMPARE(window.ledMonitorElements_.first()->symbolStates().at(2).minimum, 3.0);
}

void TestObserveOnlyControls::spinBoxPropertiesPreserveExtremeSteps()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QFont(), QFont(), state);
  auto *spin = new SetpointControlElement(window.centralWidget());
  spin->setQtedmSpinBox(true);
  for (double step : {1e-15, 2e12, 1e100}) {
    spin->setStepSize(step);
    bool checked = false;
    QTimer::singleShot(0, &window, [&]() {
      auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      QVERIFY(dialog);
      const auto close = qScopeGuard([&]() { dialog->reject(); });
      auto *edit = dialog->findChild<QLineEdit *>(
          QStringLiteral("qtedmSpinBoxStepEdit"));
      auto *buttons = dialog->findChild<QDialogButtonBox *>();
      QVERIFY(edit);
      QVERIFY(buttons);
      QVERIFY(edit->text().toDouble() == step);
      edit->setText(QStringLiteral("0"));
      buttons->button(QDialogButtonBox::Ok)->click();
      QVERIFY(dialog->isVisible());
      edit->setText(QString::number(step, 'g', 17));
      buttons->button(QDialogButtonBox::Ok)->click();
      checked = true;
    });
    window.showQtedmExtensionProperties(spin);
    QVERIFY(checked);
    QVERIFY(spin->stepSize() == step);
  }
}

void TestObserveOnlyControls::spinBoxStepsInItsFormat_data()
{
  QTest::addColumn<int>("format");
  QTest::addColumn<double>("value");
  QTest::addColumn<QString>("text");
  QTest::addColumn<int>("direction");
  QTest::addColumn<double>("expected");
  QTest::addColumn<QString>("edited");
  QTest::addColumn<bool>("signedInteger");

  QTest::newRow("decimal-up") << int(TextMonitorFormat::kDecimal)
      << 9.0 << QStringLiteral("9") << 1 << 10.0 << QString() << false;
  QTest::newRow("hex-up") << int(TextMonitorFormat::kHexadecimal)
      << 9.0 << QStringLiteral("0x9") << 1 << 10.0 << QString() << false;
  QTest::newRow("hex-down-negative") << int(TextMonitorFormat::kHexadecimal)
      << -4.0 << QStringLiteral("0xfffffffc") << -1 << -5.0 << QString()
      << true;
  QTest::newRow("octal-up") << int(TextMonitorFormat::kOctal)
      << 7.0 << QStringLiteral("7") << 1 << 8.0 << QString() << false;
  QTest::newRow("octal-down") << int(TextMonitorFormat::kOctal)
      << 8.0 << QStringLiteral("10") << -1 << 7.0 << QString() << false;
  QTest::newRow("hex-edited-up") << int(TextMonitorFormat::kHexadecimal)
      << 9.0 << QStringLiteral("0x9") << 1 << 33.0 << QStringLiteral("0x20")
      << true;
  QTest::newRow("hex-edited-negative-down")
      << int(TextMonitorFormat::kHexadecimal) << -4.0
      << QStringLiteral("0xfffffffc") << -1 << -11.0
      << QStringLiteral("0xfffffff6") << true;
  QTest::newRow("hex-edited-negative-up")
      << int(TextMonitorFormat::kHexadecimal) << -4.0
      << QStringLiteral("0xfffffffc") << 1 << -9.0
      << QStringLiteral("0xfffffff6") << true;
  QTest::newRow("octal-edited-negative-up") << int(TextMonitorFormat::kOctal)
      << -4.0 << QStringLiteral("-4") << 1 << -9.0
      << QStringLiteral("37777777766") << true;
}

/* The runtime reads a spin box's text in the control's format, so the
 * + and - buttons of a hexadecimal or octal control must send the stepped
 * value in that base: from 9, + must write 10, not "10" read as 16. Edited
 * text steps from its value as the runtime reads it, so 0xfffffff6 on a
 * long steps from -10 instead of writing the clamped high limit. */
void TestObserveOnlyControls::spinBoxStepsInItsFormat()
{
  QFETCH(int, format);
  QFETCH(double, value);
  QFETCH(QString, text);
  QFETCH(int, direction);
  QFETCH(double, expected);
  QFETCH(QString, edited);
  QFETCH(bool, signedInteger);

  SetpointControlElement spinbox;
  spinbox.setQtedmSpinBox(true);
  spinbox.setFormat(static_cast<TextMonitorFormat>(format));
  spinbox.setStepSize(1.0);
  spinbox.setPrecision(0);
  PvLimits limits = spinbox.limits();
  limits.lowSource = PvLimitSource::kDefault;
  limits.highSource = PvLimitSource::kDefault;
  limits.lowDefault = -100.0;
  limits.highDefault = 100.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 0;
  spinbox.setLimits(limits);
  spinbox.setSetpointChannel(QStringLiteral("__test:spinbox:format"));
  QStringList sent;
  spinbox.setActivationCallback([&sent](const QString &value) {
    sent.append(value);
  });
  spinbox.setExecuteMode(true);
  spinbox.setSetpointConnected(true);
  spinbox.setSetpointSignedInteger(signedInteger);
  spinbox.setSetpointWriteAccess(true);
  spinbox.setSetpointValue(value, text);
  if (!edited.isEmpty()) {
    auto *edit = spinbox.findChild<QLineEdit *>();
    QVERIFY(edit);
    edit->selectAll();
    QTest::keyClicks(edit, edited);
    QVERIFY(spinbox.isDirty());
  }
  auto *button = spinbox.findChild<QToolButton *>(direction > 0
      ? QStringLiteral("qtedmSpinBoxIncrementButton")
      : QStringLiteral("qtedmSpinBoxDecrementButton"));
  QVERIFY(button);
  button->click();
  QCOMPARE(sent.size(), 1);

  /* Read the text back as SetpointControlRuntime::parseNumericInput does. */
  bool ok = false;
  double written = 0.0;
  switch (static_cast<TextMonitorFormat>(format)) {
  case TextMonitorFormat::kHexadecimal:
    written = TextFormatUtils::integerInputValue(
        sent.first().toLongLong(&ok, 16), signedInteger);
    break;
  case TextMonitorFormat::kOctal:
    written = TextFormatUtils::integerInputValue(
        sent.first().toLongLong(&ok, 8), signedInteger);
    break;
  default:
    written = sent.first().toDouble(&ok);
    break;
  }
  QVERIFY2(ok, qPrintable(sent.first()));
  QCOMPARE(written, expected);
}

void TestObserveOnlyControls::symbolMappingLayoutAndDefaults()
{
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  const QString fixture = QDir(QCoreApplication::applicationDirPath())
      .absoluteFilePath(QStringLiteral("../../tests/test_QtEDMSafetyControls.adl"));
  QVERIFY2(window.loadFromFile(fixture, &error), qPrintable(error));
  auto *symbol = window.ledMonitorElements_.first();
  bool checked = false;
  QTimer::singleShot(0, &window, [&]() {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    const auto closeDialog = qScopeGuard([dialog]() {
      if (dialog->isVisible()) {
        dialog->reject();
      }
    });
    auto *table = dialog->findChild<QTableWidget *>();
    auto *count = dialog->findChild<QSpinBox *>();
    auto *buttons = dialog->findChild<QDialogButtonBox *>();
    QVERIFY(table);
    QVERIFY(count);
    QVERIFY(buttons);
    const QFontMetrics metrics(table->font());
    QVERIFY(table->columnWidth(2) >= metrics.horizontalAdvance("Starting") + 12);
    QVERIFY(table->columnWidth(3)
        >= metrics.horizontalAdvance("optional-running.png") + 12);
    count->setValue(4);
    QVERIFY(table->item(3, 0));
    QVERIFY(table->item(3, 1));
    QCOMPARE(table->item(3, 0)->text(), QStringLiteral("3"));
    QCOMPARE(table->item(3, 1)->text(), QStringLiteral("3"));
    /* Reversed endpoints remain supported by the symbol renderer. */
    table->item(2, 0)->setText(QStringLiteral("12"));
    table->item(2, 1)->setText(QStringLiteral("3"));
    buttons->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog->result(), int(QDialog::Accepted));
    checked = true;
  });
  window.showQtedmExtensionProperties(symbol);
  QVERIFY(checked);
  QCOMPARE(symbol->symbolStates().size(), 4);
  QCOMPARE(symbol->symbolStates().at(2).minimum, 12.0);
  QCOMPARE(symbol->symbolStates().at(2).maximum, 3.0);
  window.triggerUndo();
  QVERIFY(!window.isDirty());
  QCOMPARE(window.ledMonitorElements_.first()->symbolStates().size(), 3);
}

void TestObserveOnlyControls::extensionWidgetPropertiesRoundTripInMemory()
{
  LedMonitorElement symbol;
  symbol.setQtedmSymbol(true);
  LedMonitorElement::SymbolState state;
  state.minimum = -1.5;
  state.maximum = 2.5;
  state.color = QColor(QStringLiteral("#123456"));
  state.label = QStringLiteral("Mapped");
  state.imagePath = QStringLiteral("state.png");
  symbol.setSymbolStates({state});
  QVERIFY(symbol.isQtedmSymbol());
  QCOMPARE(symbol.symbolStates().first().label, QStringLiteral("Mapped"));
  QCOMPARE(symbol.symbolStates().first().minimum, -1.5);

  MessageButtonElement toggle;
  toggle.setQtedmToggle(true);
  toggle.resize(180, 44);
  toggle.setOffValue(QStringLiteral("-4"));
  toggle.setOnValue(QStringLiteral("7"));
  toggle.setOffLabel(QStringLiteral("Stopped"));
  toggle.setOnLabel(QStringLiteral("Running"));
  toggle.setConfirmationRequired(true);
  QVERIFY(toggle.isQtedmToggle());
  QCOMPARE(toggle.offValue(), QStringLiteral("-4"));
  QCOMPARE(toggle.onLabel(), QStringLiteral("Running"));
  QVERIFY(toggle.confirmationRequired());
  toggle.setExecuteMode(true);
  toggle.setRuntimeConnected(true);
  toggle.setRuntimeWriteAccess(false);
  toggle.setRuntimeToggleState(true, true);
  auto *toggleButton = toggle.findChild<QPushButton *>();
  QVERIFY(toggleButton);
  QVERIFY(!toggleButton->isEnabled());
  QVERIFY(toggleButton->isChecked());
  QCOMPARE(toggleButton->property("_qtedmToggleOn").toBool(), true);
  toggle.show();
  QCoreApplication::processEvents();
  const QImage readOnlyToggle = toggleButton->grab().toImage();
  QCOMPARE(toggleButton->cursor().shape(), Qt::ForbiddenCursor);
  QCOMPARE(toggle.cursor().shape(), Qt::ForbiddenCursor);
  toggle.setRuntimeWriteAccess(true);
  QVERIFY(toggleButton->isEnabled());
  QCoreApplication::processEvents();
  const QImage writableToggle = toggleButton->grab().toImage();
  const int centerX = readOnlyToggle.width() / 2;
  QCOMPARE(readOnlyToggle.pixelColor(centerX, 0),
      writableToggle.pixelColor(centerX, 0));
  QCOMPARE(readOnlyToggle.pixelColor(centerX, readOnlyToggle.height() - 1),
      writableToggle.pixelColor(centerX, writableToggle.height() - 1));
  QCOMPARE(toggleButton->cursor().shape(), Qt::ArrowCursor);
  QCOMPARE(toggle.cursor().shape(), Qt::ArrowCursor);
  toggleButton->click();
  QVERIFY(toggleButton->isChecked());
  toggle.setRuntimeToggleState(false, true);
  QCOMPARE(toggleButton->property("_qtedmToggleOn").toBool(), false);

  TextAreaElement textArea;
  textArea.setActivationCallback([](const QByteArray &) {});
  textArea.setExecuteMode(true);
  textArea.setRuntimeConnected(true);
  auto *textEditor = textArea.findChild<QTextEdit *>();
  QVERIFY(textEditor);
  QCOMPARE(textEditor->cursor().shape(), Qt::ForbiddenCursor);
  QCOMPARE(textEditor->viewport()->cursor().shape(), Qt::ForbiddenCursor);
  QCOMPARE(textArea.cursor().shape(), Qt::ForbiddenCursor);
  textArea.setRuntimeWriteAccess(true);
  QCOMPARE(textEditor->viewport()->cursor().shape(), Qt::IBeamCursor);
  QCOMPARE(textArea.cursor().shape(), Qt::ArrowCursor);
  textArea.setRuntimeWriteAccess(false);
  QCOMPARE(textEditor->viewport()->cursor().shape(), Qt::ForbiddenCursor);
  textArea.setRuntimeConnected(false);
  QCOMPARE(textEditor->viewport()->cursor().shape(), Qt::ArrowCursor);
  QCOMPARE(textArea.cursor().shape(), Qt::ArrowCursor);

  SetpointControlElement spinbox;
  spinbox.setQtedmSpinBox(true);
  spinbox.setStepSize(0.25);
  spinbox.setPrecision(3);
  PvLimits limits = spinbox.limits();
  limits.lowSource = PvLimitSource::kDefault;
  limits.highSource = PvLimitSource::kDefault;
  limits.lowDefault = -10.0;
  limits.highDefault = 10.0;
  spinbox.setLimits(limits);
  QVERIFY(spinbox.isQtedmSpinBox());
  QCOMPARE(spinbox.stepSize(), 0.25);
  QCOMPARE(spinbox.precision(), 3);
  QCOMPARE(spinbox.displayLowLimit(), -10.0);
  QCOMPARE(spinbox.displayHighLimit(), 10.0);
  spinbox.setSetpointChannel(QStringLiteral("__test:spinbox"));
  spinbox.setActivationCallback([](const QString &) {});
  spinbox.setExecuteMode(true);
  spinbox.setSetpointConnected(true);
  spinbox.setSetpointWriteAccess(false);
  const QList<QToolButton *> stepButtons =
      spinbox.findChildren<QToolButton *>();
  QCOMPARE(stepButtons.size(), 2);
  auto *decrementButton = spinbox.findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxDecrementButton"));
  auto *incrementButton = spinbox.findChild<QToolButton *>(
      QStringLiteral("qtedmSpinBoxIncrementButton"));
  QVERIFY(decrementButton);
  QVERIFY(incrementButton);
  QCOMPARE(decrementButton->text(), QStringLiteral("-"));
  QCOMPARE(incrementButton->text(), QStringLiteral("+"));
  QCOMPARE(decrementButton->accessibleName(),
      QStringLiteral("Decrease value"));
  QCOMPARE(incrementButton->accessibleName(),
      QStringLiteral("Increase value"));
  for (QToolButton *button : stepButtons) {
    QVERIFY(!button->isEnabled());
  }
  spinbox.setSetpointWriteAccess(true);
  for (QToolButton *button : stepButtons) {
    QVERIFY(button->isEnabled());
  }
}

void TestObserveOnlyControls::inlineColorMapsSurviveRenderingSaveAndUndo()
{
  QTemporaryDir directory(QDir(QCoreApplication::applicationDirPath())
      .filePath(QStringLiteral("colormap-test-XXXXXX")));
  QVERIFY(directory.isValid());
  const QString source = directory.filePath(QStringLiteral("colors.adl"));
  QFile fixture(source);
  QVERIFY(fixture.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray contents = QByteArrayLiteral(
      "file { name=\"colors.adl\" version=030122 }\n"
      "display { object { x=0 y=0 width=240 height=160 } clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=4 colors { 123456, ab3412, 234567, 345678, } }\n"
      "rectangle { object { x=10 y=10 width=30 height=30 } "
      "\"basic attribute\" { clr=2 fill=\"solid\" } }\n"
      "composite { object { x=60 y=10 width=40 height=40 } children { "
      "rectangle { object { x=65 y=15 width=20 height=20 } "
      "\"basic attribute\" { clr=3 fill=\"solid\" } } } }\n"
      "valuator { object { x=10 y=80 width=100 height=20 } "
      "control { clr=2 bclr=0 } }\n");
  QCOMPARE(fixture.write(contents), qint64(contents.size()));
  fixture.close();

  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(source, &error), qPrintable(error));
  auto verifyColors = [](DisplayWindow &display) {
    QCOMPARE(display.rectangleElements_.size(), 2);
    QCOMPARE(display.sliderElements_.size(), 1);
    QCOMPARE(display.displayArea_->palette().color(QPalette::WindowText),
        QColor(0xab, 0x34, 0x12));
    QCOMPARE(display.displayArea_->palette().color(QPalette::Window),
        QColor(0x12, 0x34, 0x56));
    QCOMPARE(display.rectangleElements_.at(0)->color(), QColor(0x23, 0x45, 0x67));
    QCOMPARE(display.rectangleElements_.at(1)->color(), QColor(0x34, 0x56, 0x78));
    QCOMPARE(display.sliderElements_.first()->foregroundColor(),
        QColor(0x23, 0x45, 0x67));
    RectangleElement *rectangle = display.rectangleElements_.first();
    QImage rendered(rectangle->size(), QImage::Format_ARGB32);
    rendered.fill(Qt::transparent);
    rectangle->render(&rendered);
    QCOMPARE(rendered.pixelColor(rendered.width() / 2, rendered.height() / 2),
        QColor(0x23, 0x45, 0x67));
  };
  verifyColors(window);

  /* A second display must not inherit another window's custom palette. */
  DisplayWindow defaultWindow(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  defaultWindow.setAttribute(Qt::WA_DeleteOnClose, false);
  QCOMPARE(defaultWindow.colorForIndex(0), QColor(Qt::white));

  const QString savedPath = directory.filePath(QStringLiteral("saved.adl"));
  QVERIFY(window.writeAdlFile(savedPath));
  QFile saved(savedPath);
  QVERIFY(saved.open(QIODevice::ReadOnly | QIODevice::Text));
  const QByteArray savedContents = saved.readAll();
  const auto document = AdlParser::parse(QString::fromLatin1(savedContents), &error);
  QVERIFY2(document.has_value(), qPrintable(error));
  const AdlNode *map = ::findChild(*document, QStringLiteral("color map"));
  QVERIFY(map);
  QCOMPARE(propertyValue(*map, QStringLiteral("ncolors")), QStringLiteral("4"));
  const AdlNode *values = ::findChild(*map, QStringLiteral("colors"));
  QVERIFY(values);
  QCOMPARE(values->properties.size(), 4);
  QCOMPARE(values->properties.at(2).value, QStringLiteral("234567"));
  const AdlNode *display = ::findChild(*document, QStringLiteral("display"));
  QVERIFY(display);
  QCOMPARE(propertyValue(*display, QStringLiteral("clr")), QStringLiteral("1"));

  DisplayWindow reopened(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  reopened.setAttribute(Qt::WA_DeleteOnClose, false);
  QVERIFY2(reopened.loadFromFile(savedPath, &error), qPrintable(error));
  verifyColors(reopened);
  const QByteArray undoState = window.serializeStateForUndo(source);
  window.rectangleElements_.first()->setForegroundColor(QColor(Qt::red));
  QVERIFY(window.restoreSerializedState(undoState));
  verifyColors(window);

  /* Legacy decimal RGB maps must produce the same colors after conversion. */
  const QByteArray legacyState = QByteArrayLiteral(
      "display { object { width=100 height=80 } clr=1 bclr=0 }\n"
      "\"color map\" { ncolors=2 "
      "dl_color { r=18 g=52 b=86 } dl_color { r=171 g=52 b=18 } }\n");
  QVERIFY(window.restoreSerializedState(legacyState));
  QCOMPARE(window.colorForIndex(0), QColor(0x12, 0x34, 0x56));
  QCOMPARE(window.colorForIndex(1), QColor(0xab, 0x34, 0x12));
  QVERIFY(window.restoreSerializedState(undoState));
  verifyColors(window);

  /* A later file without an inline map returns to the default palette. */
  QVERIFY(window.restoreSerializedState(QByteArrayLiteral(
      "display { object { width=100 height=80 } clr=14 bclr=0 }\n")));
  QCOMPARE(window.colorForIndex(0), QColor(Qt::white));
}

void TestObserveOnlyControls::invalidInlineColorMapPreservesLoadedDisplay()
{
  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  const QByteArray valid = QByteArrayLiteral(
      "display { object { width=100 height=80 } clr=0 bclr=0 }\n"
      "\"color map\" { ncolors=1 colors { 123456, } }\n");
  QVERIFY(window.restoreSerializedState(valid));
  const QList<QByteArray> invalid = {
      QByteArrayLiteral("\"color map\" { ncolors=66 colors { 123456, } }"),
      QByteArrayLiteral("\"color map\" { ncolors=2 colors { 123456, } }"),
      QByteArrayLiteral("\"color map\" { ncolors=1 colors { nothex, } }"),
  };
  for (const QByteArray &map : invalid) {
    QVERIFY(!window.restoreSerializedState(map));
    QCOMPARE(window.colorForIndex(0), QColor(0x12, 0x34, 0x56));
  }
}


void TestObserveOnlyControls::macroExpansionIsBoundedBeforeParsing()
{
  QString output;
  QString error;
  QHash<QString, QString> macros;
  macros.insert(QStringLiteral("A"), QStringLiteral("$(B)"));
  macros.insert(QStringLiteral("B"), QString::fromUtf8("\xe4\xb8\x96\xe7\x95\x8c"));
  QVERIFY(DisplayWindow::applyMacroSubstitutions(
      QStringLiteral("hello $(A) $(unknown)"), macros, &output, &error));
  QCOMPARE(output, QString::fromUtf8("hello \xe4\xb8\x96\xe7\x95\x8c $(unknown)"));
  QVERIFY(error.isEmpty());

  macros.clear();
  macros.insert(QStringLiteral("M"), QStringLiteral("$(M)$(M)"));
  QVERIFY(DisplayWindow::applyMacroSubstitutions(QStringLiteral("$(M)"),
      macros, &output, &error));
  QCOMPARE(output, QStringLiteral("$(M)").repeated(1024));

  /* This recursive input would exceed the parser cap during expansion. */
  macros[QStringLiteral("M")] = QString(64 * 1024, QLatin1Char('x'))
      + QStringLiteral("$(M)$(M)");
  QVERIFY(!DisplayWindow::applyMacroSubstitutions(QStringLiteral("$(M)"),
      macros, &output, &error));
  QVERIFY(output.isEmpty());
  QVERIFY(error.contains(QStringLiteral("Macro expansion exceeds maximum size")));

  /* UTF-8 output bytes are checked before appending multibyte values. */
  macros[QStringLiteral("M")] = QString(kMaximumAdlInputBytes / 3 + 1,
      QChar(0x20ac));
  QVERIFY(!DisplayWindow::applyMacroSubstitutions(QStringLiteral("$(M)"),
      macros, &output, &error));
  QVERIFY(output.isEmpty());

  QTemporaryDir directory(QDir(QCoreApplication::applicationDirPath())
      .filePath(QStringLiteral("macro-test-XXXXXX")));
  QVERIFY(directory.isValid());
  const QString source = directory.filePath(QStringLiteral("macro.adl"));
  QFile fixture(source);
  QVERIFY(fixture.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray contents = QByteArrayLiteral(
      "file { name=\"macro.adl\" version=030122 }\n"
      "display { object { width=100 height=80 } }\n"
      "text { object { x=0 y=0 width=30 height=20 } textix=\"$(M)\" }\n");
  QCOMPARE(fixture.write(contents), qint64(contents.size()));
  fixture.close();
  auto state = std::make_shared<DisplayState>();
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QVERIFY(window.restoreSerializedState(QByteArrayLiteral(
      "display { object { width=100 height=80 } }\n"
      "rectangle { object { x=0 y=0 width=20 height=20 } }\n")));
  QVERIFY(!window.loadFromFile(source, &error, macros));
  QVERIFY(error.contains(QStringLiteral("Macro expansion exceeds maximum size")));
  QCOMPARE(window.rectangleElements_.size(), 1);
  QVERIFY(window.textElements_.isEmpty());
}

void TestObserveOnlyControls::compositeFilesInheritDisplayMacros()
{
  /* ADEiger-style screens name their panels with "composite file" and no
   * macros, relying on MEDM to resolve $(P)$(R) from the display's macros
   * (epics-extensions/medm#11). Nested composites use the macros of the
   * composite that contains them. */
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const auto writeAdl = [&directory](const QString &name,
      const QByteArray &body) {
    QFile file(directory.filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
      return false;
    }
    const QByteArray contents = "file { name=\"" + name.toUtf8()
        + "\" version=030122 }\n"
          "display { object { width=200 height=100 } }\n" + body;
    return file.write(contents) == contents.size();
  };
  QVERIFY(writeAdl(QStringLiteral("inner.adl"),
      "\"text update\" { object { x=0 y=0 width=100 height=20 }\n"
      "  monitor { chan=\"$(P)$(R)Inner_RBV\" } }\n"));
  QVERIFY(writeAdl(QStringLiteral("panel.adl"),
      "\"text update\" { object { x=0 y=0 width=100 height=20 }\n"
      "  monitor { chan=\"$(P)$(R)Model_RBV\" } }\n"
      "composite { object { x=0 y=30 width=100 height=20 }\n"
      "  \"composite name\"=\"\" \"composite file\"=\"inner.adl\" }\n"));
  QVERIFY(writeAdl(QStringLiteral("parent.adl"),
      "composite { object { x=0 y=0 width=100 height=50 }\n"
      "  \"composite name\"=\"\" \"composite file\"=\"panel.adl\" }\n"
      "composite { object { x=0 y=50 width=100 height=50 }\n"
      "  \"composite name\"=\"\"\n"
      "  \"composite file\"=\"panel.adl;R=image1:\" }\n"));

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QHash<QString, QString> macros;
  macros.insert(QStringLiteral("P"), QStringLiteral("13EIG1:"));
  macros.insert(QStringLiteral("R"), QStringLiteral("cam1:"));
  QString error;
  QVERIFY2(window.loadFromFile(directory.filePath(QStringLiteral(
      "parent.adl")), &error, macros), qPrintable(error));

  QCOMPARE(window.compositeElements_.size(), 4);
  QStringList channels;
  for (TextMonitorElement *monitor : window.textMonitorElements_) {
    channels.append(monitor->channel(0));
  }
  channels.sort();
  QCOMPARE(channels, QStringList({
      QStringLiteral("13EIG1:cam1:Inner_RBV"),
      QStringLiteral("13EIG1:cam1:Model_RBV"),
      QStringLiteral("13EIG1:image1:Inner_RBV"),
      QStringLiteral("13EIG1:image1:Model_RBV")}));
  QCOMPARE(window.macroDefinitions_, macros);
}

void TestObserveOnlyControls::oversizedRelatedDisplayStaysFitted_data()
{
  QTest::addColumn<bool>("replace");
  QTest::newRow("add") << false;
  QTest::newRow("replace") << true;
}

void TestObserveOnlyControls::oversizedRelatedDisplayStaysFitted()
{
#if !defined(Q_OS_MACOS)
  QSKIP("Cocoa oversized-window compositor behavior is macOS-specific");
#else
  if (QGuiApplication::platformName() != QStringLiteral("cocoa")) {
    QSKIP("Requires Qt's native Cocoa platform");
  }
  QFETCH(bool, replace);
  QScreen *screen = QGuiApplication::primaryScreen();
  QVERIFY(screen);
  const QSize available = screen->availableGeometry().size();
  const QSize oversized(available.width() + 400, available.height() + 300);
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  QFile childFile(directory.filePath(QStringLiteral("child.adl")));
  QVERIFY(childFile.open(QIODevice::WriteOnly));
  childFile.write(QStringLiteral(
      "file { version=030122 }\n"
      "display { object { width=%1 height=%2 } }\n"
      "rectangle { object { x=%3 y=%4 width=60 height=60 } }\n")
      .arg(oversized.width()).arg(oversized.height())
      .arg(oversized.width() - 100).arg(oversized.height() - 100).toUtf8());
  childFile.close();
  QFile launcherFile(directory.filePath(QStringLiteral("launcher.adl")));
  QVERIFY(launcherFile.open(QIODevice::WriteOnly));
  launcherFile.write("file { version=030122 }\n"
      "display { object { width=300 height=120 } }\n"
      "\"related display\" { object { width=200 height=40 }\n"
      "display[0] { label=\"Open\" name=\"child.adl\" } }\n");
  launcherFile.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = false;
  DisplayWindow launcher(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  launcher.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(launcher.loadFromFile(launcherFile.fileName(), &error),
      qPrintable(error));
  launcher.show();
  launcher.enterExecuteMode();
  QTest::qWait(150);
  auto *related = launcher.relatedDisplayElements_.first();
  related->setEntryMode(0, replace ? RelatedDisplayMode::kReplace
                                  : RelatedDisplayMode::kAdd);
  launcher.handleRelatedDisplayActivation(related, 0, Qt::NoModifier);
  DisplayWindow *child = replace ? &launcher : state->displays.last().data();
  QVERIFY(child);
  const auto cleanup = qScopeGuard([&]() {
    if (!replace) {
      delete child;
    }
  });
  /* Cocoa can expose the first child window after the post-show timers.
   * Wait for execute mode and its geometry instead of assuming that window
   * exposure and both deferred resizes finish within 200 milliseconds. */
  QVERIFY(QTest::qWaitForWindowExposed(child));
  QTest::qWait(200); // Include both deferred post-show geometry callbacks.
  QTRY_VERIFY(child->executeModeActive_);
  QTRY_VERIFY(child->width() <= available.width());
  QTRY_VERIFY(child->height() <= available.height());
  QCOMPARE(child->rectangleElements_.size(), 1);
  QTRY_VERIFY(child->displayArea_->rect().contains(
      child->rectangleElements_.first()->geometry()));
  const qreal originalAspect = qreal(oversized.width()) / oversized.height();
  QTRY_VERIFY(std::abs(originalAspect - qreal(child->displayArea_->width())
      / child->displayArea_->height()) < 0.02);
#endif
}

void TestObserveOnlyControls::monitorGeometrySurvivesDeferredResize_data()
{
  QTest::addColumn<bool>("scaleMonitor");
  QTest::addColumn<QSize>("requested");
  QTest::newRow("bar-large") << false << QSize(96, 144);
  QTest::newRow("bar-small") << false << QSize(12, 14);
  QTest::newRow("scale-large") << true << QSize(96, 144);
  QTest::newRow("scale-small") << true << QSize(12, 14);
}

void TestObserveOnlyControls::monitorGeometrySurvivesDeferredResize()
{
  QFETCH(bool, scaleMonitor);
  QFETCH(QSize, requested);
  QWidget parent;
  const auto check = [&requested](auto &element) {
    QVERIFY(!element.isVisible());
    element.resize(requested);
    element.setExecuteMode(true);
    QCOMPARE(element.size(), requested);
    element.setRuntimeConnected(true);
    QCOMPARE(element.size(), requested.expandedTo(QSize(20, 20)));
    element.setRuntimeConnected(false);
    QCOMPARE(element.size(), requested);
    element.setExecuteMode(false);
    QCOMPARE(element.size(), requested);
  };
  if (scaleMonitor) {
    ScaleMonitorElement element(&parent);
    check(element);
  } else {
    BarMonitorElement element(&parent);
    check(element);
  }
}

/* Xc's Indicator (xc/Indicator.c) frames the value box with a depressed
 * Rect3d and prints the channel's value in it, while only the diamond
 * stops at the limits. */
void TestObserveOnlyControls::wheelSwitchStepsAsXcIncrementValue_data()
{
  QTest::addColumn<double>("high");
  QTest::addColumn<QString>("format");
  QTest::addColumn<double>("value");
  QTest::addColumn<int>("key");
  QTest::addColumn<bool>("writes");
  QTest::addColumn<double>("expected");

  QTest::newRow("rounds-to-format") << 10.0 << QString() << 1.23456
      << int(Qt::Key_Up) << true << 1.24;
  QTest::newRow("page-inside-limit") << 1.0 << QString() << 0.85
      << int(Qt::Key_PageUp) << true << 0.95;
  QTest::newRow("page-stops-short-of-limit") << 1.0 << QString() << 0.95
      << int(Qt::Key_PageUp) << false << 0.0;
  QTest::newRow("page-stops-at-format-bound") << 1000.0
      << QStringLiteral("%4.1f") << 9.5 << int(Qt::Key_PageUp) << false << 0.0;
}

/* Xc's increment_value() rounds the stepped value with the format's
 * sprintf() and atof() and does nothing when the result would pass the
 * nearer of the limit and the largest value the format shows. QtEDM wrote
 * 1.24456 for a 0.01 step from 1.23456, wrote the limit 1 for a 0.1 step
 * from 0.95, and wrote 10.5 where a %4.1f format ends at 9.9. */
void TestObserveOnlyControls::wheelSwitchStepsAsXcIncrementValue()
{
  QFETCH(double, high);
  QFETCH(QString, format);
  QFETCH(double, value);
  QFETCH(int, key);
  QFETCH(bool, writes);
  QFETCH(double, expected);
  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(200, 50);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = high;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 2;
  element.setLimits(limits);
  if (!format.isEmpty()) {
    element.setFormat(format);
  }
  QList<double> sent;
  element.setActivationCallback([&sent](double next) { sent.append(next); });
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);
  element.setRuntimeValue(value);
  QTest::keyClick(&element, static_cast<Qt::Key>(key));
  if (!writes) {
    QVERIFY2(sent.isEmpty(), qPrintable(QString::number(sent.value(0))));
    return;
  }
  QCOMPARE(sent.size(), 1);
  QCOMPARE(sent.first(), expected);
}

/* Channel limits pass through float, as in MEDM, so a HOPR beyond its
 * range becomes infinite. A drag then wrote the raw 0 to 1 position of the
 * thumb whatever the limits; MEDM would compute infinity. Such a slider now
 * starts no drag, and a click in its trough steps toward the side of the
 * thumb it is on: right of the thumb, 5 steps to 6. */
void TestObserveOnlyControls::sliderWithInfiniteLimitWritesNoPosition()
{
  SliderElement slider;
  slider.resize(200, 30);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:infinite-limit"));
  slider.setIncrement(1.0);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(0.0, std::numeric_limits<double>::infinity());
  slider.setRuntimeValue(5.0);
  QList<double> writes;
  slider.setActivationCallback([&](double next) { writes.append(next); });
  slider.show();
  const QPoint thumb(120, 15);
  QTest::mousePress(&slider, Qt::LeftButton, Qt::NoModifier, thumb);
  QTest::mouseMove(&slider, thumb + QPoint(10, 0));
  QTest::mouseRelease(&slider, Qt::LeftButton, Qt::NoModifier,
      thumb + QPoint(10, 0));
  QVERIFY2(writes.isEmpty(), qPrintable(QString::number(writes.value(0))));
  QTest::mouseClick(&slider, Qt::LeftButton, Qt::NoModifier, QPoint(195, 15));
  QCOMPARE(writes, QList<double>({6.0}));
}

/* MEDM widens channel limits only when both are 0. A slider or wheel
 * switch whose channel reports 5 to 5 keeps them, so a step from 5 writes
 * nothing; QtEDM widened them to 5 to 6 and wrote 6. */
void TestObserveOnlyControls::equalChannelLimitsAreNotWidened()
{
  SliderElement slider;
  slider.resize(160, 24);
  slider.setLabel(MeterLabel::kNone);
  slider.setChannel(QStringLiteral("test:slider:equal-limits"));
  slider.setIncrement(1.0);
  slider.setExecuteMode(true);
  slider.setRuntimeConnected(true);
  slider.setRuntimeWriteAccess(true);
  slider.setRuntimeLimits(5.0, 5.0);
  slider.setRuntimeValue(5.0);
  QList<double> sliderWrites;
  slider.setActivationCallback([&](double next) { sliderWrites.append(next); });
  slider.show();
  QTest::keyClick(&slider, Qt::Key_Right);
  QVERIFY2(sliderWrites.isEmpty(),
      qPrintable(QString::number(sliderWrites.value(0))));

  QWidget parent;
  WheelSwitchElement wheel(&parent);
  wheel.resize(200, 50);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kChannel;
  limits.highSource = PvLimitSource::kChannel;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 1;
  wheel.setLimits(limits);
  QList<double> wheelWrites;
  wheel.setActivationCallback([&](double next) { wheelWrites.append(next); });
  wheel.setExecuteMode(true);
  wheel.setRuntimeConnected(true);
  wheel.setRuntimeWriteAccess(true);
  wheel.setRuntimeLimits(5.0, 5.0);
  wheel.setRuntimeValue(5.0);
  QTest::keyClick(&wheel, Qt::Key_PageUp);
  QVERIFY2(wheelWrites.isEmpty(),
      qPrintable(QString::number(wheelWrites.value(0))));
}

/* Xc's set_button_visibility() decides from the value limited to the
 * format's bounds. With limits 0 to 1, a %5.1f switch at 50 shows the Down
 * buttons of the ones and tenths, whose steps come back within the limits,
 * but not of the tens, and its arrow keys step only where a button shows.
 * QtEDM showed the tens Down button and its arrow key wrote 40. */
void TestObserveOnlyControls::wheelSwitchShowsButtonsAsXc()
{
  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(200, 50);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 1.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 1;
  element.setLimits(limits);
  element.setFormat(QStringLiteral("%5.1f"));
  QList<double> writes;
  element.setActivationCallback([&writes](double value) {
    writes.append(value);
  });
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);
  element.setRuntimeValue(50.0);
  QTest::keyClick(&element, Qt::Key_Left);
  QTest::keyClick(&element, Qt::Key_Left);
  QTest::keyClick(&element, Qt::Key_Down);
  QVERIFY2(writes.isEmpty(), qPrintable(QString::number(writes.value(0))));
  QTest::keyClick(&element, Qt::Key_Right);
  QTest::keyClick(&element, Qt::Key_Down);
  QCOMPARE(writes, QList<double>({49.0}));
}

void TestObserveOnlyControls::wheelSwitchStepsOutOfRangeValueAsXc()
{
  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(160, 40);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 1.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 1;
  element.setLimits(limits);
  QList<double> writes;
  element.setActivationCallback([&writes](double value) {
    writes.append(value);
  });
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);

  /* Xc's increment_value() moves a value above the limits down by the step
   * itself and refuses a step further out of range. A Page step is ten
   * steps of the 0.1 precision. */
  element.setRuntimeValue(50.0);
  QTest::keyClick(&element, Qt::Key_PageDown);
  QCOMPARE(writes.size(), 1);
  QVERIFY2(std::abs(writes.last() - 49.0) < 1e-9,
      qPrintable(QString::number(writes.last())));
  element.setRuntimeValue(50.0);
  QTest::keyClick(&element, Qt::Key_PageUp);
  QCOMPARE(writes.size(), 1);

  element.setRuntimeValue(-5.0);
  QTest::keyClick(&element, Qt::Key_PageUp);
  QCOMPARE(writes.size(), 2);
  QVERIFY2(std::abs(writes.last() + 4.0) < 1e-9,
      qPrintable(QString::number(writes.last())));
  element.setRuntimeValue(-5.0);
  QTest::keyClick(&element, Qt::Key_PageDown);
  QCOMPARE(writes.size(), 2);

  /* As in Xc, a step from inside the limits that would pass one does
   * nothing; a step that reaches it exactly is taken, and none is taken
   * from the limit outward. */
  element.setRuntimeValue(0.5);
  QTest::keyClick(&element, Qt::Key_PageUp);
  QCOMPARE(writes.size(), 2);
  element.setRuntimeValue(0.0);
  QTest::keyClick(&element, Qt::Key_PageUp);
  QCOMPARE(writes.size(), 3);
  QCOMPARE(writes.last(), 1.0);
  element.setRuntimeValue(1.0);
  QTest::keyClick(&element, Qt::Key_PageUp);
  QCOMPARE(writes.size(), 3);
}

void TestObserveOnlyControls::compositeShowsImageChildWithDynamicVisibility()
{
  QWidget parent;
  parent.resize(200, 200);
  auto *composite = new CompositeElement(&parent);
  composite->setGeometry(10, 10, 100, 100);
  composite->setVisibilityMode(TextVisibilityMode::kIfNotZero);
  composite->setChannel(0, QStringLiteral("composite:image:visibility"));
  auto *image = new ImageElement(composite);
  image->setGeometry(5, 5, 40, 40);
  composite->adoptChild(image);
  parent.show();
  QVERIFY(QTest::qWaitForWindowExposed(&parent));
  QVERIFY(image->isVisible());

  /* enterExecuteMode starts composites before images, and the composite
   * hides its children until its channel connects. */
  composite->setExecuteMode(true);
  image->setExecuteMode(true);
  QCoreApplication::processEvents();
  QVERIFY(!image->isVisible());
  composite->setChannelConnected(true);
  composite->setRuntimeVisible(true);
  QCoreApplication::processEvents();
  QVERIFY(image->isVisible());

  composite->setExecuteMode(false);
  image->setExecuteMode(false);
  QCoreApplication::processEvents();
  QVERIFY(image->isVisible());
}

/* MEDM's limitsAttributeInit() gives every limits block channel sources,
 * and QtEDM writes no block when all limits come from the channel. A
 * widget without a block must not fall back to the 0 to 1 default range,
 * which would also bound the values a slider or wheel switch writes. */
void TestObserveOnlyControls::limitWidgetsWithoutLimitsBlockUseChannelLimits()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("limits.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  file.write(
      "file { name=\"limits.adl\" version=030122 }\n"
      "display { object { x=0 y=0 width=300 height=200 } clr=1 bclr=4 }\n"
      "\"color map\" { ncolors=5 colors { ffffff, 000000, ff0000, 00ff00,"
      " bbbbbb, } }\n"
      "valuator { object { x=10 y=10 width=120 height=40 }\n"
      "  control { chan=\"limits:valuator\" clr=1 bclr=4 }\n"
      "  label=\"none\" }\n"
      "\"wheel switch\" { object { x=10 y=60 width=120 height=40 }\n"
      "  control { chan=\"limits:wheel\" clr=1 bclr=4 } }\n"
      "indicator { object { x=10 y=110 width=120 height=40 }\n"
      "  monitor { chan=\"limits:indicator\" clr=1 bclr=4 } }\n"
      "valuator { object { x=150 y=10 width=120 height=40 }\n"
      "  control { chan=\"limits:valuator:default\" clr=1 bclr=4 }\n"
      "  label=\"none\"\n"
      "  limits { loprSrc=\"default\" hoprSrc=\"default\""
      " hoprDefault=5 } }\n");
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(),
      std::weak_ptr<DisplayState>(state));
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  QCOMPARE(window.sliderElements_.size(), 2);
  QCOMPARE(window.wheelSwitchElements_.size(), 1);
  QCOMPARE(window.scaleMonitorElements_.size(), 1);
  const auto isChannel = [](const PvLimits &limits) {
    return limits.lowSource == PvLimitSource::kChannel
        && limits.highSource == PvLimitSource::kChannel
        && limits.precisionSource == PvLimitSource::kChannel;
  };
  QVERIFY(isChannel(window.sliderElements_.at(0)->limits()));
  QVERIFY(isChannel(window.wheelSwitchElements_.first()->limits()));
  QVERIFY(isChannel(window.scaleMonitorElements_.first()->limits()));
  const PvLimits explicitLimits = window.sliderElements_.at(1)->limits();
  QCOMPARE(explicitLimits.lowSource, PvLimitSource::kDefault);
  QCOMPARE(explicitLimits.highSource, PvLimitSource::kDefault);
  QCOMPARE(explicitLimits.highDefault, 5.0);
}

/* Until its channel sends a value, a connected bar must not print the
 * sample value it draws in the editor, 65% of the display range here, as
 * though the channel had sent it. */
void TestObserveOnlyControls::barValueBoxShowsNoValueBeforeFirstValue()
{
  QWidget parent;
  BarMonitorElement element(&parent);
  element.resize(160, 40);
  element.setLabel(MeterLabel::kLimits);
  element.setDirection(BarDirection::kRight);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(QColor(200, 200, 200));
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 10.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 1;
  element.setLimits(limits);
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  const auto render = [&element]() {
    QImage image(element.size(), QImage::Format_RGB32);
    element.render(&image);
    return image;
  };
  const QImage withoutValue = render();
  element.setRuntimeValue(6.5);
  const QImage sampleValue = render();
  QVERIFY(withoutValue != sampleValue);
}

/* A channel that reconnects as a type other than enum keeps the buttons of
 * its earlier connection; as in MEDM, which creates none, they must not
 * write the button index to it. */
void TestObserveOnlyControls::choiceButtonDoesNotWriteChannelThatIsNotEnum()
{
  auto &soft = SoftPvRegistry::instance();
  const QString name = QStringLiteral("__test:choice_not_enum");
  soft.registerName(name, true);
  soft.setConnected(name, true);
  registeredNames_.append(name);
  soft.publishValue(name, 5.0);

  ChoiceButtonElement element;
  element.setChannel(name);
  ChoiceButtonRuntime runtime(&element);
  runtime.channelName_ = name;
  runtime.started_ = true;
  runtime.connected_ = true;
  runtime.lastWriteAccess_ = true;
  runtime.notEnum_ = true;
  runtime.handleActivation(1);

  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 5.0);
  runtime.started_ = false;
}

/* After a write, a menu or choice button shows the IOC's next value even
 * when it has not changed, as MEDM does. An IOC that rejects the write and
 * posts the value it holds must not leave the operator's choice shown. */
void TestObserveOnlyControls::enumControlsShowIocValueAfterWrite()
{
  auto &soft = SoftPvRegistry::instance();
  const QString name = QStringLiteral("__test:enum_rejected_write");
  soft.registerName(name, true);
  soft.setConnected(name, true);
  registeredNames_.append(name);

  SharedChannelData data;
  data.connected = true;
  data.hasValue = true;
  data.isEnum = true;
  data.nativeFieldType = DBF_ENUM;
  data.enumValue = 0;
  data.enumStrings = QStringList{QStringLiteral("Off"), QStringLiteral("On")};

  MenuElement menu;
  menu.setChannel(name);
  menu.setExecuteMode(true);
  MenuRuntime menuRuntime(&menu);
  menuRuntime.channelName_ = name;
  menuRuntime.started_ = true;
  menuRuntime.connected_ = true;
  menuRuntime.lastReadAccessKnown_ = true;
  menuRuntime.lastReadAccess_ = true;
  menuRuntime.lastWriteAccess_ = true;
  menuRuntime.handleChannelData(data);
  auto *combo = menu.findChild<QComboBox *>();
  QVERIFY(combo);
  QCOMPARE(combo->currentIndex(), 0);
  {
    const QSignalBlocker blocker(combo);
    combo->setCurrentIndex(1);
  }
  menuRuntime.handleActivation(1);
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 1.0);
  menuRuntime.handleChannelData(data);
  QCOMPARE(combo->currentIndex(), 0);
  menuRuntime.started_ = false;

  ChoiceButtonElement choice;
  choice.setChannel(name);
  choice.setExecuteMode(true);
  ChoiceButtonRuntime choiceRuntime(&choice);
  choiceRuntime.channelName_ = name;
  choiceRuntime.started_ = true;
  choiceRuntime.connected_ = true;
  choiceRuntime.lastReadAccessKnown_ = true;
  choiceRuntime.lastReadAccess_ = true;
  choiceRuntime.lastWriteAccess_ = true;
  choiceRuntime.handleChannelData(data);
  auto *group = choice.findChild<QButtonGroup *>();
  QVERIFY(group);
  QCOMPARE(group->checkedId(), 0);
  {
    const QSignalBlocker blocker(group);
    QVERIFY(group->button(1));
    group->button(1)->setChecked(true);
  }
  choiceRuntime.handleActivation(1);
  choiceRuntime.handleChannelData(data);
  QCOMPARE(group->checkedId(), 0);
  choiceRuntime.started_ = false;
}

/* The same for a wheel switch. What it shows is seen through its next
 * step: from 50, PageUp writes 60, the IOC rejects it and posts 50, and
 * PageUp writes 60 again. A switch still showing 60 would write 70. */
void TestObserveOnlyControls::wheelSwitchShowsIocValueAfterWrite()
{
  auto &soft = SoftPvRegistry::instance();
  const QString name = QStringLiteral("__test:wheel_rejected_write");
  soft.registerName(name, true);
  soft.setConnected(name, true);
  registeredNames_.append(name);

  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(160, 40);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 100.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 0;
  element.setLimits(limits);
  element.setChannel(name);
  element.setExecuteMode(true);
  WheelSwitchRuntime runtime(&element);
  runtime.channelName_ = name;
  runtime.started_ = true;
  runtime.connected_ = true;
  runtime.lastWriteAccess_ = true;
  QList<double> writes;
  element.setActivationCallback([&writes, &runtime](double value) {
    writes.append(value);
    runtime.handleActivation(value);
  });
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);

  SharedChannelData data;
  data.connected = true;
  data.hasValue = true;
  data.isNumeric = true;
  data.numericValue = 50.0;
  runtime.handleChannelData(data);

  QTest::keyClick(&element, Qt::Key_PageUp);
  SoftPvInfoSnapshot snapshot;
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 60.0);
  runtime.handleChannelData(data);
  QTest::keyClick(&element, Qt::Key_PageUp);
  QCOMPARE(writes, QList<double>({60.0, 60.0}));
  runtime.started_ = false;
}

/* A write that could not be made at all, here to a PV that accepts none,
 * is followed by no value from the channel. The control showed the
 * operator's choice before asking for the write and must go back to the
 * channel's value by itself, as the slider does. The menu, choice button
 * and wheel switch kept showing the choice. */
void TestObserveOnlyControls::controlsShowChannelValueWhenWriteIsNotMade_data()
{
  QTest::addColumn<QString>("control");

  QTest::newRow("menu") << QStringLiteral("menu");
  QTest::newRow("choice-button") << QStringLiteral("choice button");
  QTest::newRow("wheel-switch") << QStringLiteral("wheel switch");
}

void TestObserveOnlyControls::controlsShowChannelValueWhenWriteIsNotMade()
{
  QFETCH(QString, control);
  auto &soft = SoftPvRegistry::instance();
  const QString name = QStringLiteral("__test:write_not_made");
  soft.registerName(name, false);
  soft.setConnected(name, true);
  registeredNames_.append(name);

  SharedChannelData data;
  data.connected = true;
  data.hasValue = true;
  data.isEnum = true;
  data.nativeFieldType = DBF_ENUM;
  data.enumValue = 0;
  data.enumStrings = QStringList{QStringLiteral("Off"), QStringLiteral("On")};

  if (control == QLatin1String("menu")) {
    MenuElement menu;
    menu.setChannel(name);
    menu.setExecuteMode(true);
    MenuRuntime menuRuntime(&menu);
    menuRuntime.channelName_ = name;
    menuRuntime.started_ = true;
    menuRuntime.connected_ = true;
    menuRuntime.lastReadAccessKnown_ = true;
    menuRuntime.lastReadAccess_ = true;
    menuRuntime.lastWriteAccess_ = true;
    menuRuntime.handleChannelData(data);
    auto *combo = menu.findChild<QComboBox *>();
    QVERIFY(combo);
    QCOMPARE(combo->currentIndex(), 0);
    {
      const QSignalBlocker blocker(combo);
      combo->setCurrentIndex(1);
    }
    menuRuntime.handleActivation(1);
    QCOMPARE(combo->currentIndex(), 0);
    menuRuntime.started_ = false;
    return;
  }

  if (control == QLatin1String("choice button")) {
    ChoiceButtonElement choice;
    choice.setChannel(name);
    choice.setExecuteMode(true);
    ChoiceButtonRuntime choiceRuntime(&choice);
    choiceRuntime.channelName_ = name;
    choiceRuntime.started_ = true;
    choiceRuntime.connected_ = true;
    choiceRuntime.lastReadAccessKnown_ = true;
    choiceRuntime.lastReadAccess_ = true;
    choiceRuntime.lastWriteAccess_ = true;
    choiceRuntime.handleChannelData(data);
    auto *group = choice.findChild<QButtonGroup *>();
    QVERIFY(group);
    QCOMPARE(group->checkedId(), 0);
    {
      const QSignalBlocker blocker(group);
      QVERIFY(group->button(1));
      group->button(1)->setChecked(true);
    }
    choiceRuntime.handleActivation(1);
    QCOMPARE(group->checkedId(), 0);
    choiceRuntime.started_ = false;
    return;
  }

  /* The wheel switch is seen through its next step, as above: both PageUp
   * steps start from the channel's 50. */
  QWidget parent;
  WheelSwitchElement wheel(&parent);
  wheel.resize(160, 40);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 100.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 0;
  wheel.setLimits(limits);
  wheel.setChannel(name);
  wheel.setExecuteMode(true);
  WheelSwitchRuntime wheelRuntime(&wheel);
  wheelRuntime.channelName_ = name;
  wheelRuntime.started_ = true;
  wheelRuntime.connected_ = true;
  wheelRuntime.lastWriteAccess_ = true;
  QList<double> writes;
  wheel.setActivationCallback([&writes, &wheelRuntime](double value) {
    writes.append(value);
    wheelRuntime.handleActivation(value);
  });
  wheel.setRuntimeConnected(true);
  wheel.setRuntimeWriteAccess(true);
  SharedChannelData numeric;
  numeric.connected = true;
  numeric.hasValue = true;
  numeric.isNumeric = true;
  numeric.numericValue = 50.0;
  wheelRuntime.handleChannelData(numeric);
  QTest::keyClick(&wheel, Qt::Key_PageUp);
  QTest::keyClick(&wheel, Qt::Key_PageUp);
  QCOMPARE(writes, QList<double>({60.0, 60.0}));
  wheelRuntime.started_ = false;
}

/* A held button or arrow key repeats without forcing the write, so a step
 * to the value last sent was shown but not written. After the IOC rejects
 * the first step of a hold and the switch returns to the channel's 50, the
 * first repeat steps to 51 again: the switch showed 51 while the channel
 * held 50, and the next repeat wrote 52. Each repeat must write the value
 * it shows. */
void TestObserveOnlyControls::
    wheelSwitchRepeatWritesAgainAfterChannelValueReturns()
{
  QWidget parent;
  WheelSwitchElement element(&parent);
  element.resize(160, 40);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 100.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 0;
  element.setLimits(limits);
  QList<double> writes;
  element.setActivationCallback([&writes](double value) {
    writes.append(value);
  });
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  element.setRuntimeWriteAccess(true);
  element.setRuntimeValue(50.0);
  parent.show();
  QCoreApplication::processEvents();

  QTest::keyPress(&element, Qt::Key_Up);
  QCOMPARE(writes, QList<double>({51.0}));
  element.setRuntimeValue(50.0);
  QTRY_VERIFY2_WITH_TIMEOUT(writes.size() >= 2,
      "The held key did not repeat", 3000);
  QTest::keyRelease(&element, Qt::Key_Up);
  QCOMPARE(writes.at(1), 51.0);
}

void TestObserveOnlyControls::scaleMonitorValueBoxMatchesXcIndicator()
{
  QWidget parent;
  ScaleMonitorElement element(&parent);
  const QColor background(200, 200, 200);
  element.resize(160, 40);
  element.setLabel(MeterLabel::kLimits);
  element.setDirection(BarDirection::kRight);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(background);
  PvLimits limits;
  limits.lowSource = PvLimitSource::kDefault;
  limits.lowDefault = 0.0;
  limits.highSource = PvLimitSource::kDefault;
  limits.highDefault = 10.0;
  limits.precisionSource = PvLimitSource::kDefault;
  limits.precisionDefault = 1;
  element.setLimits(limits);
  element.setExecuteMode(true);
  element.setRuntimeConnected(true);
  const auto render = [&element](double value) {
    element.setRuntimeValue(value);
    QImage image(element.size(), QImage::Format_RGB32);
    element.render(&image);
    return image;
  };
  const QImage atLimit = render(10.0);
  const QImage beyondLimit = render(25.0);

  /* Value box geometry from Resize in xc/Indicator.c. */
  const QFontMetrics metrics(medmIndicatorFont(element.height()));
  const int depth = 2;
  const int maxWidth = std::max(
      metrics.horizontalAdvance(QStringLiteral("10.0")),
      metrics.horizontalAdvance(QStringLiteral("0.0"))) + 2 * depth;
  const QRect valueBox(element.width() / 2 - maxWidth / 2,
      element.height() - metrics.ascent() - 2 * depth - 2, maxWidth,
      metrics.ascent());

  bool textDiffers = false;
  for (int y = 0; y < atLimit.height(); ++y) {
    for (int x = 0; x < atLimit.width(); ++x) {
      if (atLimit.pixel(x, y) != beyondLimit.pixel(x, y)) {
        QVERIFY2(valueBox.contains(x, y),
            qPrintable(QStringLiteral("pixel %1,%2").arg(x).arg(y)));
        textDiffers = true;
      }
    }
  }
  QVERIFY(textDiffers);

  QColor topShadow;
  QColor bottomShadow;
  MedmColors::computeShadowColors(background, topShadow, bottomShadow);
  const int middle = valueBox.center().y();
  QCOMPARE(QColor(beyondLimit.pixel(valueBox.left() - 1, middle)),
      bottomShadow);
  QCOMPARE(QColor(beyondLimit.pixel(valueBox.left() - 2, middle)),
      bottomShadow);
  QCOMPARE(QColor(beyondLimit.pixel(valueBox.right() + 1, middle)),
      topShadow);
  QCOMPARE(QColor(beyondLimit.pixel(valueBox.right() + 2, middle)),
      topShadow);
}

void TestObserveOnlyControls::relatedDisplayLabelsClipToCells_data()
{
  QTest::addColumn<QSize>("size");
  QTest::addColumn<int>("count");
  QTest::addColumn<bool>("vertical");
  QTest::newRow("medium-row") << QSize(280, 38) << 3 << false;
  QTest::newRow("large-row") << QSize(360, 52) << 4 << false;
  QTest::newRow("column") << QSize(160, 128) << 3 << true;
}

void TestObserveOnlyControls::relatedDisplayLabelsClipToCells()
{
  QFETCH(QSize, size);
  QFETCH(int, count);
  QFETCH(bool, vertical);
  RelatedDisplayElement element;
  element.setVisual(vertical ? RelatedDisplayVisual::kColumnOfButtons
                             : RelatedDisplayVisual::kRowOfButtons);
  element.resize(size);
  element.setForegroundColor(Qt::black);
  element.setBackgroundColor(Qt::white);
  element.setExecuteMode(true);
  for (int i = 0; i < count; ++i) {
    element.setEntryLabel(i, QStringLiteral("L L L L L L L L"));
    element.setEntryName(i, QStringLiteral("child.adl"));
  }
  QImage image(element.size(), QImage::Format_ARGB32);
  image.fill(Qt::white);
  element.render(&image);
  const QString visualDir = qEnvironmentVariable("QTEDM_RELATED_VISUAL_DIR");
  if (!visualDir.isEmpty()) {
    image.save(QDir(visualDir).filePath(
        QString::fromLatin1(QTest::currentDataTag()) + QStringLiteral(".png")));
  }
  /* As in MEDM, every button uses the height-selected font and a label too
   * wide for its button is clipped there. Identical labels then render
   * identically in every cell; a label spilling into a neighbor would not. */
  const QSize cellSize(vertical ? size.width() : size.width() / count,
      vertical ? size.height() / count : size.height());
  const auto interior = [&](int i) {
    const QRect cell(vertical ? 0 : i * cellSize.width(),
        vertical ? i * cellSize.height() : 0,
        cellSize.width(), cellSize.height());
    return image.copy(cell.adjusted(2, 2, -2, -2));
  };
  const QImage first = interior(0);
  bool hasInk = false;
  for (int y = 0; y < first.height() && !hasInk; ++y) {
    for (int x = 0; x < first.width() && !hasInk; ++x) {
      hasInk = qGray(first.pixel(x, y)) < 200;
    }
  }
  QVERIFY(hasInk);
  for (int i = 1; i < count; ++i) {
    QVERIFY2(interior(i) == first, qPrintable(QString::number(i)));
  }
  int activated = -1;
  element.setActivationCallback([&](int index, Qt::KeyboardModifiers) {
    activated = index;
  });
  const QPoint lastCellCenter(vertical ? cellSize.width() / 2
                                      : (count - 1) * cellSize.width()
                                          + cellSize.width() / 2,
      vertical ? (count - 1) * cellSize.height() + cellSize.height() / 2
               : cellSize.height() / 2);
  QTest::mouseClick(&element, Qt::LeftButton, Qt::NoModifier, lastCellCenter);
  QCOMPARE(activated, count - 1);
}

void TestObserveOnlyControls::relatedDisplayPushButtonOpensFirstNamedEntry_data()
{
  QTest::addColumn<bool>("vertical");
  QTest::addColumn<bool>("labelSecond");
  QTest::newRow("row-no-labels") << false << false;
  QTest::newRow("column-no-labels") << true << false;
  QTest::newRow("row-second-labeled") << false << true;
  QTest::newRow("column-second-labeled") << true << true;
}

/* As in MEDM's executeDlRelatedDisplay(), a row or column of
 * buttons with at most one labeled entry is one push button that opens
 * the first entry with a name, wherever it is clicked. */
void TestObserveOnlyControls::relatedDisplayPushButtonOpensFirstNamedEntry()
{
  QFETCH(bool, vertical);
  QFETCH(bool, labelSecond);
  RelatedDisplayElement element;
  element.setVisual(vertical ? RelatedDisplayVisual::kColumnOfButtons
                             : RelatedDisplayVisual::kRowOfButtons);
  element.resize(vertical ? QSize(80, 120) : QSize(160, 30));
  element.setExecuteMode(true);
  element.setEntryName(0, QStringLiteral("first.adl"));
  element.setEntryName(1, QStringLiteral("second.adl"));
  if (labelSecond) {
    element.setEntryLabel(1, QStringLiteral("Second"));
  }
  QList<int> activated;
  element.setActivationCallback([&](int index, Qt::KeyboardModifiers) {
    activated.append(index);
  });
  for (const QPoint &point : {QPoint(5, 5),
           QPoint(element.width() - 5, element.height() - 5)}) {
    QTest::mouseClick(&element, Qt::LeftButton, Qt::NoModifier, point);
  }
  QCOMPARE(activated, (QList<int>{0, 0}));
}

void TestObserveOnlyControls::relatedDisplayLabelPadding()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QFile file(dir.filePath(QStringLiteral("padding.adl")));
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("display { object { width=300 height=80 } }\n"
      "\"related display\" { object { width=300 height=80 }\n"
      "visual=\"a column of buttons\"\n"
      "display[0] { label=\"   Label   \" name=\"child.adl\" }\n"
      "display[1] { label=\"Other\" name=\"child.adl\" } }\n");
  file.close();
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);
  QString error;
  QVERIFY2(window.loadFromFile(file.fileName(), &error), qPrintable(error));
  QCOMPARE(window.relatedDisplayElements_.size(), 1);
  QCOMPARE(window.relatedDisplayElements_.first()->entryLabel(0),
      QStringLiteral("   Label   "));

  for (const auto visual : {RelatedDisplayVisual::kColumnOfButtons,
           RelatedDisplayVisual::kRowOfButtons}) {
    RelatedDisplayElement element;
    element.setVisual(visual);
    element.resize(visual == RelatedDisplayVisual::kColumnOfButtons
        ? QSize(300, 80) : QSize(600, 40));
    element.setForegroundColor(Qt::black);
    element.setBackgroundColor(Qt::white);
    element.setEntryLabel(1, QStringLiteral("Other"));
    auto textLeft = [&](const QString &label) {
      element.setEntryLabel(0, label);
      QImage image(element.size(), QImage::Format_ARGB32);
      image.fill(Qt::white);
      element.render(&image);
      int left = 300;
      for (int y = 4; y < 36; ++y) {
        for (int x = 4; x < 296; ++x) {
          if (image.pixelColor(x, y) == QColor(Qt::black)) {
            left = std::min(left, x);
          }
        }
      }
      return left;
    };
    const int plain = textLeft(QStringLiteral("Label"));
    QVERIFY(plain < 296);
    QVERIFY(textLeft(QStringLiteral("Label      ")) < plain);
    QVERIFY(textLeft(QStringLiteral("      Label")) > plain);
    QVERIFY(std::abs(textLeft(QStringLiteral("   Label   ")) - plain) <= 1);
  }
}

void TestObserveOnlyControls::spinBoxArrowKeysStepValue()
{
  const QString name = QStringLiteral("__test:spinbox_arrow_keys");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(name, true);
  registeredNames_.append(name);
  soft.setConnected(name, true);
  soft.setControlInfo(name, 0.0, 10.0, 1);
  soft.publishValue(name, 5.0);

  SetpointControlElement element;
  element.resize(260, 40);
  element.setQtedmSpinBox(true);
  element.setStepSize(0.5);
  element.setSetpointChannel(name);
  element.setShowReadback(false);
  element.setExecuteMode(true);
  SetpointControlRuntime runtime(&element);
  runtime.start();
  element.show();

  auto *edit = element.findChild<QLineEdit *>();
  QVERIFY(edit);
  QTRY_VERIFY(!edit->isReadOnly());
  QTRY_COMPARE(element.runtimeSetpointValue(), 5.0);

  SoftPvInfoSnapshot snapshot;
  QTest::keyClick(edit, Qt::Key_Up);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 5.5);

  QTest::keyClick(edit, Qt::Key_Up, Qt::KeypadModifier);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 6.0);

  QTest::keyClick(edit, Qt::Key_Down);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 5.5);

  /* Modifiers (Shift selection, Ctrl/Alt shortcuts) must not step. */
  QTest::keyClick(edit, Qt::Key_Up, Qt::ShiftModifier);
  QTest::keyClick(edit, Qt::Key_Down, Qt::ControlModifier);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 5.5);

  /* Direct key press on the spinbox container itself also steps. */
  QTest::keyClick(&element, Qt::Key_Up);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 6.0);

  /* Clamp at high limit. */
  soft.publishValue(name, 9.8);
  QTRY_COMPARE(element.runtimeSetpointValue(), 9.8);
  QTest::keyClick(edit, Qt::Key_Up);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 10.0);

  /* Read-only access must block arrow-key stepping. */
  element.setSetpointWriteAccess(false);
  QVERIFY(!element.runtimeWriteAccess());
  QTest::keyClick(edit, Qt::Key_Down);
  QTest::keyClick(&element, Qt::Key_Down);
  QVERIFY(soft.infoSnapshot(name, snapshot));
  QCOMPARE(snapshot.value, 10.0);

  /* Regular setpoint control (not qtedm_spinbox) must not step on arrows. */
  SetpointControlElement plain;
  plain.setQtedmSpinBox(false);
  plain.setStepSize(1.0);
  plain.setSetpointChannel(QStringLiteral("__test:setpoint:plain_arrows"));
  QStringList plainSent;
  plain.setActivationCallback([&plainSent](const QString &value) {
    plainSent.append(value);
  });
  plain.setExecuteMode(true);
  plain.setSetpointConnected(true);
  plain.setSetpointWriteAccess(true);
  plain.setSetpointValue(5.0, QStringLiteral("5"));
  auto *plainEdit = plain.findChild<QLineEdit *>();
  QVERIFY(plainEdit);
  QTest::keyClick(plainEdit, Qt::Key_Up);
  QTest::keyClick(plainEdit, Qt::Key_Down);
  QVERIFY(plainSent.isEmpty());
}

void TestObserveOnlyControls::compositePolyPointsSaveInDisplayCoordinates()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString sourcePath = directory.filePath(QStringLiteral("comp_poly.adl"));
  const QString savedPath = directory.filePath(QStringLiteral("saved.adl"));
  const QString movedPath = directory.filePath(QStringLiteral("moved.adl"));
  const QString ungroupedPath =
      directory.filePath(QStringLiteral("ungrouped.adl"));

  QFile sourceFile(sourcePath);
  QVERIFY(sourceFile.open(QIODevice::WriteOnly | QIODevice::Text));
  sourceFile.write(
      "file { name=\"comp_poly.adl\" version=030117 }\n"
      "display { object { x=0 y=0 width=500 height=450 } clr=14 bclr=4 }\n"
      "\"color map\" { ncolors=15 colors { ffffff, ececec, dadada, c8c8c8, "
      "bbbbbb, aeaeae, 9e9e9e, 919191, 858585, 787878, 696969, 5a5a5a, "
      "464646, 2d2d2d, 000000 } }\n"
      "composite {\n"
      "  object { x=214 y=95 width=200 height=300 }\n"
      "  \"composite name\"=\"\"\n"
      "  children {\n"
      "    rectangle { object { x=200 y=90 width=10 height=10 } "
      "\"basic attribute\" { clr=14 } }\n"
      "    polyline {\n"
      "      object { x=214 y=95 width=1 height=294 }\n"
      "      \"basic attribute\" { clr=14 style=\"dash\" }\n"
      "      points { (214,95) (214,388) }\n"
      "    }\n"
      "    polyline {\n"
      "      object { x=220 y=110 width=60 height=40 }\n"
      "      \"basic attribute\" { clr=14 width=5 }\n"
      "      points { (220,110) (280,150) }\n"
      "    }\n"
      "    polyline {\n"
      "      object { x=230 y=160 width=40 height=30 }\n"
      "      \"basic attribute\" { clr=14 }\n"
      "      points { (230,160) (250,190) (270,160) }\n"
      "    }\n"
      "    polygon {\n"
      "      object { x=240 y=200 width=40 height=40 }\n"
      "      \"basic attribute\" { clr=14 fill=\"outline\" width=3 }\n"
      "      points { (240,200) (280,220) (260,240) }\n"
      "    }\n"
      "    composite {\n"
      "      object { x=300 y=150 width=80 height=80 }\n"
      "      \"composite name\"=\"nested\"\n"
      "      children {\n"
      "        polyline {\n"
      "          object { x=305 y=155 width=30 height=20 }\n"
      "          \"basic attribute\" { clr=14 }\n"
      "          points { (305,155) (335,175) }\n"
      "        }\n"
      "        polygon {\n"
      "          object { x=310 y=180 width=40 height=30 }\n"
      "          \"basic attribute\" { clr=14 }\n"
      "          points { (310,180) (350,180) (330,210) }\n"
      "        }\n"
      "      }\n"
      "    }\n"
      "  }\n"
      "}\n");
  sourceFile.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  window.setAttribute(Qt::WA_DeleteOnClose, false);

  auto collectPointSets = [&window](const QString &path) {
    QList<QVector<QPoint>> sets;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
      return sets;
    }
    QString parseError;
    const auto doc = AdlParser::parse(QString::fromLatin1(file.readAll()),
        &parseError);
    if (!doc) {
      return sets;
    }
    std::function<void(const AdlNode &)> walk = [&](const AdlNode &node) {
      if (node.name == QStringLiteral("polyline")
          || node.name == QStringLiteral("polygon")) {
        sets.append(window.parsePolylinePoints(node));
      }
      for (const auto &child : node.children) {
        walk(child);
      }
    };
    walk(*doc);
    return sets;
  };

  const QList<QVector<QPoint>> expected = {
      {QPoint(214, 95), QPoint(214, 388)},
      {QPoint(220, 110), QPoint(280, 150)},
      {QPoint(230, 160), QPoint(250, 190), QPoint(270, 160)},
      {QPoint(240, 200), QPoint(280, 220), QPoint(260, 240)},
      {QPoint(305, 155), QPoint(335, 175)},
      {QPoint(310, 180), QPoint(350, 180), QPoint(330, 210)},
  };

  QString error;
  QVERIFY2(window.loadFromFile(sourcePath, &error), qPrintable(error));
  QVERIFY(window.writeAdlFile(savedPath));
  QCOMPARE(collectPointSets(savedPath), expected);

  /* Reloading and saving again must remain idempotent. */
  DisplayWindow reloaded(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  reloaded.setAttribute(Qt::WA_DeleteOnClose, false);
  QVERIFY2(reloaded.loadFromFile(savedPath, &error), qPrintable(error));
  const QString resavedPath =
      directory.filePath(QStringLiteral("resaved.adl"));
  QVERIFY(reloaded.writeAdlFile(resavedPath));
  QCOMPARE(collectPointSets(resavedPath), expected);

  /* Moving the top-level composite must translate every descendant's points. */
  CompositeElement *outer = nullptr;
  for (CompositeElement *candidate : window.compositeElements_) {
    if (candidate && candidate->parentWidget() == window.displayArea_) {
      outer = candidate;
      break;
    }
  }
  QVERIFY(outer);
  const QPoint delta(30, 20);
  outer->move(outer->pos() + delta);
  window.markWidgetGeometryEdited(outer);
  QVERIFY(window.writeAdlFile(movedPath));

  QList<QVector<QPoint>> expectedMoved = expected;
  for (auto &pts : expectedMoved) {
    for (QPoint &pt : pts) {
      pt += delta;
    }
  }
  QCOMPARE(collectPointSets(movedPath), expectedMoved);

  /* Ungrouping the composite must preserve display-absolute points on save. */
  window.selectCompositeElement(outer);
  window.ungroupSelectedElements();
  QVERIFY(window.writeAdlFile(ungroupedPath));
  const QList<QVector<QPoint>> ungroupedSets = collectPointSets(ungroupedPath);
  QCOMPARE(ungroupedSets.size(), expectedMoved.size());
  for (int i = 0; i < expectedMoved.size(); ++i) {
    /* PolygonElement closes its unclosed vertex list once edited/ungrouped. */
    const auto &actual = ungroupedSets.at(i);
    const auto &want = expectedMoved.at(i);
    QVERIFY(actual.size() >= want.size());
    for (int j = 0; j < want.size(); ++j) {
      QCOMPARE(actual.at(j), want.at(j));
    }
  }
}

QTEST_MAIN(TestObserveOnlyControls)

#include "test_observe_only_controls.moc"
