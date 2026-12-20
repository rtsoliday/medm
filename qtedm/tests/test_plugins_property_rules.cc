#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include "display_state.h"
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLibrary>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <memory>
#include <stdexcept>

#include "archive_provider.h"
#include "audit_logger.h"
#include "display_window.h"
#include "extension_object_registry.h"
#include "plugin_element.h"
#include "plugin_manager.h"
#include "property_rules.h"
#include "rectangle_element.h"
#include "rectangle_runtime.h"
#include "slider_element.h"
#include "slider_runtime.h"
#include "text_element.h"
#include "text_monitor_element.h"
#include "bar_monitor_element.h"
#include "heatmap_element.h"

#include <QImage>
#include "pv_channel_manager.h"
#include "soft_pv_registry.h"

namespace {

class FakePluginRuntime final : public QtedmPluginRuntime
{
public:
  explicit FakePluginRuntime(QtedmPluginHost *host)
    : host_(host)
  {
  }

  bool start(QString *) override
  {
    ++starts;
    started = true;
    return true;
  }

  void stop() override
  {
    if (started) {
      ++stops;
      started = false;
    }
  }

  QtedmPluginHost *host_ = nullptr;
  bool started = false;
  static int starts;
  static int stops;
};

int FakePluginRuntime::starts = 0;
int FakePluginRuntime::stops = 0;

class FakeDataSubscription final : public QtedmDataSubscription
{
public:
  explicit FakeDataSubscription(int *cancelCount)
    : cancelCount_(cancelCount)
  {
  }

  void cancel() override
  {
    if (!cancelled_) {
      cancelled_ = true;
      ++*cancelCount_;
    }
  }

private:
  int *cancelCount_ = nullptr;
  bool cancelled_ = false;
};

class FakeArchiveProvider final : public QObject, public ArchiveProvider
{
public:
  explicit FakeArchiveProvider(QObject *parent)
    : QObject(parent)
  {
  }

  ArchiveRequest *query(const ArchiveQuery &, QObject *owner,
      Completion completion) override
  {
    auto *request = new ArchiveRequest(owner);
    ArchiveResult result;
    result.samples.append({1000, 4.5, 0, 0});
    completion(result);
    return request;
  }
};

class FakePlugin final : public QObject,
    public QtedmDisplayObjectPluginInterface,
    public QtedmDataProviderPluginInterface,
    public QtedmArchiveProviderPluginInterface
{
  Q_OBJECT
  Q_INTERFACES(QtedmDisplayObjectPluginInterface
      QtedmDataProviderPluginInterface
      QtedmArchiveProviderPluginInterface)

public:
  explicit FakePlugin(QString id = QStringLiteral("org.qtedm.tests.fake"))
    : id_(std::move(id))
  {
  }

  QString pluginId() const override
  {
    if (throwingMetadataCall_ == 1) {
      throw std::runtime_error("intentional plugin ID failure");
    }
    return id_;
  }
  QtedmPluginCompatibility compatibility() const override
  {
    if (throwingMetadataCall_ == 2) {
      throw std::runtime_error("intentional compatibility failure");
    }
    return compatibility_;
  }

  QVector<QtedmDisplayObjectType> objectTypes() const override
  {
    if (throwingMetadataCall_ == 3) {
      throw std::runtime_error("intentional display metadata failure");
    }
    QtedmDisplayObjectType descriptor;
    descriptor.typeId = typeId_;
    descriptor.displayName = QStringLiteral("Fake Label");
    descriptor.category = QStringLiteral("Tests");
    descriptor.defaultSize = QSize(140, 40);
    descriptor.properties = {
        {firstPropertyName_, QStringLiteral("Text"), QString(),
            QtedmPluginPropertyType::kString,
            QStringLiteral("Default"), true},
        {QStringLiteral("channel"), QStringLiteral("Channel"), QString(),
            QtedmPluginPropertyType::kString, QString(), false},
        {QStringLiteral("color"), QStringLiteral("Color"), QString(),
            QtedmPluginPropertyType::kColor,
            QColor(QStringLiteral("#123456")), false},
    };
    return {descriptor};
  }

  QWidget *createWidget(const QString &, QWidget *parent,
      QString *error) override
  {
    if (failConstruction_) {
      if (error) {
        *error = QStringLiteral("intentional construction failure");
      }
      return nullptr;
    }
    return new QLabel(parent);
  }

  bool applyProperties(QWidget *widget, const QString &,
      const QVariantMap &properties, QString *error) override
  {
    auto *label = qobject_cast<QLabel *>(widget);
    if (!label) {
      if (error) {
        *error = QStringLiteral("expected QLabel");
      }
      return false;
    }
    label->setText(properties.value(QStringLiteral("text")).toString());
    if (rejectProperties_) {
      if (error) {
        *error = QStringLiteral("intentional property rejection");
      }
      return false;
    }
    label->setProperty("_testPluginChannel",
        properties.value(QStringLiteral("channel")));
    const QColor color =
        properties.value(QStringLiteral("color")).value<QColor>();
    if (color.isValid()) {
      QPalette palette = label->palette();
      palette.setColor(QPalette::WindowText, color);
      label->setPalette(palette);
    }
    return true;
  }

  QVariantMap serializeProperties(QWidget *widget,
      const QString &) const override
  {
    const auto *label = qobject_cast<QLabel *>(widget);
    return {
        {QStringLiteral("text"), label ? label->text() : QString()},
        {QStringLiteral("channel"),
            label ? label->property("_testPluginChannel") : QVariant()},
        {QStringLiteral("color"),
            label ? label->palette().color(QPalette::WindowText)
                  : QColor(QStringLiteral("#123456"))},
    };
  }

  QStringList channels(const QString &,
      const QVariantMap &properties) const override
  {
    const QString channel =
        properties.value(QStringLiteral("channel")).toString().trimmed();
    return channel.isEmpty() ? QStringList() : QStringList{channel};
  }

  QtedmPluginRuntime *createRuntime(QWidget *, const QString &,
      QtedmPluginHost *host, QString *) override
  {
    return new FakePluginRuntime(host);
  }

  QStringList schemes() const override
  {
    if (throwingMetadataCall_ == 4) {
      throw std::runtime_error("intentional data metadata failure");
    }
    return {scheme_};
  }

  std::unique_ptr<QtedmDataSubscription> subscribe(const QString &,
      const QtedmChannelCallbacks &callbacks, QtedmChannelDelivery,
      QString *) override
  {
    activeCallbacks = callbacks;
    QtedmChannelSample sample;
    sample.connected = true;
    sample.canRead = true;
    sample.canWrite = true;
    sample.hasValue = true;
    sample.isNumeric = true;
    sample.numericValue = 8.25;
    sample.isString = true;
    sample.stringValue = QStringLiteral("connected sample");
    sample.isEnum = true;
    sample.enumValue = 1;
    sample.enumStrings =
        QStringList{QStringLiteral("Off"), QStringLiteral("On")};
    sample.isArray = true;
    sample.arrayValues = {1.0, 2.0, 3.0};
    sample.severity = 2;
    sample.status = 7;
    sample.nativeType = DBF_ENUM;
    sample.elementCount = 3;
    sample.timestamp =
        QDateTime::fromMSecsSinceEpoch(1700000000123LL).toUTC();
    if (callbacks.connection) {
      callbacks.connection(true, sample);
    }
    if (callbacks.accessRights) {
      callbacks.accessRights(true, true);
    }
    if (callbacks.value) {
      callbacks.value(sample);
    }
    return std::make_unique<FakeDataSubscription>(&cancelCount);
  }

  bool put(const QString &, const QVariant &value, QString *) override
  {
    ++putCount;
    lastPut = value;
    return true;
  }

  QString diagnostic(const QString &) const override
  {
    return QStringLiteral("fake provider ready");
  }

  QStringList providerIds() const override
  {
    if (throwingMetadataCall_ == 5) {
      throw std::runtime_error("intentional archive metadata failure");
    }
    return {QStringLiteral("fake-archive")};
  }

  ArchiveProvider *createArchiveProvider(const QString &, QObject *parent,
      QString *) override
  {
    return new FakeArchiveProvider(parent);
  }

  QString id_;
  QString typeId_ = QStringLiteral("fake_label");
  QString firstPropertyName_ = QStringLiteral("text");
  QString scheme_ = QStringLiteral("fake");
  QtedmPluginCompatibility compatibility_ =
      qtedmCurrentPluginCompatibility();
  bool failConstruction_ = false;
  bool rejectProperties_ = false;
  int throwingMetadataCall_ = 0;
  int putCount = 0;
  int cancelCount = 0;
  QVariant lastPut;
  QtedmChannelCallbacks activeCallbacks;
};

AdlNode missingPluginNode()
{
  AdlNode node;
  node.name = QStringLiteral("qtedm_plugin");
  node.properties = {
      {QStringLiteral("pluginId"), QStringLiteral("org.missing.plugin")},
      {QStringLiteral("typeId"), QStringLiteral("mystery")},
      {QStringLiteral("schemaVersion"), QStringLiteral("7")},
      {QStringLiteral("futureFlag"), QStringLiteral("keep-me")},
  };
  AdlNode object;
  object.name = QStringLiteral("object");
  object.properties = {
      {QStringLiteral("x"), QStringLiteral("1")},
      {QStringLiteral("y"), QStringLiteral("2")},
      {QStringLiteral("width"), QStringLiteral("80")},
      {QStringLiteral("height"), QStringLiteral("30")},
  };
  AdlNode future;
  future.name = QStringLiteral("future_extension");
  future.properties = {
      {QStringLiteral("opaque"), QStringLiteral("preserve-me")},
  };
  node.children = {object, future};
  return node;
}

QString propertyValueForTest(const AdlNode &node, const QString &name)
{
  for (const AdlProperty &property : node.properties) {
    if (property.key.compare(name, Qt::CaseInsensitive) == 0) {
      return property.value;
    }
  }
  return {};
}

bool readAuditRecordsForTest(const QString &path,
    QList<QStringList> *records, QString *error)
{
  records->clear();
  const QDir directory(path);
  const QStringList logs = directory.entryList(
      {QStringLiteral("audit_*.log")}, QDir::Files, QDir::Name);
  for (const QString &name : logs) {
    QFile file(directory.filePath(name));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
      *error = file.errorString();
      return false;
    }
    while (!file.atEnd()) {
      const QString line = QString::fromUtf8(file.readLine()).trimmed();
      if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
        continue;
      }
      QStringList fields;
      if (!AuditLogger::decodeLogRecord(line, &fields)) {
        *error = QStringLiteral("Malformed audit record in %1").arg(name);
        return false;
      }
      records->append(fields);
    }
  }
  return true;
}

} // namespace

class TestPluginsPropertyRules : public QObject
{
  Q_OBJECT

private slots:
  void init();
  void cleanup();
  void exactCompatibilityAndDuplicateRegistration();
  void propertyEditorPreservesInvalidEntriesAndSkipsUnchanged();
  void paletteRestoresRejectedPluginEdits();
  void registrationMetadataExceptionsAreContained_data();
  void registrationMetadataExceptionsAreContained();
  void configuredPluginDirectoryIsDiscovered();
  void pvThumbsPluginTracksZeroAndNonzeroValues();
  void providerSubscriptionsWritesArchivesAndShutdown();
  void hostSubscriptionProviderSamplesTrackAccess();
  void alarmGraphicMasksDeniedSamplesUntilReadableUpdate();
  void hostSubscriptionSoftPvSamplesTrackAccess();
  void observeOnlyBlocksPluginProviderWrites();
  void providerPutAuditOwnership_data();
  void providerPutAuditOwnership();
  void builtInSliderProviderWriteHasOneAuditRecord();
  void pluginElementTypedRoundTripAndUnknownPreservation();
  void unknownIdentifiersRoundTripInLatin1_data();
  void unknownIdentifiersRoundTripInLatin1();
  void constructionFailureCreatesDiagnosticPlaceholder();
  void rulesParseRoundTripCyclesAndSandbox();
  void rulesEvaluateRateLimitDisconnectAndRestore();
  void textRuleRestoresLatestMonitorSample();
  void colorRulesPaintAndRestoreBuiltInWidgets();
  void displayRulesAndMissingPluginSurviveSaveAndUndo();
};

void TestPluginsPropertyRules::init()
{
  QtedmPluginManager::instance().resetForTesting();
  PvChannelManager::instance().setObserveOnly(false);
  AuditLogger::instance().initialize(false);
  FakePluginRuntime::starts = 0;
  FakePluginRuntime::stops = 0;
}

void TestPluginsPropertyRules::cleanup()
{
  PvChannelManager::instance().setObserveOnly(false);
  QtedmPluginManager::instance().resetForTesting();
  AuditLogger::instance().shutdown();
  qunsetenv("QTEDM_AUDIT_DIR");
}

void TestPluginsPropertyRules::propertyEditorPreservesInvalidEntriesAndSkipsUnchanged()
{
  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(), QFont(), QFont(), state);
  QTemporaryDir dir;
  const QString path = dir.filePath(QStringLiteral("plugin.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(QStringLiteral("file { version=030122 } display { object { width=500 height=300 } } "
      "qtedm_plugin { pluginId=\"%1\" typeId=\"%2\" schemaVersion=1 "
      "object { width=200 height=50 } }").arg(plugin.id_, plugin.typeId_).toUtf8());
  file.close();
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  auto elements = window.findChildren<QWidget *>();
  PluginElement *element = nullptr;
  for (auto *widget : elements)
    if (auto *candidate = dynamic_cast<PluginElement *>(widget)) element = candidate;
  QVERIFY(element);
  window.selectAndScrollToWidget(element);
  auto *text = window.findChild<QLineEdit *>(QStringLiteral("qtedmResourceProperty_text"));
  QVERIFY(text);
  QTest::keyClick(text, Qt::Key_Return);
  QVERIFY(!window.isDirty());
  const QVariantMap original = element->properties();
  for (int attempt = 0; attempt < 3; ++attempt) {
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
      auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
      QVERIFY(dialog);
      const auto close = qScopeGuard([&] {
      if (dialog->isVisible()) dialog->reject();
    });
      auto *table = dialog->findChild<QTableWidget *>();
      auto *buttons = dialog->findChild<QDialogButtonBox *>();
      QVERIFY(table && buttons);
      if (attempt == 0) {
        buttons->button(QDialogButtonBox::Ok)->click();
      } else {
        table->item(0, 2)->setText(QString());
        table->item(1, 2)->setText(QStringLiteral("local:test:retained"));
        buttons->button(QDialogButtonBox::Ok)->click();
        QVERIFY(dialog->isVisible());
        auto *message = dialog->findChild<QLabel *>(QStringLiteral("qtedmPluginPropertiesError"));
        QVERIFY(message && message->isVisible());
        QVERIFY(message->text().contains(QStringLiteral("Text")));
        QCOMPARE(table->item(1, 2)->text(), QStringLiteral("local:test:retained"));
        QCOMPARE(element->properties(), original);
        QVERIFY(!window.isDirty());
        if (attempt == 1) {
          buttons->button(QDialogButtonBox::Cancel)->click();
        } else {
          // Leave a real delegate editor active when OK commits the correction.
          table->setCurrentCell(0, 2);
          table->editItem(table->item(0, 2));
          auto *editor = table->findChild<QLineEdit *>();
          QVERIFY(editor);
          editor->setText(QStringLiteral("Corrected"));
          buttons->button(QDialogButtonBox::Ok)->click();
          QVERIFY(!dialog->isVisible());
        }
      }
      inspected = true;
    });
    window.showPluginProperties(element);
    QVERIFY(inspected);
    if (attempt < 2) {
      QCOMPARE(element->properties(), original);
      QVERIFY(!window.isDirty());
    }
  }
  QVERIFY(window.isDirty());
  QCOMPARE(element->properties().value(QStringLiteral("text")).toString(), QStringLiteral("Corrected"));
  QCOMPARE(element->properties().value(QStringLiteral("channel")).toString(), QStringLiteral("local:test:retained"));
}

void TestPluginsPropertyRules::paletteRestoresRejectedPluginEdits()
{
  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QFont(), QFont(), state);
  QTemporaryDir dir;
  const QString path = dir.filePath(QStringLiteral("palette.adl"));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(QStringLiteral(
      "file { version=030122 } display { object { width=500 height=300 } } "
      "qtedm_plugin { pluginId=\"%1\" typeId=\"%2\" schemaVersion=1 "
      "object { width=200 height=50 } }")
      .arg(plugin.id_, plugin.typeId_).toUtf8());
  file.close();
  QString error;
  QVERIFY2(window.loadFromFile(path, &error), qPrintable(error));
  PluginElement *element = nullptr;
  for (auto *widget : window.findChildren<QWidget *>()) {
    if (auto *candidate = dynamic_cast<PluginElement *>(widget))
      element = candidate;
  }
  QVERIFY(element);
  window.selectAndScrollToWidget(element);
  const QVariantMap original = element->properties();
  const QString fieldName = QStringLiteral("qtedmResourceProperty_text");
  plugin.rejectProperties_ = true;
  // A rejected edit is reported, restored, and can be attempted again.
  for (int attempt = 0; attempt < 2; ++attempt) {
    auto *field = window.findChild<QLineEdit *>(fieldName);
    QVERIFY(field);
    const QPointer<QLineEdit> oldField(field);
    bool reported = false;
    QTimer::singleShot(0, &window, [&] {
      auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
      QVERIFY(message);
      reported = message->text().contains(QStringLiteral("intentional property rejection"));
      message->accept();
    });
    field->setText(QStringLiteral("Rejected"));
    QMetaObject::invokeMethod(field, "editingFinished", Qt::DirectConnection);
    QVERIFY(reported);
    QTRY_VERIFY(oldField.isNull());
    auto *restored = window.findChild<QLineEdit *>(fieldName);
    QVERIFY(restored);
    QCOMPARE(restored->text(), original.value(QStringLiteral("text")).toString());
    QCOMPARE(element->properties(), original);
    QVERIFY(!window.isDirty());
    QMetaObject::invokeMethod(restored, "editingFinished", Qt::DirectConnection);
    QVERIFY(!window.isDirty());
  }
  plugin.rejectProperties_ = false;
  auto *field = window.findChild<QLineEdit *>(fieldName);
  QVERIFY(field);
  field->setText(QStringLiteral("Accepted"));
  QMetaObject::invokeMethod(field, "editingFinished", Qt::DirectConnection);
  QVERIFY(window.isDirty());
  QCOMPARE(element->properties().value(QStringLiteral("text")).toString(),
      QStringLiteral("Accepted"));
}

void TestPluginsPropertyRules::exactCompatibilityAndDuplicateRegistration()
{
  QString reason;
  QVERIFY(QtedmPluginManager::isCompatible(
      qtedmCurrentPluginCompatibility(), &reason));

  QtedmPluginCompatibility incompatible =
      qtedmCurrentPluginCompatibility();
  ++incompatible.interfaceVersion;
  QVERIFY(!QtedmPluginManager::isCompatible(incompatible, &reason));
  QVERIFY(reason.contains(QStringLiteral("interface version")));
  incompatible = qtedmCurrentPluginCompatibility();
  incompatible.architecture += QStringLiteral("-wrong");
  QVERIFY(!QtedmPluginManager::isCompatible(incompatible, &reason));
  QVERIFY(reason.contains(QStringLiteral("architecture")));
  incompatible = qtedmCurrentPluginCompatibility();
  incompatible.compilerAbi += QStringLiteral("-wrong");
  QVERIFY(!QtedmPluginManager::isCompatible(incompatible, &reason));
  QVERIFY(reason.contains(QStringLiteral("compiler ABI")));

  FakePlugin first;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&first));
  const auto *registered = QtedmPluginManager::instance().displayObject(
      first.id_, first.typeId_);
  QVERIFY(registered);
  const auto *paletteEntry =
      ExtensionObjectRegistry::instance().descriptor(first.typeId_);
  QVERIFY(paletteEntry);
  QCOMPARE(paletteEntry->pluginId, first.id_);

  FakePlugin duplicateId;
  QVERIFY(!QtedmPluginManager::instance().registerPluginObject(&duplicateId));

  FakePlugin duplicateType(QStringLiteral("org.qtedm.tests.other"));
  duplicateType.scheme_ = QStringLiteral("otherfake");
  QVERIFY(!QtedmPluginManager::instance().registerPluginObject(&duplicateType));

  FakePlugin builtInTypeCollision(
      QStringLiteral("org.qtedm.tests.builtin-collision"));
  builtInTypeCollision.typeId_ = QStringLiteral("qtedm_symbol");
  builtInTypeCollision.scheme_ = QStringLiteral("builtin-collision");
  QVERIFY(!QtedmPluginManager::instance().registerPluginObject(
      &builtInTypeCollision));

  QtedmPluginManager::instance().resetForTesting();
  FakePlugin malformedProperty;
  malformedProperty.firstPropertyName_ = QStringLiteral(" Text ");
  QVERIFY(!QtedmPluginManager::instance().registerPluginObject(
      &malformedProperty));

  QtedmPluginManager::instance().resetForTesting();
  FakePlugin badAbi;
  badAbi.compatibility_.qtMajorVersion += 1;
  QVERIFY(!QtedmPluginManager::instance().registerPluginObject(&badAbi));
}

void TestPluginsPropertyRules::registrationMetadataExceptionsAreContained_data()
{
  QTest::addColumn<int>("metadataCall");
  QTest::newRow("plugin-id") << 1;
  QTest::newRow("compatibility") << 2;
  QTest::newRow("display-types") << 3;
  QTest::newRow("data-schemes") << 4;
  QTest::newRow("archive-providers") << 5;
}

void TestPluginsPropertyRules::registrationMetadataExceptionsAreContained()
{
  QFETCH(int, metadataCall);
  FakePlugin plugin;
  plugin.throwingMetadataCall_ = metadataCall;
  auto &manager = QtedmPluginManager::instance();
  bool escaped = false;
  bool registered = false;
  try {
    registered = manager.registerPluginObject(&plugin);
  } catch (...) {
    escaped = true;
  }
  plugin.throwingMetadataCall_ = 0;
  const bool noPartialRegistration = manager.loadedPluginIds().isEmpty()
      && !manager.displayObject(plugin.id_, plugin.typeId_)
      && !manager.supportsDataProvider(QStringLiteral("fake://temperature"))
      && !ExtensionObjectRegistry::instance().descriptor(plugin.typeId_);
  const QStringList diagnostics = manager.diagnostics();
  manager.resetForTesting();

  QVERIFY2(!escaped, "Plugin metadata exception escaped registration.");
  QVERIFY(!registered);
  QVERIFY(noPartialRegistration);
  QVERIFY(!diagnostics.isEmpty());
}

void TestPluginsPropertyRules::configuredPluginDirectoryIsDiscovered()
{
  if (qEnvironmentVariableIntValue("QTEDM_TEST_RESTRICTED") == 1) {
    QSKIP("Restricted tests do not load native plugin fixtures.");
  }
  const QDir applicationPluginDirectory(
      QDir(QCoreApplication::applicationDirPath())
          .filePath(QStringLiteral("plugins")));
  QString discoveryLibrary;
  for (const QFileInfo &entry : applicationPluginDirectory.entryInfoList(
       QDir::Files | QDir::Readable, QDir::Name)) {
    if (QLibrary::isLibrary(entry.absoluteFilePath())) {
      discoveryLibrary = entry.absoluteFilePath();
      break;
    }
  }
  QVERIFY2(!discoveryLibrary.isEmpty(),
      "The plugin API discovery library was not built.");
  QTemporaryDir missingMetadataDirectory;
  QVERIFY(missingMetadataDirectory.isValid());
  const QString missingMetadataLibrary =
      missingMetadataDirectory.filePath(QFileInfo(discoveryLibrary).fileName());
  QVERIFY(QFile::copy(discoveryLibrary, missingMetadataLibrary));
  const bool hadPluginPath = qEnvironmentVariableIsSet("QTEDM_PLUGIN_PATH");
  const QByteArray oldPluginPath = qgetenv("QTEDM_PLUGIN_PATH");
  qputenv("QTEDM_PLUGIN_PATH",
      missingMetadataDirectory.path().toLocal8Bit());
  QtedmPluginManager::instance().loadConfiguredPlugins();
  if (hadPluginPath) {
    qputenv("QTEDM_PLUGIN_PATH", oldPluginPath);
  } else {
    qunsetenv("QTEDM_PLUGIN_PATH");
  }
  QVERIFY2(QtedmPluginManager::instance().loadedPluginIds().contains(
      QStringLiteral("org.qtedm.tests.discovery")),
      qPrintable(QtedmPluginManager::instance().diagnostics().join(
          QLatin1Char('\n'))));
  QVERIFY(QtedmPluginManager::instance().displayObject(
      QStringLiteral("org.qtedm.tests.discovery"),
      QStringLiteral("discovery_label")));
  QVERIFY2(QtedmPluginManager::instance().loadedPluginIds().contains(
      QStringLiteral("org.qtedm.examples.pv-thumbs")),
      qPrintable(QtedmPluginManager::instance().diagnostics().join(
          QLatin1Char('\n'))));
  QVERIFY(QtedmPluginManager::instance().displayObject(
      QStringLiteral("org.qtedm.examples.pv-thumbs"),
      QStringLiteral("pv_thumbs_indicator")));
  QVERIFY(QtedmPluginManager::instance().diagnostics().join(
      QLatin1Char('\n')).contains(
          QStringLiteral("Required plugin metadata is missing")));
}

void TestPluginsPropertyRules::pvThumbsPluginTracksZeroAndNonzeroValues()
{
  if (qEnvironmentVariableIntValue("QTEDM_TEST_RESTRICTED") == 1) {
    QSKIP("Restricted tests do not load native plugin fixtures.");
  }
  auto &manager = QtedmPluginManager::instance();
  manager.loadConfiguredPlugins();
  const QString pluginId = QStringLiteral("org.qtedm.examples.pv-thumbs");
  const QString typeId = QStringLiteral("pv_thumbs_indicator");
  const QString pv = QStringLiteral("__plugins:pv_thumbs");

  QVERIFY2(manager.displayObject(pluginId, typeId),
      qPrintable(manager.diagnostics().join(QLatin1Char('\n'))));
  QString error;
  std::unique_ptr<QWidget> widget(
      manager.createDisplayWidget(pluginId, typeId, nullptr, &error));
  QVERIFY2(widget, qPrintable(error));
  auto *label = qobject_cast<QLabel *>(widget.get());
  QVERIFY(label);

  const QVariantMap properties = {
      {QStringLiteral("channel"), pv},
  };
  QVERIFY2(manager.applyDisplayProperties(pluginId, typeId, label,
      properties, &error), qPrintable(error));
  QCOMPARE(manager.displayChannels(pluginId, typeId, properties),
      QStringList{pv});
  QCOMPARE(manager.serializeDisplayProperties(pluginId, typeId, label)
      .value(QStringLiteral("channel")).toString(), pv);
  QCOMPARE(label->toolTip(), pv);

  auto &soft = SoftPvRegistry::instance();
  soft.registerName(pv);
  soft.setConnected(pv, true);
  soft.publishValue(pv, 0.0);
  struct SoftPvCleanup {
    SoftPvRegistry *registry;
    QString name;
    ~SoftPvCleanup()
    {
      registry->setConnected(name, false);
      registry->unregisterName(name);
    }
  } cleanup{&soft, pv};

  std::unique_ptr<QtedmPluginRuntime> runtime(
      manager.createDisplayRuntime(pluginId, typeId, label, &error));
  QVERIFY2(runtime, qPrintable(error));
  QVERIFY2(runtime->start(&error), qPrintable(error));
  QTRY_COMPARE(label->text(),
      QString::fromUtf8("\xF0\x9F\x91\x8E"));

  soft.publishValue(pv, 4.5);
  QTRY_COMPARE(label->text(),
      QString::fromUtf8("\xF0\x9F\x91\x8D"));
  soft.publishValue(pv, -2.0);
  QTRY_COMPARE(label->text(),
      QString::fromUtf8("\xF0\x9F\x91\x8D"));
  soft.publishValue(pv, 0.0);
  QTRY_COMPARE(label->text(),
      QString::fromUtf8("\xF0\x9F\x91\x8E"));

  soft.setConnected(pv, false);
  QTRY_COMPARE(label->text(), QString::fromUtf8("\xE2\x80\x94"));
  soft.setConnected(pv, true);
  soft.publishValue(pv, 1.0);
  QTRY_COMPARE(label->text(),
      QString::fromUtf8("\xF0\x9F\x91\x8D"));
  runtime->stop();
  QCOMPARE(label->text(), QString::fromUtf8("\xE2\x80\x94"));
}

void TestPluginsPropertyRules::providerSubscriptionsWritesArchivesAndShutdown()
{
  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));

  bool connected = false;
  bool received = false;
  bool writable = false;
  SharedChannelData connectionData;
  SubscriptionHandle subscription =
      QtedmPluginManager::instance().subscribeDataProvider(
          QStringLiteral("fake://temperature"),
          [&received](const SharedChannelData &data) {
            received = data.hasValue && qFuzzyCompare(
                data.numericValue, 8.25);
          },
          [&connected, &connectionData](bool state,
              const SharedChannelData &data) {
            connected = state;
            connectionData = data;
          },
          [&writable](bool, bool canWrite) { writable = canWrite; },
          ChannelDeliveryMode::kRealtime);
  QVERIFY(subscription.isValid());
  QVERIFY(connected);
  QVERIFY(received);
  QVERIFY(writable);
  QVERIFY(connectionData.hasValue);
  QVERIFY(connectionData.isString);
  QCOMPARE(connectionData.stringValue, QStringLiteral("connected sample"));
  QVERIFY(connectionData.isEnum);
  QCOMPARE(connectionData.enumValue, static_cast<dbr_enum_t>(1));
  QCOMPARE(connectionData.enumStrings,
      QStringList({QStringLiteral("Off"), QStringLiteral("On")}));
  QVERIFY(connectionData.isArray);
  QCOMPARE(connectionData.arrayValues, QVector<double>({1.0, 2.0, 3.0}));
  QCOMPARE(connectionData.severity, static_cast<short>(2));
  QCOMPARE(connectionData.status, static_cast<short>(7));
  QCOMPARE(connectionData.nativeFieldType, static_cast<short>(DBF_ENUM));
  QCOMPARE(connectionData.nativeElementCount, 3L);
  QVERIFY(connectionData.hasTimestamp);
  QCOMPARE(connectionData.timestamp.secPastEpoch,
      static_cast<epicsUInt32>(1700000000LL - 631152000LL));
  QCOMPARE(connectionData.timestamp.nsec, static_cast<epicsUInt32>(123000000));
  QCOMPARE(QtedmPluginManager::instance().dataProviderDiagnostic(
      QStringLiteral("fake://temperature")),
      QStringLiteral("fake provider ready"));

  QVERIFY(PvChannelManager::instance().putValue(
      QStringLiteral("fake://temperature"), 3.5));
  QCOMPARE(plugin.putCount, 1);
  QCOMPARE(plugin.lastPut.toDouble(), 3.5);

  QObject archiveOwner;
  QString error;
  std::unique_ptr<ArchiveProvider> archive(
      QtedmPluginManager::instance().createArchiveProvider(
          QStringLiteral("fake-archive"), &archiveOwner, &error));
  QVERIFY2(archive != nullptr, qPrintable(error));
  bool completed = false;
  ArchiveQuery query;
  query.channel = QStringLiteral("TEST");
  QVERIFY(archive->query(query, &archiveOwner,
      [&completed](const ArchiveResult &result) {
        completed = result.ok() && result.samples.size() == 1;
      }));
  QVERIFY(completed);
  archive.release();

  subscription.reset();
  QCOMPARE(plugin.cancelCount, 1);
  SubscriptionHandle shutdownSubscription =
      QtedmPluginManager::instance().subscribeDataProvider(
          QStringLiteral("fake://shutdown"), {}, {}, {},
          ChannelDeliveryMode::kPassive);
  QVERIFY(shutdownSubscription.isValid());
  QtedmPluginManager::instance().shutdown();
  QCOMPARE(plugin.cancelCount, 2);
  QVERIFY(QtedmPluginManager::instance().loadedPluginIds().isEmpty());
  QVERIFY(!ExtensionObjectRegistry::instance().descriptor(plugin.typeId_));
}

void TestPluginsPropertyRules::alarmGraphicMasksDeniedSamplesUntilReadableUpdate()
{
  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  RectangleElement tile;
  tile.resize(24, 24);
  tile.setFill(RectangleFill::kSolid);
  tile.setColorMode(TextColorMode::kAlarm);
  tile.setChannel(0, QStringLiteral("fake://alarm"));
  tile.setExecuteMode(true);
  tile.show();
  RectangleRuntime runtime(&tile);
  runtime.start();
  const auto color = [&]() { return tile.grab().toImage().pixelColor(12, 12); };
  auto &callbacks = plugin.activeCallbacks;
  QVERIFY(callbacks.accessRights && callbacks.connection && callbacks.value);
  QtedmChannelSample sample;
  sample.connected = sample.canRead = sample.hasValue = sample.isNumeric = true;
  sample.severity = 0;
  callbacks.value(sample);
  QCOMPARE(color(), QColor(0, 205, 0));
  callbacks.accessRights(true, false);
  QCOMPARE(color(), QColor(0, 205, 0));
  callbacks.accessRights(false, false);
  QCOMPARE(color(), QColor(Qt::black));
  callbacks.value(sample);
  QCOMPARE(color(), QColor(Qt::black));
  callbacks.accessRights(true, false);
  QCOMPARE(color(), QColor(Qt::black));
  sample.canRead = false;
  callbacks.value(sample);
  QCOMPARE(color(), QColor(Qt::black));
  sample.canRead = true;
  sample.hasValue = false;
  callbacks.value(sample);
  QCOMPARE(color(), QColor(Qt::black));
  sample.hasValue = true;
  sample.severity = 2;
  callbacks.value(sample);
  QCOMPARE(color(), QColor(Qt::red));
  callbacks.accessRights(false, false);
  callbacks.connection(false, sample);
  QCOMPARE(color(), QColor(Qt::white));
  callbacks.connection(true, sample);
  callbacks.accessRights(false, false);
  QCOMPARE(color(), QColor(Qt::black));
  runtime.stop();
  QCOMPARE(color(), QColor(Qt::white));
}

void TestPluginsPropertyRules::hostSubscriptionProviderSamplesTrackAccess()
{
  FakePlugin plugin;
  auto &manager = QtedmPluginManager::instance();
  QVERIFY(manager.registerPluginObject(&plugin));
  QVector<QtedmChannelSample> connections;
  QVector<QtedmChannelSample> values;
  bool rightsDelivered = false;
  bool initialConnectionBeforeRights = false;
  QtedmChannelCallbacks callbacks;
  callbacks.connection = [&](bool connected, const QtedmChannelSample &sample) {
    QCOMPARE(sample.connected, connected);
    if (connections.isEmpty()) {
      initialConnectionBeforeRights = !rightsDelivered;
    }
    connections.append(sample);
  };
  callbacks.value = [&](const QtedmChannelSample &sample) {
    values.append(sample);
  };
  callbacks.accessRights = [&](bool, bool) { rightsDelivered = true; };
  auto subscription = manager.subscribe(QStringLiteral("fake://temperature"),
      callbacks, QtedmChannelDelivery::kRealtime);
  QVERIFY(subscription != nullptr);
  QVERIFY(initialConnectionBeforeRights);
  QCOMPARE(connections.size(), 1);
  QCOMPARE(values.size(), 1);
  QVERIFY(connections.last().canRead);
  QVERIFY(connections.last().canWrite);
  QVERIFY(values.last().canRead);
  QVERIFY(values.last().canWrite);

  QtedmChannelSample sample = values.last();
  sample.canWrite = false;
  plugin.activeCallbacks.accessRights(true, false);
  plugin.activeCallbacks.value(sample);
  QVERIFY(values.last().canRead);
  QVERIFY(!values.last().canWrite);

  sample.canRead = false;
  plugin.activeCallbacks.accessRights(false, false);
  plugin.activeCallbacks.connection(true, sample);
  plugin.activeCallbacks.value(sample);
  QVERIFY(!connections.last().canRead);
  QVERIFY(!values.last().canRead);
  QVERIFY(!values.last().canWrite);

  /* A connection notification is authoritative even when the provider's
   * accompanying value still belongs to the previous connection epoch. */
  sample.canRead = sample.canWrite = true;
  plugin.activeCallbacks.connection(false, sample);
  QVERIFY(!connections.last().canRead);
  QVERIFY(!connections.last().canWrite);
  plugin.activeCallbacks.connection(true, sample);
  QVERIFY(connections.last().canRead);
  QVERIFY(connections.last().canWrite);

  PvChannelManager::instance().setObserveOnly(true);
  plugin.activeCallbacks.value(sample);
  plugin.activeCallbacks.connection(true, sample);
  QVERIFY(values.last().canRead);
  QVERIFY(!values.last().canWrite);
  QVERIFY(!connections.last().canWrite);
  PvChannelManager::instance().setObserveOnly(false);
  plugin.activeCallbacks.value(sample);
  QVERIFY(values.last().canWrite);
}

void TestPluginsPropertyRules::hostSubscriptionSoftPvSamplesTrackAccess()
{
  const QString channel = QStringLiteral("qtedm:test:plugin-host-access");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(channel, true);
  soft.setConnected(channel, true);
  soft.publishValue(channel, 1.0);
  const auto cleanup = qScopeGuard([&]() {
    soft.setConnected(channel, false);
    soft.unregisterName(channel, true);
  });
  QVector<QtedmChannelSample> connections;
  QVector<QtedmChannelSample> values;
  QtedmChannelCallbacks callbacks;
  callbacks.connection = [&](bool, const QtedmChannelSample &sample) {
    connections.append(sample);
  };
  callbacks.value = [&](const QtedmChannelSample &sample) {
    values.append(sample);
  };
  auto subscription = QtedmPluginManager::instance().subscribe(channel,
      callbacks, QtedmChannelDelivery::kRealtime);
  QVERIFY(subscription != nullptr);
  QCOMPARE(connections.size(), 1);
  QCOMPARE(values.size(), 1);
  QVERIFY(connections.last().canRead);
  QVERIFY(connections.last().canWrite);
  QVERIFY(values.last().canWrite);

  soft.setConnected(channel, false);
  QVERIFY(!connections.last().connected);
  QVERIFY(!connections.last().canRead);
  QVERIFY(!connections.last().canWrite);
  soft.setConnected(channel, true);
  QVERIFY(connections.last().canRead);
  QVERIFY(connections.last().canWrite);

  PvChannelManager::instance().setObserveOnly(true);
  soft.publishValue(channel, 2.0);
  QTRY_COMPARE(values.last().numericValue, 2.0);
  QVERIFY(values.last().canRead);
  QVERIFY(!values.last().canWrite);
}

void TestPluginsPropertyRules::observeOnlyBlocksPluginProviderWrites()
{
  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  QTemporaryDir auditDirectory(QDir(QCoreApplication::applicationDirPath())
      .filePath(QStringLiteral("provider-observe-audit-XXXXXX")));
  QVERIFY(auditDirectory.isValid());
  qputenv("QTEDM_AUDIT_DIR", auditDirectory.path().toLocal8Bit());
  AuditLogger::instance().initialize(true);
  PvChannelManager::instance().setObserveOnly(true);
  QVERIFY(!PvChannelManager::instance().putValue(
      QStringLiteral("fake://setpoint"), 9.0));
  QCOMPARE(plugin.putCount, 0);
  QString error;
  QVERIFY(!QtedmPluginManager::instance().put(
      QStringLiteral("fake://setpoint"), QVariant(10.0), &error));
  QCOMPARE(plugin.putCount, 0);
  QVERIFY(error.contains(QStringLiteral("observe-only"),
      Qt::CaseInsensitive));

  PvChannelManager::instance().setObserveOnly(false);
  QVERIFY(QtedmPluginManager::instance().put(
      QStringLiteral("fake://setpoint"), QVariant(11.0), &error));
  QCOMPARE(plugin.putCount, 1);
  AuditLogger::instance().shutdown();

  QList<QStringList> records;
  QVERIFY2(readAuditRecordsForTest(auditDirectory.path(), &records, &error),
      qPrintable(error));
  QCOMPARE(records.size(), 3);
  QCOMPARE(records.at(0).at(2), QStringLiteral("BLOCKED:ObserveOnly"));
  QCOMPARE(records.at(0).at(3), QStringLiteral("fake://setpoint"));
  QCOMPARE(records.at(1).at(2), QStringLiteral("BLOCKED:ObserveOnly"));
  QCOMPARE(records.at(1).at(3), QStringLiteral("fake://setpoint"));
  QCOMPARE(records.at(2).at(2), QStringLiteral("PluginDataProvider"));
  QCOMPARE(records.at(2).at(3), QStringLiteral("fake://setpoint"));
  QCOMPARE(records.at(2).at(4), QStringLiteral("11"));
}

void TestPluginsPropertyRules::providerPutAuditOwnership_data()
{
  QTest::addColumn<int>("valueKind");
  QTest::addColumn<bool>("callerOwnsAudit");
  QTest::addColumn<bool>("observeOnly");
  const QStringList kinds = {QStringLiteral("numeric"),
      QStringLiteral("string"), QStringLiteral("enum"),
      QStringLiteral("char-array"), QStringLiteral("numeric-array")};
  for (int kind = 0; kind < kinds.size(); ++kind) {
    const QByteArray name = kinds.at(kind).toLatin1();
    QTest::newRow((name + "-default-audit").constData())
        << kind << false << false;
    QTest::newRow((name + "-caller-audit").constData())
        << kind << true << false;
    QTest::newRow((name + "-blocked-caller-audit").constData())
        << kind << true << true;
  }
}

void TestPluginsPropertyRules::providerPutAuditOwnership()
{
  QFETCH(int, valueKind);
  QFETCH(bool, callerOwnsAudit);
  QFETCH(bool, observeOnly);

  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  QTemporaryDir auditDirectory(QDir(QCoreApplication::applicationDirPath())
      .filePath(QStringLiteral("provider-ownership-audit-XXXXXX")));
  QVERIFY(auditDirectory.isValid());
  qputenv("QTEDM_AUDIT_DIR", auditDirectory.path().toLocal8Bit());
  AuditLogger::instance().initialize(true);
  auto &manager = PvChannelManager::instance();
  manager.setObserveOnly(observeOnly);
  const QString uri = QStringLiteral("fake://audit-ownership");
  bool success = false;
  switch (valueKind) {
  case 0:
    success = callerOwnsAudit ? manager.putValue(uri, 3.5, false)
                             : manager.putValue(uri, 3.5);
    break;
  case 1: {
    const QString value = QStringLiteral("operator value");
    success = callerOwnsAudit ? manager.putValue(uri, value, false)
                             : manager.putValue(uri, value);
    break;
  }
  case 2: {
    const auto value = static_cast<dbr_enum_t>(1);
    success = callerOwnsAudit ? manager.putValue(uri, value, false)
                             : manager.putValue(uri, value);
    break;
  }
  case 3: {
    const QByteArray value("byte value");
    success = callerOwnsAudit ? manager.putCharArrayValue(uri, value, false)
                             : manager.putCharArrayValue(uri, value);
    break;
  }
  case 4: {
    const QVector<double> values{2.0, 3.0};
    success = callerOwnsAudit ? manager.putArrayValue(uri, values, false)
                             : manager.putArrayValue(uri, values);
    break;
  }
  default:
    QFAIL("Unknown provider value kind");
  }
  QCOMPARE(success, !observeOnly);
  QCOMPARE(plugin.putCount, observeOnly ? 0 : 1);
  AuditLogger::instance().shutdown();

  QList<QStringList> records;
  QString error;
  QVERIFY2(readAuditRecordsForTest(auditDirectory.path(), &records, &error),
      qPrintable(error));
  const int expectedRecords = observeOnly || !callerOwnsAudit ? 1 : 0;
  QCOMPARE(records.size(), expectedRecords);
  if (expectedRecords) {
    QCOMPARE(records.first().at(2), observeOnly
        ? QStringLiteral("BLOCKED:ObserveOnly")
        : QStringLiteral("PluginDataProvider"));
    QCOMPARE(records.first().at(3), uri);
  }
}

void TestPluginsPropertyRules::builtInSliderProviderWriteHasOneAuditRecord()
{
  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  QTemporaryDir auditDirectory(QDir(QCoreApplication::applicationDirPath())
      .filePath(QStringLiteral("slider-provider-audit-XXXXXX")));
  QVERIFY(auditDirectory.isValid());
  qputenv("QTEDM_AUDIT_DIR", auditDirectory.path().toLocal8Bit());
  AuditLogger::instance().initialize(true);

  SliderElement slider;
  slider.resize(240, 40);
  slider.setChannel(QStringLiteral("fake://slider-audit"));
  slider.setLabel(MeterLabel::kNone);
  slider.setIncrement(0.25);
  /* The fake channel has no limits; range the slider over its value. */
  PvLimits limits = slider.limits();
  limits.highDefault = 10.0;
  slider.setLimits(limits);
  slider.setExecuteMode(true);
  slider.show();
  SliderRuntime runtime(&slider);
  runtime.start();
  QCoreApplication::processEvents();
  QCOMPARE(plugin.putCount, 0);

  QTest::keyClick(&slider, Qt::Key_Right);
  QCOMPARE(plugin.putCount, 1);
  QCOMPARE(plugin.lastPut.toDouble(), 8.5);
  runtime.stop();
  AuditLogger::instance().shutdown();

  QList<QStringList> records;
  QString error;
  QVERIFY2(readAuditRecordsForTest(auditDirectory.path(), &records, &error),
      qPrintable(error));
  QCOMPARE(records.size(), 1);
  QCOMPARE(records.first().at(2), QStringLiteral("Slider"));
  QCOMPARE(records.first().at(3), QStringLiteral("fake://slider-audit"));
  QCOMPARE(records.first().at(4), QStringLiteral("8.5"));
}

void TestPluginsPropertyRules::unknownIdentifiersRoundTripInLatin1_data()
{
  QTest::addColumn<QString>("identifier");
  QTest::addColumn<QString>("encoded");
  QTest::newRow("ascii") << QStringLiteral("future_extension[0]")
      << QStringLiteral("future_extension[0]");
  QTest::newRow("whitespace") << QStringLiteral("future extension")
      << QStringLiteral("\"future extension\"");
  QTest::newRow("unicode") << QStringLiteral("future_\u03a9")
      << QStringLiteral("\"future_\\u03a9\"");
  QTest::newRow("supplementary") << QStringLiteral("future_\U0001f680")
      << QStringLiteral("\"future_\\ud83d\\ude80\"");
  QTest::newRow("unpaired-surrogate")
      << QStringLiteral("future_") + QChar(ushort(0xd83d))
      << QStringLiteral("\"future_\\ud83d\"");
  QTest::newRow("backslash") << QStringLiteral("future\\field")
      << QStringLiteral("\"future\\\\field\"");
  QTest::newRow("quote") << QStringLiteral("future\"field")
      << QStringLiteral("\"future\\\"field\"");
  QTest::newRow("delimiters") << QStringLiteral("future={x},field")
      << QStringLiteral("\"future={x},field\"");
  QTest::newRow("comment-prefix") << QStringLiteral("#future")
      << QStringLiteral("\"#future\"");
}

void TestPluginsPropertyRules::unknownIdentifiersRoundTripInLatin1()
{
  QFETCH(QString, identifier);
  QFETCH(QString, encoded);
  AdlNode unknown;
  unknown.name = identifier;
  unknown.properties = {{identifier, QStringLiteral("value_\u03a9")}};
  QString text;
  QTextStream stream(&text);
  PluginElement::writeAdlNode(stream, unknown);
  stream.flush();
  QVERIFY(text.contains(encoded + QStringLiteral(" {")));
  QVERIFY(text.contains(encoded + QStringLiteral("=\"value_\\u03a9\"")));

  QString error;
  const auto parsed = AdlParser::parse(
      QString::fromLatin1(text.toLatin1()), &error);
  QVERIFY2(parsed.has_value(), qPrintable(error));
  QCOMPARE(parsed->children.size(), 1);
  const AdlNode &reopened = parsed->children.first();
  QCOMPARE(reopened.name, identifier);
  QCOMPARE(reopened.properties.size(), 1);
  QCOMPARE(reopened.properties.first().key, identifier);
  QCOMPARE(reopened.properties.first().value, QStringLiteral("value_\u03a9"));
}

void TestPluginsPropertyRules::pluginElementTypedRoundTripAndUnknownPreservation()
{
  PluginElement missing;
  QString error;
  QVERIFY(missing.loadFromAdlNode(missingPluginNode(), &error));
  QVERIFY(!missing.pluginAvailable());
  QVERIFY(!missing.diagnostic().isEmpty());
  const AdlNode preserved = missing.toAdlNode(QRect(10, 20, 90, 40));
  QCOMPARE(propertyValueForTest(preserved, QStringLiteral("futureFlag")),
      QStringLiteral("keep-me"));
  bool foundFuture = false;
  for (const AdlNode &child : preserved.children) {
    if (normalizedAdlName(child.name)
        == QStringLiteral("future_extension")) {
      foundFuture = propertyValueForTest(child, QStringLiteral("opaque"))
          == QStringLiteral("preserve-me");
    }
  }
  QVERIFY(foundFuture);

  int missingChangeNotifications = 0;
  missing.setChangedCallback(
      [&missingChangeNotifications]() { ++missingChangeNotifications; });
  QVariantMap missingProperties = missing.properties();
  missingProperties.insert(QStringLiteral("text"),
      QStringLiteral("Before rule"));
  QVERIFY(missing.setProperties(missingProperties));
  QCOMPARE(missingChangeNotifications, 1);
  QVERIFY(missing.setRuleText(QStringLiteral("After rule")));
  QCOMPARE(missing.ruleText(), QStringLiteral("After rule"));
  QCOMPARE(missingChangeNotifications, 1);

  FakePlugin plugin;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  AdlNode node;
  node.name = QStringLiteral("qtedm_plugin");
  node.properties = {
      {QStringLiteral("pluginId"), plugin.id_},
      {QStringLiteral("typeId"), plugin.typeId_},
      {QStringLiteral("schemaVersion"), QStringLiteral("1")},
  };
  AdlNode object;
  object.name = QStringLiteral("object");
  object.properties = {
      {QStringLiteral("x"), QStringLiteral("0")},
      {QStringLiteral("y"), QStringLiteral("0")},
      {QStringLiteral("width"), QStringLiteral("100")},
      {QStringLiteral("height"), QStringLiteral("30")},
  };
  AdlNode textProperty;
  textProperty.name = QStringLiteral("property");
  textProperty.properties = {
      {QStringLiteral("name"), QStringLiteral("text")},
      {QStringLiteral("type"), QStringLiteral("string")},
      {QStringLiteral("value"), QStringLiteral("Operator label")},
  };
  AdlNode colorProperty;
  colorProperty.name = QStringLiteral("property");
  colorProperty.properties = {
      {QStringLiteral("name"), QStringLiteral("color")},
      {QStringLiteral("type"), QStringLiteral("color")},
      {QStringLiteral("value"), QStringLiteral("#ff112233")},
  };
  AdlNode unknownProperty;
  unknownProperty.name = QStringLiteral("property");
  unknownProperty.properties = {
      {QStringLiteral("name"), QStringLiteral("futureKnob")},
      {QStringLiteral("type"), QStringLiteral("integer")},
      {QStringLiteral("value"), QStringLiteral("42")},
  };
  node.children = {object, textProperty, colorProperty, unknownProperty};

  PluginElement loaded;
  QVERIFY2(loaded.loadFromAdlNode(node, &error), qPrintable(error));
  QVERIFY(loaded.pluginAvailable());
  QCOMPARE(qobject_cast<QLabel *>(loaded.pluginWidget())->text(),
      QStringLiteral("Operator label"));
  QCOMPARE(loaded.properties().value(QStringLiteral("color")).value<QColor>(),
      QColor(QStringLiteral("#ff112233")));
  plugin.rejectProperties_ = true;
  QVariantMap rejected = loaded.properties();
  rejected.insert(QStringLiteral("text"), QStringLiteral("Rejected"));
  QVERIFY(!loaded.setProperties(rejected));
  QCOMPARE(qobject_cast<QLabel *>(loaded.pluginWidget())->text(),
      QStringLiteral("Operator label"));
  QCOMPARE(loaded.properties().value(QStringLiteral("text")).toString(),
      QStringLiteral("Operator label"));
  QVERIFY(loaded.diagnostic().contains(
      QStringLiteral("intentional property rejection")));
  plugin.rejectProperties_ = false;
  const AdlNode knownRoundTrip = loaded.toAdlNode(QRect(0, 0, 100, 30));
  bool retainedUnknownProperty = false;
  for (const AdlNode &child : knownRoundTrip.children) {
    if (normalizedAdlName(child.name) == QStringLiteral("property")
        && propertyValueForTest(child, QStringLiteral("name"))
            == QStringLiteral("futureKnob")) {
      retainedUnknownProperty =
          propertyValueForTest(child, QStringLiteral("value"))
              == QStringLiteral("42");
    }
  }
  QVERIFY(retainedUnknownProperty);
  QtedmPluginRuntime *runtime = loaded.createRuntime(&error);
  QVERIFY(runtime);
  QVERIFY(runtime->start(&error));
  QCOMPARE(FakePluginRuntime::starts, 1);
  runtime->stop();
  delete runtime;
  QCOMPARE(FakePluginRuntime::stops, 1);
}

void TestPluginsPropertyRules::constructionFailureCreatesDiagnosticPlaceholder()
{
  FakePlugin plugin;
  plugin.failConstruction_ = true;
  QVERIFY(QtedmPluginManager::instance().registerPluginObject(&plugin));
  AdlNode node = missingPluginNode();
  node.properties[0].value = plugin.id_;
  node.properties[1].value = plugin.typeId_;
  node.properties[2].value = QStringLiteral("1");
  PluginElement element;
  QString error;
  QVERIFY(element.loadFromAdlNode(node, &error));
  QVERIFY(!element.pluginAvailable());
  QVERIFY(element.diagnostic().contains(
      QStringLiteral("intentional construction failure")));
}

void TestPluginsPropertyRules::rulesParseRoundTripCyclesAndSandbox()
{
  QtedmRuleSet rules;
  QtedmPropertyRule rule;
  rule.id = QStringLiteral("visible_when_enabled");
  rule.property = QtedmRuleProperty::kVisible;
  rule.expression = QStringLiteral("A>0");
  rule.trueValue = QStringLiteral("true");
  rule.falseValue = QStringLiteral("false");
  rule.inputs = {{QLatin1Char('A'), QStringLiteral("soft:plugins_rules:rule"),
      QtedmRuleInputType::kBoolean}};
  rules.rules.append(rule);
  QStringList diagnostics;
  QVERIFY(PropertyRules::validate(&rules, &diagnostics));

  QString text;
  QTextStream stream(&text);
  PropertyRules::writeAdl(stream, 3, rules);
  QString parseError;
  const auto document = AdlParser::parse(text, &parseError);
  QVERIFY2(document.has_value(), qPrintable(parseError));
  QCOMPARE(document->children.size(), 1);
  QtedmRuleSet parsed;
  int targetIndex = -1;
  QVERIFY(PropertyRules::parseAdl(document->children.first(), &parsed,
      &targetIndex, &parseError));
  QCOMPARE(targetIndex, 3);
  QCOMPARE(parsed.rules.first().id, rule.id);
  QCOMPARE(parsed.rules.first().inputs.first().channel,
      QStringLiteral("soft:plugins_rules:rule"));

  QtedmRuleSet invalidBoolean = rules;
  invalidBoolean.rules.first().trueValue = QStringLiteral("maybe");
  QVERIFY(!PropertyRules::validate(&invalidBoolean, &diagnostics));
  QVERIFY(diagnostics.join(QLatin1Char('\n')).contains(
      QStringLiteral("Boolean values")));

  for (const QString &expression : {
           QStringLiteral("python(A)"),
           QStringLiteral("javascript(A)"),
           QStringLiteral("system(A)"),
           QStringLiteral("spawn(A)"),
           QStringLiteral("file(A)"),
           QStringLiteral("filesystem(A)"),
           QStringLiteral("read(A)"),
           QStringLiteral("write(A)"),
           QStringLiteral("http(A)"),
           QStringLiteral("socket(A)"),
           QStringLiteral("put(A)")}) {
    QVERIFY2(!PropertyRules::isExpressionSandboxed(
        expression, &parseError), qPrintable(expression));
  }
  QVERIFY(!PropertyRules::isExpressionSandboxed(
      QString(80, QLatin1Char('A')), &parseError));
  QVERIFY(parseError.contains(QStringLiteral("79")));

  QtedmRuleSet cyclic;
  QtedmPropertyRule first = rule;
  first.id = QStringLiteral("first");
  first.dependsOn = QStringList{QStringLiteral("second")};
  QtedmPropertyRule second = rule;
  second.id = QStringLiteral("second");
  second.dependsOn = QStringList{QStringLiteral("first")};
  cyclic.rules = {first, second};
  QVERIFY(!PropertyRules::validate(&cyclic, &diagnostics));
  QVERIFY(diagnostics.join(QLatin1Char('\n')).contains(
      QStringLiteral("cycle"), Qt::CaseInsensitive));
}

void TestPluginsPropertyRules::rulesEvaluateRateLimitDisconnectAndRestore()
{
  const QString pv = QStringLiteral("__plugins_rules:rule_value");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(pv);
  soft.setConnected(pv, true);
  soft.publishValue(pv, 1.0);

  QLabel target(QStringLiteral("Original"));
  QtedmPropertyRule rule;
  rule.id = QStringLiteral("text_rule");
  rule.property = QtedmRuleProperty::kText;
  rule.expression = QStringLiteral("A>0");
  rule.trueValue = QStringLiteral("On");
  rule.falseValue = QStringLiteral("Off");
  rule.rateLimitHz = 1.0;
  rule.inputs = {{QLatin1Char('A'), pv, QtedmRuleInputType::kNumber}};
  QtedmPropertyRule enabledRule = rule;
  enabledRule.id = QStringLiteral("enabled_rule");
  enabledRule.property = QtedmRuleProperty::kEnabled;
  enabledRule.trueValue = QStringLiteral("false");
  enabledRule.falseValue = QStringLiteral("true");
  QtedmRuleSet rules;
  rules.rules = {rule, enabledRule};

  PropertyRuleRuntime runtime(&target, rules);
  QString error;
  QVERIFY2(runtime.start(&error), qPrintable(error));
  QTRY_COMPARE(target.text(), QStringLiteral("On"));
  QTRY_VERIFY(!target.isEnabled());
  const quint64 initialEvaluations = runtime.evaluationCount();
  for (int index = 0; index < 20; ++index) {
    soft.publishValue(pv, index % 2);
  }
  QTest::qWait(100);
  QVERIFY(runtime.evaluationCount() <= initialEvaluations + 1);

  QTest::qWait(1000);
  soft.publishValue(pv, 0.0);
  QTRY_COMPARE(target.text(), QStringLiteral("Off"));
  QTRY_VERIFY(target.isEnabled());
  soft.setConnected(pv, false);
  QTRY_COMPARE(target.text(), QStringLiteral("Original"));
  QTRY_VERIFY(target.isEnabled());

  soft.setConnected(pv, true);
  soft.publishValue(pv, 1.0);
  QTest::qWait(1000);
  QTRY_COMPARE(target.text(), QStringLiteral("On"));
  QTRY_VERIFY(!target.isEnabled());
  runtime.stop();
  QCOMPARE(target.text(), QStringLiteral("Original"));
  QVERIFY(target.isEnabled());
  soft.setConnected(pv, false);
  soft.unregisterName(pv);
}

void TestPluginsPropertyRules::textRuleRestoresLatestMonitorSample()
{
  const QString pv = QStringLiteral("__plugins_rules:monitor_rule");
  auto &soft = SoftPvRegistry::instance();
  soft.registerName(pv);
  const auto cleanup = qScopeGuard([&]() { soft.unregisterName(pv); });
  soft.setConnected(pv, true);
  soft.publishValue(pv, 0.0);
  TextMonitorElement monitor;
  monitor.resize(200, 32);
  monitor.setExecuteMode(true);
  monitor.setRuntimeConnected(true);
  monitor.setRuntimeText(QStringLiteral("42"));
  QtedmPropertyRule rule;
  rule.id = QStringLiteral("monitor_text");
  rule.property = QtedmRuleProperty::kText;
  rule.expression = QStringLiteral("A>0");
  rule.trueValue = QStringLiteral("RUNNING");
  rule.falseValue = QStringLiteral("STOPPED");
  rule.inputs = {{QLatin1Char('A'), pv, QtedmRuleInputType::kNumber}};
  QtedmRuleSet rules;
  rules.rules = {rule};
  PropertyRuleRuntime runtime(&monitor, rules);
  QVERIFY(runtime.start());
  QTRY_COMPARE(monitor.text(), QStringLiteral("STOPPED"));
  const QImage stopped = monitor.grab().toImage();
  soft.publishValue(pv, 1.0);
  QTRY_COMPARE(monitor.text(), QStringLiteral("RUNNING"));
  QVERIFY(stopped != monitor.grab().toImage());
  monitor.setRuntimeText(QStringLiteral("91"));
  QCOMPARE(monitor.text(), QStringLiteral("RUNNING"));
  soft.setConnected(pv, false);
  QTRY_COMPARE(monitor.text(), QStringLiteral("91"));
  soft.setConnected(pv, true);
  soft.publishValue(pv, 0.0);
  QTRY_COMPARE(monitor.text(), QStringLiteral("STOPPED"));
  monitor.setRuntimeText(QStringLiteral("17"));
  runtime.stop();
  QCOMPARE(monitor.text(), QStringLiteral("17"));
  monitor.setRuleText(QString());
  QVERIFY(monitor.text().isEmpty());
  monitor.clearRuleText();
  QCOMPARE(monitor.text(), QStringLiteral("17"));
}

void TestPluginsPropertyRules::colorRulesPaintAndRestoreBuiltInWidgets()
{
  RectangleElement rectangle;
  rectangle.resize(50, 50);
  rectangle.setFill(RectangleFill::kSolid);
  rectangle.setForegroundColor(Qt::blue);
  QtedmPropertyRule rule;
  rule.id = QStringLiteral("color");
  rule.property = QtedmRuleProperty::kForeground;
  rule.expression = QStringLiteral("1");
  rule.trueValue = QStringLiteral("#ff0000");
  rule.falseValue = QStringLiteral("#00ff00");
  QtedmRuleSet rules;
  rules.rules = {rule};
  PropertyRuleRuntime runtime(&rectangle, rules);
  QVERIFY(runtime.start());
  QTRY_COMPARE(rectangle.color(), QColor(Qt::red));
  QImage image(rectangle.size(), QImage::Format_ARGB32);
  image.fill(Qt::transparent);
  rectangle.render(&image);
  QCOMPARE(image.pixelColor(25, 25), QColor(Qt::red));
  runtime.stop();
  QCOMPARE(rectangle.color(), QColor(Qt::blue));
  rectangle.render(&image);
  QCOMPARE(image.pixelColor(25, 25), QColor(Qt::blue));

  TextElement text;
  text.setForegroundColor(Qt::blue);
  PropertyRuleRuntime textRuntime(&text, rules);
  QVERIFY(textRuntime.start());
  QTRY_COMPARE(text.foregroundColor(), QColor(Qt::red));
  textRuntime.stop();
  QCOMPARE(text.foregroundColor(), QColor(Qt::blue));

  BarMonitorElement bar;
  bar.setForegroundColor(Qt::blue);
  bar.setBackgroundColor(Qt::yellow);
  rule.id = QStringLiteral("background");
  rule.property = QtedmRuleProperty::kBackground;
  rule.trueValue = QStringLiteral("#000000");
  rules.rules.append(rule);
  PropertyRuleRuntime barRuntime(&bar, rules);
  QVERIFY(barRuntime.start());
  QTRY_COMPARE(bar.foregroundColor(), QColor(Qt::red));
  QTRY_COMPARE(bar.backgroundColor(), QColor(Qt::black));
  barRuntime.stop();
  QCOMPARE(bar.foregroundColor(), QColor(Qt::blue));
  QCOMPARE(bar.backgroundColor(), QColor(Qt::yellow));

  QWidget parent;
  QPalette palette = parent.palette();
  palette.setColor(QPalette::Window, Qt::yellow);
  parent.setPalette(palette);
  HeatmapElement heatmap(&parent);
  rules.rules = {rule};
  PropertyRuleRuntime heatmapRuntime(&heatmap, rules);
  const bool originalAutoFill = heatmap.autoFillBackground();
  QVERIFY(heatmapRuntime.start());
  QTRY_COMPARE(heatmap.palette().color(QPalette::Window), QColor(Qt::black));
  heatmapRuntime.stop();
  QCOMPARE(heatmap.palette().color(QPalette::Window), QColor(Qt::yellow));
  QCOMPARE(heatmap.autoFillBackground(), originalAutoFill);
  QCOMPARE(parent.palette().color(QPalette::Window), QColor(Qt::yellow));
}

void TestPluginsPropertyRules::displayRulesAndMissingPluginSurviveSaveAndUndo()
{
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  const QString source = directory.filePath(
      QStringLiteral("plugins-property-rules.adl"));
  QFile file(source);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  const QByteArray adl =
      "file { name=\"plugins-property-rules.adl\" version=040004 }\n"
      "display { object { x=0 y=0 width=320 height=160 } clr=14 bclr=0 }\n"
      "color map { ncolors=2 colors { ffffff, 000000, } }\n"
      "text { object { x=20 y=20 width=120 height=30 } textix=\"Caf\351 20\260C\" }\n"
      "qtedm_plugin {\n"
      "  pluginId=\"org.missing.plugin\"\n"
      "  typeId=\"future_widget\"\n"
      "  schemaVersion=9\n"
      "  futureFlag=\"preserve-me\"\n"
      "  object { x=20 y=70 width=180 height=40 }\n"
      "  future_extension { opaque=\"still-here\" }\n"
      "}\n"
      "qtedm_rules {\n"
      "  targetIndex=0\n"
      "  rule {\n"
      "    id=\"show\"\n"
      "    property=\"visible\"\n"
      "    expression=\"A>0\"\n"
      "    trueValue=\"true\"\n"
      "    falseValue=\"false\"\n"
      "    disconnect=\"restore\"\n"
      "    rateHz=10\n"
      "    input { variable=\"A\" channel=\"__plugins_rules:display\" type=\"number\" }\n"
      "  }\n"
      "}\n";
  QCOMPARE(file.write(adl), qint64(adl.size()));
  file.close();

  auto state = std::make_shared<DisplayState>();
  state->editMode = true;
  DisplayWindow window(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  QString error;
  QVERIFY2(window.loadFromFile(source, &error), qPrintable(error));
  QJsonObject stateObject = window.testStateObject();
  QCOMPARE(stateObject.value(QStringLiteral("rule_target_count")).toInt(), 1);
  bool foundMissingPlugin = false;
  for (const QJsonValue &value :
       stateObject.value(QStringLiteral("widgets")).toArray()) {
    const QJsonObject widget = value.toObject();
    if (widget.value(QStringLiteral("type")).toString()
        == QStringLiteral("qtedm_plugin")) {
      foundMissingPlugin = true;
      QVERIFY(!widget.value(QStringLiteral("available")).toBool());
    }
  }
  QVERIFY(foundMissingPlugin);

  const QString firstSave =
      directory.filePath(QStringLiteral("plugins-property-rules-saved.adl"));
  QVERIFY(window.saveToPath(firstSave));
  QFile saved(firstSave);
  QVERIFY(saved.open(QIODevice::ReadOnly));
  QByteArray savedText = saved.readAll();
  QVERIFY(savedText.contains("qtedm_rules"));
  QVERIFY(savedText.contains("Caf\351 20\260C"));
  QVERIFY(savedText.contains("futureFlag=\"preserve-me\""));
  QVERIFY(savedText.contains("opaque=\"still-here\""));

  window.setGridSpacing(window.gridSpacing() + 1);
  QVERIFY(window.undoStack()->count() > 0);
  window.triggerUndo();
  const QString afterUndo =
      directory.filePath(
          QStringLiteral("plugins-property-rules-after-undo.adl"));
  QVERIFY(window.saveToPath(afterUndo));
  QFile undoFile(afterUndo);
  QVERIFY(undoFile.open(QIODevice::ReadOnly));
  savedText = undoFile.readAll();
  QVERIFY(savedText.contains("qtedm_rules"));
  QVERIFY(savedText.contains("Caf\351 20\260C"));
  QVERIFY(savedText.contains("futureFlag=\"preserve-me\""));

  window.triggerRedo();
  const QString afterRedo = directory.filePath(QStringLiteral("after-redo.adl"));
  QVERIFY(window.saveToPath(afterRedo));
  QFile redoFile(afterRedo);
  QVERIFY(redoFile.open(QIODevice::ReadOnly));
  QVERIFY(redoFile.readAll().contains("Caf\351 20\260C"));

  DisplayWindow reopened(QApplication::palette(), QApplication::palette(),
      QApplication::font(), QApplication::font(), state);
  QVERIFY2(reopened.loadFromFile(afterUndo, &error), qPrintable(error));
  QCOMPARE(reopened.testStateObject().value(
      QStringLiteral("rule_target_count")).toInt(), 1);
}

QTEST_MAIN(TestPluginsPropertyRules)
#include "test_plugins_property_rules.moc"
