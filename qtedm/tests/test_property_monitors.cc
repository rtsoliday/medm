#include <QtTest/QtTest>

#include <QDataStream>
#include <QHash>
#include <QHostAddress>
#include <QNetworkDatagram>
#include <QScopeGuard>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>

#include <cadef.h>
#include <caeventmask.h>

#include "shared_channel_manager.h"

/* QtEDM asks for limits, precision, units and states with a property
 * monitor, DBE_PROPERTY. These tests run it against small Channel Access
 * servers, on the loopback interface only, that refuse such a monitor in the
 * ways servers in the field do. */

namespace {

/* Channel Access messages. Each has a 16 byte big-endian header. */
enum Command : quint16
{
  kVersion = 0,
  kEventAdd = 1,
  kEventCancel = 2,
  kSearch = 6,
  kError = 11,
  kClearChannel = 12,
  kReadNotify = 15,
  kCreateChannel = 18,
  kAccessRights = 22,
  kEcho = 23
};

constexpr quint16 kMinorVersion = 13;
constexpr int kHeaderBytes = 16;
constexpr int kReadOnlyAccess = 1;
constexpr double kValue = 123.4567;

struct Header
{
  quint16 command = 0;
  quint16 size = 0;
  quint16 type = 0;
  quint16 count = 0;
  quint32 first = 0;
  quint32 second = 0;
};

Header readHeader(const QByteArray &bytes)
{
  Header header;
  QDataStream stream(bytes);
  stream >> header.command >> header.size >> header.type >> header.count
      >> header.first >> header.second;
  return header;
}

QByteArray message(quint16 command, quint16 type, quint16 count,
    quint32 first, quint32 second, QByteArray body = QByteArray())
{
  while (body.size() % 8 != 0) {
    body.append('\0');
  }
  QByteArray bytes;
  QDataStream stream(&bytes, QIODevice::WriteOnly);
  stream << command << quint16(body.size()) << type << count << first
      << second;
  return bytes + body;
}

/* One server on its own TCP port. Every PV is a DBF_DOUBLE. */
class TestServer : public QObject
{
public:
  enum class Refusal
  {
    kNone,
    /* ECA_BADMASK with the request's header, as from servers written before
     * DBE_PROPERTY. */
    kBadMask,
    /* ECA_BADMONID with a zeroed header, which the CA library cannot match
     * to the subscription. */
    kBadMonitorId,
    /* The same, and the circuit is closed, as by the Arinax MD3. */
    kBadMonitorIdAndClose
  };

  explicit TestServer(Refusal refusal)
    : refusal_(refusal)
  {
    connect(&tcp_, &QTcpServer::newConnection, this, [this]() {
      while (QTcpSocket *socket = tcp_.nextPendingConnection()) {
        ++circuits;
        socket->write(message(kVersion, 0, kMinorVersion, 0, 0));
        connect(socket, &QTcpSocket::readyRead, this,
            [this, socket]() { read(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
          pending_.remove(socket);
          propertyMonitors_.remove(socket);
          channels_.remove(socket);
          socket->deleteLater();
        });
      }
    });
    listening = tcp_.listen(QHostAddress::LocalHost);
  }

  ~TestServer() override
  {
    /* The sockets go with tcp_, after the tables they are listed in. */
    const auto sockets = tcp_.findChildren<QTcpSocket *>();
    for (QTcpSocket *socket : sockets) {
      socket->disconnect(this);
    }
  }

  quint16 port() const { return tcp_.serverPort(); }

  /* Posts to every accepted property monitor. */
  void postProperties()
  {
    for (auto it = propertyMonitors_.cbegin();
        it != propertyMonitors_.cend(); ++it) {
      it.key()->write(message(kEventAdd, DBR_CTRL_DOUBLE, 1, ECA_NORMAL,
          it.value(), controlDouble()));
    }
  }

  void setAccess(quint32 rights)
  {
    access = rights;
    for (auto it = channels_.cbegin(); it != channels_.cend(); ++it) {
      it.key()->write(message(kAccessRights, 0, 0, it.value(), access));
    }
  }

  void closeCircuits()
  {
    const auto sockets = pending_.keys();
    for (QTcpSocket *socket : sockets) {
      socket->disconnectFromHost();
    }
  }

  bool listening = false;
  double highLimit = 200.0;
  quint32 access = kReadOnlyAccess;
  int circuits = 0;
  int propertyMonitors = 0;
  int propertyReads = 0;

private:
  QByteArray controlDouble() const
  {
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream << qint16(0) << qint16(0) << qint16(4) << qint16(0);
    stream.writeRawData("mm\0\0\0\0\0\0", 8);
    stream << highLimit << 0.0 << 190.0 << 180.0 << 20.0 << 10.0
        << highLimit << 0.0 << kValue;
    return bytes;
  }

  static QByteArray timeDouble()
  {
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream << qint16(0) << qint16(0) << quint32(1000) << quint32(0)
        << qint32(0) << kValue;
    return bytes;
  }

  void read(QTcpSocket *socket)
  {
    QByteArray &bytes = pending_[socket];
    bytes += socket->readAll();
    if (socket->state() != QAbstractSocket::ConnectedState) {
      return;
    }
    while (bytes.size() >= kHeaderBytes) {
      const Header header = readHeader(bytes);
      if (bytes.size() < kHeaderBytes + header.size) {
        return;
      }
      const QByteArray request = bytes.left(kHeaderBytes + header.size);
      bytes.remove(0, request.size());
      if (!answer(socket, header, request)) {
        socket->disconnectFromHost();
        return;
      }
    }
  }

  /* Returns false to close the circuit. */
  bool answer(QTcpSocket *socket, const Header &request,
      const QByteArray &bytes)
  {
    switch (request.command) {
    case kCreateChannel:
      channels_.insert(socket, request.first);
      socket->write(message(kAccessRights, 0, 0, request.first, access));
      socket->write(message(kCreateChannel, DBF_DOUBLE, 1,
          request.first, request.first));
      return true;
    case kEventAdd: {
      QDataStream stream(bytes.mid(kHeaderBytes + 12, 2));
      quint16 mask = 0;
      stream >> mask;
      if (mask != DBE_PROPERTY) {
        socket->write(message(kEventAdd, request.type, 1, ECA_NORMAL,
            request.second, timeDouble()));
        return true;
      }
      ++propertyMonitors;
      if (refusal_ == Refusal::kNone) {
        propertyMonitors_.insert(socket, request.second);
        socket->write(message(kEventAdd, request.type, 1, ECA_NORMAL,
            request.second, controlDouble()));
        return true;
      }
      const bool matched = refusal_ == Refusal::kBadMask;
      socket->write(message(kError, 0, 0, 0,
          matched ? ECA_BADMASK : ECA_BADMONID,
          (matched ? bytes.left(kHeaderBytes)
                   : QByteArray(kHeaderBytes, '\0'))
              + QByteArray("event add req with mask=8", 26)));
      return refusal_ != Refusal::kBadMonitorIdAndClose;
    }
    case kEventCancel:
      socket->write(message(kEventAdd, request.type, 0, request.first,
          request.second));
      return true;
    case kReadNotify:
      if (request.type == DBR_CTRL_DOUBLE) {
        ++propertyReads;
      }
      socket->write(message(kReadNotify, request.type, 1, ECA_NORMAL,
          request.second, controlDouble()));
      return true;
    case kClearChannel:
      socket->write(message(kClearChannel, 0, 0, request.first,
          request.second));
      return true;
    case kEcho:
      socket->write(message(kEcho, 0, 0, 0, 0));
      return true;
    default:
      return true;
    }
  }

  const Refusal refusal_;
  QTcpServer tcp_;
  QHash<QTcpSocket *, QByteArray> pending_;
  QMultiHash<QTcpSocket *, quint32> propertyMonitors_;
  QMultiHash<QTcpSocket *, quint32> channels_;
};

/* A monitored PV and what its subscriber last received. */
struct Monitor
{
  SharedChannelData data;
  bool connected = false;
  int disconnects = 0;
  SubscriptionHandle handle;

  explicit Monitor(const QString &pvName)
  {
    handle = SharedChannelManager::instance().subscribe(pvName,
        DBR_TIME_DOUBLE, 1,
        [this](const SharedChannelData &received) { data = received; },
        [this](bool isConnected, const SharedChannelData &) {
          disconnects += connected && !isConnected;
          connected = isConnected;
          if (!isConnected) {
            data = SharedChannelData{};
          }
        });
  }

  bool complete(double highLimit = 200.0) const
  {
    return connected && data.hasValue && data.numericValue == kValue
        && data.hasControlInfo && data.precision == 4
        && data.hopr == highLimit && data.units == QStringLiteral("mm");
  }
};

}  // namespace

class TestPropertyMonitors : public QObject
{
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanup();
  void acceptedMonitorIsNotReadAsWell();
  void refusedMonitorIsReadOnce_data();
  void refusedMonitorIsReadOnce();
  void closedCircuitStaysOpenOnceTheServerIsKnown();
  void limitsAreReadAgainOnReconnect();
  void limitsAreReadAgainWhenReadAccessIsGranted();
  void serverIsKnownByNameAndByAddress();
  void listedServerIsNeverAsked_data();
  void listedServerIsNeverAsked();
  void noServerIsAskedUntilListedNamesAreKnown();
  void serverListIsSplitIntoHostsAndPorts();

private:
  void answerSearches();

  QUdpSocket udp_;
  /* The server of each PV, by the part of the name before the colon. */
  QHash<QByteArray, TestServer *> servers_;
  /* In QTEDM_NO_PROPERTY_HOSTS, which is read once. */
  TestServer listedByName_{TestServer::Refusal::kBadMonitorIdAndClose};
  TestServer listedByAddress_{TestServer::Refusal::kBadMonitorIdAndClose};
};

void TestPropertyMonitors::initTestCase()
{
  QVERIFY(udp_.bind(QHostAddress(QHostAddress::LocalHost)));
  connect(&udp_, &QUdpSocket::readyRead, this,
      [this]() { answerSearches(); });
  /* Before the first channel: the CA library reads these once. */
  qputenv("EPICS_CA_ADDR_LIST",
      "127.0.0.1:" + QByteArray::number(udp_.localPort()));
  qputenv("EPICS_CA_AUTO_ADDR_LIST", "NO");
  qunsetenv("EPICS_CA_NAME_SERVERS");
  QVERIFY(listedByName_.listening && listedByAddress_.listening);
  qputenv("QTEDM_NO_PROPERTY_HOSTS",
      "localhost:" + QByteArray::number(listedByName_.port())
          + ", 127.0.0.1:" + QByteArray::number(listedByAddress_.port()));
}

void TestPropertyMonitors::cleanup()
{
  servers_.clear();
  QCOMPARE(SharedChannelManager::instance().uniqueChannelCount(), 0);
}

void TestPropertyMonitors::answerSearches()
{
  while (udp_.hasPendingDatagrams()) {
    const QNetworkDatagram datagram = udp_.receiveDatagram();
    QByteArray bytes = datagram.data();
    QByteArray replies;
    while (bytes.size() >= kHeaderBytes) {
      const Header header = readHeader(bytes);
      const QByteArray name(
          bytes.mid(kHeaderBytes, header.size).constData());
      bytes.remove(0, kHeaderBytes + header.size);
      const TestServer *server
          = servers_.value(name.left(name.indexOf(':')), nullptr);
      if (header.command == kSearch && server) {
        QByteArray version;
        QDataStream(&version, QIODevice::WriteOnly) << kMinorVersion;
        replies += message(kSearch, server->port(), 0, 0xffffffffu,
            header.first, version);
      }
    }
    if (!replies.isEmpty()) {
      udp_.writeDatagram(message(kVersion, 0, kMinorVersion, 0, 0) + replies,
          datagram.senderAddress(), quint16(datagram.senderPort()));
    }
  }
}

void TestPropertyMonitors::acceptedMonitorIsNotReadAsWell()
{
  TestServer server(TestServer::Refusal::kNone);
  QVERIFY(server.listening);
  servers_.insert("accepts", &server);
  Monitor pv(QStringLiteral("accepts:1"));
  QTRY_VERIFY(pv.complete());

  server.highLimit = 500.0;
  server.postProperties();
  QTRY_VERIFY(pv.complete(500.0));
  QCOMPARE(server.propertyMonitors, 1);
  QCOMPARE(server.propertyReads, 0);
}

void TestPropertyMonitors::refusedMonitorIsReadOnce_data()
{
  QTest::addColumn<int>("refusal");
  QTest::newRow("error matched to the monitor")
      << int(TestServer::Refusal::kBadMask);
  QTest::newRow("error naming only the server")
      << int(TestServer::Refusal::kBadMonitorId);
}

void TestPropertyMonitors::refusedMonitorIsReadOnce()
{
  QFETCH(int, refusal);
  TestServer server{TestServer::Refusal(refusal)};
  QVERIFY(server.listening);
  servers_.insert("refuses", &server);

  /* Both are connected before the first refusal is known. */
  Monitor first(QStringLiteral("refuses:1"));
  Monitor second(QStringLiteral("refuses:2"));
  QTRY_VERIFY(first.complete());
  QTRY_VERIFY(second.complete());
  QCOMPARE(server.propertyReads, 2);
  const int asked = server.propertyMonitors;
  QVERIFY(asked <= 2);

  /* A later channel is not asked for a property monitor at all. */
  Monitor later(QStringLiteral("refuses:3"));
  QTRY_VERIFY(later.complete());
  QCOMPARE(server.propertyReads, 3);
  QCOMPARE(server.propertyMonitors, asked);
  QCOMPARE(server.circuits, 1);
}

void TestPropertyMonitors::closedCircuitStaysOpenOnceTheServerIsKnown()
{
  TestServer server(TestServer::Refusal::kBadMonitorIdAndClose);
  QVERIFY(server.listening);
  servers_.insert("closes", &server);
  Monitor first(QStringLiteral("closes:1"));
  Monitor second(QStringLiteral("closes:2"));
  QTRY_VERIFY(server.propertyMonitors > 0);
  QTRY_VERIFY(!first.connected && !second.connected && first.disconnects > 0);

  /* The CA library waits about ten seconds before it searches again. */
  SharedChannelManager::instance().retryDisconnectedChannels();
  QTRY_VERIFY(first.complete());
  QTRY_VERIFY(second.complete());

  Monitor later(QStringLiteral("closes:3"));
  QTRY_VERIFY(later.complete());
  QCOMPARE(server.propertyMonitors, 1);
  QCOMPARE(server.propertyReads, 3);
  QCOMPARE(server.circuits, 2);
  QCOMPARE(first.disconnects, 1);
}

void TestPropertyMonitors::limitsAreReadAgainOnReconnect()
{
  TestServer server(TestServer::Refusal::kBadMask);
  QVERIFY(server.listening);
  servers_.insert("restarts", &server);
  Monitor pv(QStringLiteral("restarts:1"));
  QTRY_VERIFY(pv.complete());

  server.highLimit = 500.0;
  server.closeCircuits();
  QTRY_VERIFY(!pv.connected);
  SharedChannelManager::instance().retryDisconnectedChannels();
  QTRY_VERIFY(pv.complete(500.0));
  QCOMPARE(server.propertyReads, 2);
  QCOMPARE(server.propertyMonitors, 1);
}

void TestPropertyMonitors::limitsAreReadAgainWhenReadAccessIsGranted()
{
  TestServer server(TestServer::Refusal::kBadMask);
  QVERIFY(server.listening);
  servers_.insert("access", &server);
  Monitor pv(QStringLiteral("access:1"));
  QTRY_VERIFY(pv.complete());

  auto &manager = SharedChannelManager::instance();
  auto *channel = manager.channels_.cbegin().value();
  server.setAccess(0);
  QTRY_VERIFY(!channel->canRead);
  QVERIFY(!channel->cachedData.hasControlInfo);

  server.highLimit = 500.0;
  server.setAccess(kReadOnlyAccess);
  QTRY_VERIFY(pv.complete(500.0));
  QCOMPARE(server.propertyReads, 2);
  QCOMPARE(server.propertyMonitors, 1);
}

void TestPropertyMonitors::serverIsKnownByNameAndByAddress()
{
  auto &manager = SharedChannelManager::instance();
  const auto &servers = manager.serversWithoutPropertyMonitors_;
  manager.addServerWithoutPropertyMonitors(QStringLiteral("localhost:5999"));
  QVERIFY(servers.contains(QStringLiteral("localhost:5999")));
  QTRY_VERIFY(servers.contains(QStringLiteral("127.0.0.1:5999")));
  /* Another server on the same host is another server. */
  QVERIFY(!servers.contains(QStringLiteral("127.0.0.1:5998")));

  const int known = servers.size();
  manager.addServerWithoutPropertyMonitors(QStringLiteral("<disconnected>"));
  manager.addServerWithoutPropertyMonitors(QString());
  QCOMPARE(servers.size(), known);
}

void TestPropertyMonitors::listedServerIsNeverAsked_data()
{
  QTest::addColumn<bool>("byName");
  QTest::newRow("by name") << true;
  QTest::newRow("by address") << false;
}

void TestPropertyMonitors::listedServerIsNeverAsked()
{
  QFETCH(bool, byName);
  TestServer &server = byName ? listedByName_ : listedByAddress_;
  servers_.insert("listed", &server);
  Monitor pv(QStringLiteral("listed:1"));
  QTRY_VERIFY(pv.complete());
  QCOMPARE(server.propertyMonitors, 0);
  QCOMPARE(server.propertyReads, 1);
  QCOMPARE(server.circuits, 1);
  QCOMPARE(pv.disconnects, 0);
}

void TestPropertyMonitors::noServerIsAskedUntilListedNamesAreKnown()
{
  auto &manager = SharedChannelManager::instance();
  QTRY_COMPARE(manager.listedServerLookups_, 0);
  TestServer server(TestServer::Refusal::kNone);
  QVERIFY(server.listening);
  servers_.insert("waits", &server);

  manager.listedServerLookups_ = 1;
  const auto restore = qScopeGuard(
      [&manager]() { manager.listedServerLookups_ = 0; });
  Monitor pv(QStringLiteral("waits:1"));
  QTRY_VERIFY(pv.data.hasValue);
  QTest::qWait(100);
  QCOMPARE(server.propertyMonitors, 0);
  QVERIFY(!pv.data.hasControlInfo);

  manager.listedServerLookups_ = 0;
  manager.updateControlInfoRequests();
  QTRY_VERIFY(pv.complete());
  QCOMPARE(server.propertyMonitors, 1);
  QCOMPARE(server.propertyReads, 0);
}

void TestPropertyMonitors::serverListIsSplitIntoHostsAndPorts()
{
  using Servers = QVector<QPair<QString, QString>>;
  QStringList invalid;
  const Servers servers = SharedChannelManager::parseServerList(
      QStringLiteral(" a.example, 192.0.2.7:5066,,b.example:1\tc:65535 "),
      5064, &invalid);
  const Servers expected{
      {QStringLiteral("a.example"), QStringLiteral(":5064")},
      {QStringLiteral("192.0.2.7"), QStringLiteral(":5066")},
      {QStringLiteral("b.example"), QStringLiteral(":1")},
      {QStringLiteral("c"), QStringLiteral(":65535")}};
  QCOMPARE(servers, expected);
  QVERIFY(invalid.isEmpty());

  QVERIFY(SharedChannelManager::parseServerList(
      QStringLiteral(":5064 a: b:x c:0 d:65536 e:1:2"), 5064,
      &invalid).isEmpty());
  QCOMPARE(invalid, QStringList({QStringLiteral(":5064"),
      QStringLiteral("a:"), QStringLiteral("b:x"), QStringLiteral("c:0"),
      QStringLiteral("d:65536"), QStringLiteral("e:1:2")}));
}

QTEST_GUILESS_MAIN(TestPropertyMonitors)

#include "test_property_monitors.moc"
