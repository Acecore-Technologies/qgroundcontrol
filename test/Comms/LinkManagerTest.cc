#include "LinkManagerTest.h"

#include "LinkManager.h"
#include "MAVLinkLib.h"
#include "MAVLinkProtocol.h"
#include "MavlinkSettings.h"
#include "MockLink.h"
#include "Fixtures/RAIIFixtures.h"
#include "SettingsManager.h"
#include "UDPLink.h"

#ifdef QGC_ZEROCONF_ENABLED
#include <qmdnsengine/service.h>
#endif

#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QUdpSocket>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

namespace {

/// Wire bytes of a MAVLink 2 message which does not make QGC create a vehicle.
QByteArray attitudeBytes(uint8_t systemId, uint8_t componentId, float roll)
{
    mavlink_status_t packStatus{};
    mavlink_message_t message{};
    (void) mavlink_msg_attitude_pack_status(systemId, componentId, &packStatus, &message, 0, roll, 0.f, 0.f, 0.f, 0.f, 0.f);

    uint8_t buffer[MAVLINK_MAX_PACKET_LEN]{};
    const int length = mavlink_msg_to_send_buffer(buffer, &message);
    return QByteArray(reinterpret_cast<char*>(buffer), length);
}

quint16 freeTcpPort()
{
    QTcpServer server;
    return server.listen(QHostAddress::LocalHost) ? server.serverPort() : 0;
}

quint16 freeUdpPort()
{
    QUdpSocket socket;
    return socket.bind(QHostAddress::LocalHost) ? socket.localPort() : 0;
}

} // namespace

void LinkManagerTest::cleanup()
{
    linkManager()->setMavlinkReceiveEnabled(true);
    linkManager()->_mavlinkReceiveGraceMsecs = LinkManager::_mavlinkReceiveGraceMsecsDefault;

    // Socket links close in their worker thread, and a UDP link can only be closed once it is bound:
    // keep asking until all of them are gone, so that none leaks into the next test.
    (void) QTest::qWaitFor([this]() {
        linkManager()->disconnectAll();
        return linkManager()->links().isEmpty();
    }, TestTimeout::mediumMs());

    CommsTest::cleanup();
}

SharedLinkConfigurationPtr LinkManagerTest::_addUdpLink(const QString &name, quint16 localPort)
{
    UDPConfiguration *const udpConfig = new UDPConfiguration(name);
    udpConfig->setDynamic(true);
    udpConfig->setLocalPort(localPort);

    SharedLinkConfigurationPtr config = linkManager()->addConfiguration(udpConfig);
    if (!linkManager()->createConnectedLink(config)) {
        return nullptr;
    }
    return config;
}

SharedLinkConfigurationPtr LinkManagerTest::_addMockConfig(const QString &name, bool dynamic, bool autoConnect)
{
    MockConfiguration *const mockConfig = new MockConfiguration(name);
    mockConfig->setDynamic(dynamic);
    mockConfig->setAutoConnect(autoConnect);

    SharedLinkConfigurationPtr config = linkManager()->addConfiguration(mockConfig);
    config->setAutoConnectStarted(true);
    if (!linkManager()->createConnectedLink(config)) {
        linkManager()->removeConfiguration(config.get());
        return nullptr;
    }
    return config;
}

void LinkManagerTest::_reconnect()
{
    linkManager()->_reconnectAutoConnectLinks();
}

void LinkManagerTest::_testReconnectsDroppedAutoConnectLink()
{
    SharedLinkConfigurationPtr config = _addMockConfig(QStringLiteral("ReconnectMock"), false /*dynamic*/, true /*autoConnect*/);
    QVERIFY(config);
    QVERIFY(config->link());

    config->link()->disconnect();
    QTRY_VERIFY_WITH_TIMEOUT(config->link() == nullptr, TestTimeout::mediumMs());

    _reconnect();
    QVERIFY(config->link());

    linkManager()->removeConfiguration(config.get());
}

void LinkManagerTest::_testSuppressedLinkNotReconnected()
{
    SharedLinkConfigurationPtr config = _addMockConfig(QStringLiteral("SuppressMock"), false /*dynamic*/, true /*autoConnect*/);
    QVERIFY(config);
    QVERIFY(config->link());

    // Manual disconnect sets suppressAutoReconnect so the timer leaves it alone.
    linkManager()->disconnectLink(config->link());
    QTRY_VERIFY_WITH_TIMEOUT(config->link() == nullptr, TestTimeout::mediumMs());
    QVERIFY(config->suppressAutoReconnect());

    _reconnect();
    QVERIFY(config->link() == nullptr);

    linkManager()->removeConfiguration(config.get());
}

void LinkManagerTest::_testDynamicLinkNotReconnected()
{
    SharedLinkConfigurationPtr config = _addMockConfig(QStringLiteral("DynamicMock"), true /*dynamic*/, true /*autoConnect*/);
    QVERIFY(config);
    QVERIFY(config->link());

    config->link()->disconnect();
    QTRY_VERIFY_WITH_TIMEOUT(config->link() == nullptr, TestTimeout::mediumMs());

    _reconnect();
    QVERIFY(config->link() == nullptr);

    linkManager()->removeConfiguration(config.get());
}

void LinkManagerTest::_testNonAutoConnectLinkNotReconnected()
{
    SharedLinkConfigurationPtr config = _addMockConfig(QStringLiteral("ManualMock"), false /*dynamic*/, false /*autoConnect*/);
    QVERIFY(config);
    QVERIFY(config->link());

    config->link()->disconnect();
    QTRY_VERIFY_WITH_TIMEOUT(config->link() == nullptr, TestTimeout::mediumMs());

    _reconnect();
    QVERIFY(config->link() == nullptr);

    linkManager()->removeConfiguration(config.get());
}

void LinkManagerTest::_testNeverStartedLinkNotConnected()
{
    MockConfiguration *const mockConfig = new MockConfiguration(QStringLiteral("NeverStartedMock"));
    mockConfig->setDynamic(false);
    mockConfig->setAutoConnect(true);
    SharedLinkConfigurationPtr config = linkManager()->addConfiguration(mockConfig);
    QVERIFY(!config->autoConnectStarted());
    QVERIFY(config->link() == nullptr);

    _reconnect();
    QVERIFY(config->link() == nullptr);

    linkManager()->removeConfiguration(config.get());
}

void LinkManagerTest::_testLinkActiveStableAcrossReconnect()
{
    SharedLinkConfigurationPtr config = _addMockConfig(QStringLiteral("ActiveMock"), false /*dynamic*/, true /*autoConnect*/);
    QVERIFY(config);
    QVERIFY(config->linkActive());

    config->link()->disconnect();
    QTRY_VERIFY_WITH_TIMEOUT(config->link() == nullptr, TestTimeout::mediumMs());
    QVERIFY(config->linkActive());

    linkManager()->disconnectLinkConfiguration(config.get());
    QVERIFY(!config->linkActive());
    _reconnect();
    QVERIFY(config->link() == nullptr);

    linkManager()->removeConfiguration(config.get());
}

void LinkManagerTest::_testLinkTypeStringsMapToLinkTypes()
{
    const QStringList typeStrings = linkManager()->linkTypeStrings();
    QVERIFY(!typeStrings.isEmpty());

    // Each entry maps to a distinct, valid type and back to itself
    QList<int> types;
    for (int i = 0; i < typeStrings.size(); i++) {
        const int type = linkManager()->linkTypeForIndex(i);
        QVERIFY2(type < LinkConfiguration::TypeLast, qPrintable(typeStrings.at(i)));
        QVERIFY2(!types.contains(type), qPrintable(typeStrings.at(i)));
        types.append(type);
        QCOMPARE(linkManager()->linkTypeIndex(type), i);
    }

    // The entries after the types which the user cannot create must not be shifted
    QCOMPARE(typeStrings.at(linkManager()->linkTypeIndex(LinkConfiguration::TypeTcp)), QStringLiteral("TCP"));
    QCOMPARE(typeStrings.at(linkManager()->linkTypeIndex(LinkConfiguration::TypeBluetooth)), QStringLiteral("Bluetooth"));
    QCOMPARE(typeStrings.at(linkManager()->linkTypeIndex(LinkConfiguration::TypeLogReplay)), QStringLiteral("Log Replay"));
#ifdef QGC_TCP_FORWARDING_LINK
    QCOMPARE(linkManager()->linkTypeIndex(LinkConfiguration::TypeTcpServer), -1);
#endif

    QCOMPARE(linkManager()->linkTypeForIndex(-1), static_cast<int>(LinkConfiguration::TypeLast));
    QCOMPARE(linkManager()->linkTypeForIndex(typeStrings.size()), static_cast<int>(LinkConfiguration::TypeLast));
}

void LinkManagerTest::_testMavlinkReceiveStopsAfterBackgroundGrace()
{
    SharedLinkConfigurationPtr config = _addUdpLink(QStringLiteral("ReceiveGraceUdp"));
    QVERIFY(config);
    LinkInterface *const link = config->link();
    QVERIFY(link);

    MAVLinkProtocol *const protocol = MAVLinkProtocol::instance();
    QSignalSpy messageSpy(protocol, &MAVLinkProtocol::messageReceived);
    QSignalSpy changedSpy(linkManager(), &LinkManager::mavlinkReceiveEnabledChanged);
    QVERIFY(linkManager()->mavlinkReceiveEnabled());

    // In the background, but still within the grace period
    linkManager()->_mavlinkReceiveGraceMsecs = TestTimeout::longMs();
    linkManager()->setMavlinkReceiveEnabled(false);
    QCOMPARE(changedSpy.count(), 1);
    QVERIFY(linkManager()->mavlinkReceiveEnabled());
    protocol->receiveBytes(link, attitudeBytes(1, MAV_COMP_ID_AUTOPILOT1, 0.1f));
    QCOMPARE(messageSpy.count(), 1);

    // The grace period is over: received data is dropped
    linkManager()->_mavlinkReceiveGraceMsecs = -1;
    QVERIFY(!linkManager()->mavlinkReceiveEnabled());
    protocol->receiveBytes(link, attitudeBytes(1, MAV_COMP_ID_AUTOPILOT1, 0.2f));
    QCOMPARE(messageSpy.count(), 1);

    // Back in the foreground
    linkManager()->setMavlinkReceiveEnabled(true);
    QCOMPARE(changedSpy.count(), 2);
    QVERIFY(linkManager()->mavlinkReceiveEnabled());
    protocol->receiveBytes(link, attitudeBytes(1, MAV_COMP_ID_AUTOPILOT1, 0.3f));
    QCOMPARE(messageSpy.count(), 2);
}

#ifdef QGC_ZEROCONF_ENABLED
void LinkManagerTest::_testZeroConfServiceAddsUdpLink()
{
    QMdnsEngine::Service service;
    service.setName("ZeroConfTestVehicle");
    service.setHostname("localhost.");
    service.setPort(14599);

    // Other services on the network are none of our business
    service.setType("_http._tcp.local.");
    linkManager()->_zeroConfServiceAdded(service);
    QCOMPARE(linkManager()->links().count(), 0);

    service.setType("_mavlink._udp.local.");
    linkManager()->_zeroConfServiceAdded(service);
    const QList<SharedLinkInterfacePtr> links = linkManager()->links();
    QCOMPARE(links.count(), 1);
    const UDPConfiguration *const udpConfig = qobject_cast<const UDPConfiguration*>(links.constFirst()->linkConfiguration().get());
    QVERIFY(udpConfig);
    QCOMPARE(udpConfig->name(), QStringLiteral("ZeroConf UDP"));
    QVERIFY(udpConfig->isDynamic());
    QVERIFY(udpConfig->isAutoConnect());
    QVERIFY(udpConfig->hostList().contains(QStringLiteral("127.0.0.1:14599")));

    // Discovery reports the service again on every pass: there is only ever one link for it
    linkManager()->_zeroConfServiceAdded(service);
    QCOMPARE(linkManager()->links().count(), 1);
}
#endif

#ifdef QGC_TCP_FORWARDING_LINK
void LinkManagerTest::_testMavlinkForwardingOverTcp()
{
    const quint16 forwardingPort = freeTcpPort();
    QVERIFY(forwardingPort != 0);

    // The host name setting asks for a restart whenever it changes, also when the fixture restores it
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Restart application for changes to take effect")));

    MavlinkSettings *const mavlinkSettings = SettingsManager::instance()->mavlinkSettings();
    TestFixtures::SettingsFixture settings;
    settings.setFactValue(mavlinkSettings->forwardMavlinkHostName(), QStringLiteral("localhost:%1").arg(forwardingPort));
    settings.setFactValue(mavlinkSettings->forwardMavlinkByTcp(), true);
    settings.setFactValue(mavlinkSettings->forwardMavlink(), true);

    linkManager()->_addMAVLinkForwardingLink();
    const SharedLinkInterfacePtr forwardingLink = linkManager()->mavlinkForwardingLink();
    QVERIFY(forwardingLink);
    QCOMPARE(forwardingLink->linkConfiguration()->type(), LinkConfiguration::TypeTcpServer);
    QVERIFY(forwardingLink->linkConfiguration()->isForwarding());
    QSignalSpy listeningSpy(forwardingLink.get(), &LinkInterface::connected);
    QVERIFY(listeningSpy.wait(TestTimeout::mediumMs()));

    // The link which stands for the vehicle, with a socket in the role of the autopilot
    const quint16 vehicleLinkPort = freeUdpPort();
    QVERIFY(vehicleLinkPort != 0);
    SharedLinkConfigurationPtr vehicleConfig = _addUdpLink(QStringLiteral("ForwardingVehicleUdp"), vehicleLinkPort);
    QVERIFY(vehicleConfig);
    const LinkInterface *const vehicleLink = vehicleConfig->link();
    QVERIFY(vehicleLink);
    QTRY_VERIFY_WITH_TIMEOUT(vehicleLink->isConnected(), TestTimeout::mediumMs());
    QUdpSocket autopilot;
    QVERIFY(autopilot.bind(QHostAddress::LocalHost));

    // The other ground station
    QTcpSocket groundStation;
    groundStation.connectToHost(QHostAddress::LocalHost, forwardingPort);
    QVERIFY(groundStation.waitForConnected(TestTimeout::mediumMs()));
    QTRY_VERIFY_WITH_TIMEOUT(forwardingLink->isConnected(), TestTimeout::mediumMs());

    QSignalSpy statusSpy(MAVLinkProtocol::instance(), &MAVLinkProtocol::mavlinkMessageStatus);

    // Vehicle -> other ground station. The UDP link also learns where the autopilot is from this.
    const QByteArray fromVehicle = attitudeBytes(1, MAV_COMP_ID_AUTOPILOT1, 0.5f);
    QCOMPARE(autopilot.writeDatagram(fromVehicle, QHostAddress::LocalHost, vehicleLinkPort), fromVehicle.size());
    QByteArray groundStationReceived;
    QTRY_VERIFY_WITH_TIMEOUT((groundStationReceived += groundStation.readAll()).contains(fromVehicle), TestTimeout::mediumMs());

    // Other ground station -> vehicle. Enough messages for a link statistics update, if they were counted.
    QList<QByteArray> fromGroundStation;
    for (int i = 0; i < 31; i++) {
        fromGroundStation.append(attitudeBytes(254, MAV_COMP_ID_MISSIONPLANNER, 0.01f * static_cast<float>(i)));
    }
    const QByteArray groundStationBytes = fromGroundStation.join();
    QCOMPARE(groundStation.write(groundStationBytes), groundStationBytes.size());
    QByteArray autopilotReceived;
    QTRY_VERIFY_WITH_TIMEOUT(([&]() {
        while (autopilot.hasPendingDatagrams()) {
            QByteArray datagram(autopilot.pendingDatagramSize(), Qt::Uninitialized);
            (void) autopilot.readDatagram(datagram.data(), datagram.size());
            autopilotReceived += datagram;
        }
        return autopilotReceived.contains(fromGroundStation.constLast());
    })(), TestTimeout::mediumMs());
    for (const QByteArray &message : std::as_const(fromGroundStation)) {
        QVERIFY(autopilotReceived.contains(message));
    }

    // What the other ground station sends stays out of the loss statistics of the vehicle
    QCOMPARE(statusSpy.count(), 0);

    // Closed from our side, a client which leaves on its own is reported as a link error
    forwardingLink->disconnect();
    QTRY_COMPARE_WITH_TIMEOUT(groundStation.state(), QAbstractSocket::UnconnectedState, TestTimeout::mediumMs());
}

void LinkManagerTest::_testMavlinkForwardingLinkFollowsSetting()
{
    const quint16 forwardingPort = freeTcpPort();
    QVERIFY(forwardingPort != 0);

    // The host name setting asks for a restart whenever it changes, also when the fixture restores it
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Restart application for changes to take effect")));

    MavlinkSettings *const mavlinkSettings = SettingsManager::instance()->mavlinkSettings();
    TestFixtures::SettingsFixture settings;
    settings.setFactValue(mavlinkSettings->forwardMavlinkHostName(), QStringLiteral("localhost:%1").arg(forwardingPort));
    settings.setFactValue(mavlinkSettings->forwardMavlinkByTcp(), true);
    settings.setFactValue(mavlinkSettings->forwardMavlink(), true);

    linkManager()->_addMAVLinkForwardingLink();
    const SharedLinkInterfacePtr tcpLink = linkManager()->mavlinkForwardingLink();
    QVERIFY(tcpLink);
    QCOMPARE(tcpLink->linkConfiguration()->type(), LinkConfiguration::TypeTcpServer);

    // A second pass does not add a second link
    linkManager()->_addMAVLinkForwardingLink();
    QCOMPARE(linkManager()->links().count(), 1);

    // Switching to UDP replaces the TCP server link
    mavlinkSettings->forwardMavlinkByTcp()->setRawValue(false);
    linkManager()->_addMAVLinkForwardingLink();
    const SharedLinkInterfacePtr udpLink = linkManager()->mavlinkForwardingLink();
    QVERIFY(udpLink);
    QCOMPARE(udpLink->linkConfiguration()->type(), LinkConfiguration::TypeUdp);
    QTRY_VERIFY_WITH_TIMEOUT(!linkManager()->containsLink(tcpLink.get()), TestTimeout::mediumMs());
    QCOMPARE(linkManager()->links().count(), 1);
}
#endif

UT_REGISTER_TEST(LinkManagerTest, TestLabel::Integration, TestLabel::Comms)
