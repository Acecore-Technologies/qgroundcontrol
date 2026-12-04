#include "TCPServerLinkTest.h"

#include <QtCore/QSettings>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "LinkManager.h"
#include "TCPServerLink.h"

namespace {

quint16 freeTcpPort()
{
    QTcpServer server;
    return server.listen(QHostAddress::LocalHost) ? server.serverPort() : 0;
}

}  // namespace

void TCPServerLinkTest::cleanup()
{
    // The server closes in its worker thread: wait for the link to be gone so that it does not leak into the next test
    (void) QTest::qWaitFor(
        [this]() {
            linkManager()->disconnectAll();
            return linkManager()->links().isEmpty();
        },
        TestTimeout::mediumMs());
    _config.reset();

    CommsTest::cleanup();
}

LinkInterface* TCPServerLinkTest::_createListeningLink(quint16& port)
{
    port = freeTcpPort();
    if (port == 0) {
        return nullptr;
    }

    TCPServerConfiguration* const tcpServerConfig = new TCPServerConfiguration(QStringLiteral("TcpServerTest"));
    tcpServerConfig->setDynamic(true);
    tcpServerConfig->setPort(port);

    _config = linkManager()->addConfiguration(tcpServerConfig);
    if (!linkManager()->createConnectedLink(_config)) {
        return nullptr;
    }

    LinkInterface* const link = _config->link();
    QSignalSpy listeningSpy(link, &LinkInterface::connected);
    if (!listeningSpy.wait(TestTimeout::mediumMs())) {
        return nullptr;
    }

    return link;
}

void TCPServerLinkTest::_testSetHostTakesPort_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<quint16>("expectedPort");

    QTest::newRow("host and port") << QStringLiteral("localhost:14445") << quint16(14445);
    QTest::newRow("address and port") << QStringLiteral("192.168.1.10:5790") << quint16(5790);
    QTest::newRow("no port") << QStringLiteral("localhost") << TCPServerConfiguration::kDefaultPort;
}

void TCPServerLinkTest::_testSetHostTakesPort()
{
    QFETCH(QString, host);
    QFETCH(quint16, expectedPort);

    TCPServerConfiguration config(QStringLiteral("SetHost"));
    config.setPort(1);
    config.setHost(host);
    QCOMPARE(config.port(), expectedPort);
}

void TCPServerLinkTest::_testSettingsRoundtrip()
{
    const QString root = QStringLiteral("TCPServerLinkTest");
    QSettings settings;
    const auto removeSettings = qScopeGuard([&settings, &root]() { settings.remove(root); });

    TCPServerConfiguration saved(QStringLiteral("Saved"));
    saved.setPort(5791);
    saved.saveSettings(settings, root);

    TCPServerConfiguration loaded(QStringLiteral("Loaded"));
    loaded.loadSettings(settings, root);
    QCOMPARE(loaded.port(), quint16(5791));
    QCOMPARE(loaded.type(), LinkConfiguration::TypeTcpServer);

    const std::unique_ptr<LinkConfiguration> duplicate(LinkConfiguration::duplicateSettings(&loaded));
    QVERIFY(duplicate);
    QCOMPARE(qobject_cast<TCPServerConfiguration*>(duplicate.get())->port(), quint16(5791));
}

void TCPServerLinkTest::_testExchangesBytesWithClient()
{
    quint16 port = 0;
    LinkInterface* const link = _createListeningLink(port);
    QVERIFY(link);
    QVERIFY2(!link->isConnected(), "Not connected as long as there is no client");

    QSignalSpy receivedSpy(link, &LinkInterface::bytesReceived);
    QSignalSpy sentSpy(link, &LinkInterface::bytesSent);

    // Nothing to send to yet: silently dropped
    link->writeBytesThreadSafe("early", 5);

    QTcpSocket client;
    client.connectToHost(QHostAddress::LocalHost, port);
    QVERIFY(client.waitForConnected(TestTimeout::mediumMs()));
    QTRY_VERIFY_WITH_TIMEOUT(link->isConnected(), TestTimeout::mediumMs());

    QCOMPARE(client.write("ping"), 4);
    QTRY_COMPARE_WITH_TIMEOUT(receivedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(receivedSpy.constFirst().at(1).toByteArray(), QByteArrayLiteral("ping"));

    link->writeBytesThreadSafe("pong", 4);
    QByteArray clientReceived;
    QTRY_COMPARE_WITH_TIMEOUT((clientReceived += client.readAll()), QByteArrayLiteral("pong"), TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(sentSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(sentSpy.constFirst().at(1).toByteArray(), QByteArrayLiteral("pong"));

    // Closing the link disconnects the client and frees the port
    link->disconnect();
    QTRY_COMPARE_WITH_TIMEOUT(client.state(), QAbstractSocket::UnconnectedState, TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(_config->link() == nullptr, TestTimeout::mediumMs());
    QTcpServer server;
    QVERIFY(
        QTest::qWaitFor([&server, port]() { return server.isListening() || server.listen(QHostAddress::Any, port); },
                        TestTimeout::mediumMs()));
}

void TCPServerLinkTest::_testNewClientReplacesCurrentOne()
{
    quint16 port = 0;
    LinkInterface* const link = _createListeningLink(port);
    QVERIFY(link);

    QTcpSocket firstClient;
    firstClient.connectToHost(QHostAddress::LocalHost, port);
    QVERIFY(firstClient.waitForConnected(TestTimeout::mediumMs()));
    QTRY_VERIFY_WITH_TIMEOUT(link->isConnected(), TestTimeout::mediumMs());

    QTcpSocket secondClient;
    secondClient.connectToHost(QHostAddress::LocalHost, port);
    QVERIFY(secondClient.waitForConnected(TestTimeout::mediumMs()));
    QTRY_COMPARE_WITH_TIMEOUT(firstClient.state(), QAbstractSocket::UnconnectedState, TestTimeout::mediumMs());

    link->writeBytesThreadSafe("data", 4);
    QByteArray secondClientReceived;
    QTRY_COMPARE_WITH_TIMEOUT((secondClientReceived += secondClient.readAll()), QByteArrayLiteral("data"),
                              TestTimeout::mediumMs());
    QVERIFY(firstClient.readAll().isEmpty());

    link->disconnect();
    QTRY_COMPARE_WITH_TIMEOUT(secondClient.state(), QAbstractSocket::UnconnectedState, TestTimeout::mediumMs());
}

void TCPServerLinkTest::_testKeepsListeningAfterClientLeft()
{
    quint16 port = 0;
    LinkInterface* const link = _createListeningLink(port);
    QVERIFY(link);

    // A client which closes the connection is reported like any other socket error
    expectLogMessage("Comms.TCPServerLink", QtWarningMsg, QRegularExpression(QStringLiteral("Socket error")));
    expectLogMessage("Comms.TCPServerLink", QtWarningMsg, QRegularExpression(QStringLiteral("Communication error")));
    expectAppMessage(QRegularExpression(QStringLiteral("TcpServerTest")));

    QTcpSocket firstClient;
    firstClient.connectToHost(QHostAddress::LocalHost, port);
    QVERIFY(firstClient.waitForConnected(TestTimeout::mediumMs()));
    QTRY_VERIFY_WITH_TIMEOUT(link->isConnected(), TestTimeout::mediumMs());
    firstClient.disconnectFromHost();
    QTRY_VERIFY_WITH_TIMEOUT(!link->isConnected(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    QVERIFY(linkManager()->containsLink(link));

    QTcpSocket secondClient;
    secondClient.connectToHost(QHostAddress::LocalHost, port);
    QVERIFY(secondClient.waitForConnected(TestTimeout::mediumMs()));
    QTRY_VERIFY_WITH_TIMEOUT(link->isConnected(), TestTimeout::mediumMs());

    link->disconnect();
    QTRY_COMPARE_WITH_TIMEOUT(secondClient.state(), QAbstractSocket::UnconnectedState, TestTimeout::mediumMs());
}

void TCPServerLinkTest::_testListenFailureIsReported()
{
    QTcpServer portOwner;
    QVERIFY(portOwner.listen(QHostAddress::Any));

    expectLogMessage("Comms.TCPServerLink", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to listen")));
    expectLogMessage("Comms.TCPServerLink", QtWarningMsg, QRegularExpression(QStringLiteral("Communication error")));
    expectAppMessage(QRegularExpression(QStringLiteral("Failed to listen on port")));

    TCPServerConfiguration* const tcpServerConfig = new TCPServerConfiguration(QStringLiteral("TcpServerTest"));
    tcpServerConfig->setDynamic(true);
    tcpServerConfig->setPort(portOwner.serverPort());
    _config = linkManager()->addConfiguration(tcpServerConfig);
    QVERIFY(linkManager()->createConnectedLink(_config));
    LinkInterface* const link = _config->link();
    QSignalSpy errorSpy(link, &LinkInterface::communicationError);
    QVERIFY(errorSpy.wait(TestTimeout::mediumMs()));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    // The link stays, so that LinkManager does not try again every second, and can still be closed
    QVERIFY(linkManager()->containsLink(link));
    link->disconnect();
    QTRY_VERIFY_WITH_TIMEOUT(_config->link() == nullptr, TestTimeout::mediumMs());
}

UT_REGISTER_TEST(TCPServerLinkTest, TestLabel::Integration, TestLabel::Comms)
