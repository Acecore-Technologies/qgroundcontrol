#pragma once

#include "CommsTest.h"
#include "LinkConfiguration.h"

/// Tests for LinkManager::_reconnectAutoConnectLinks() — the auto-connect link
/// re-establishment driven off the auto-connect timer (PR #14547) — for MAVLink
/// forwarding, for the link type list of the link editor and for the suspension
/// of MAVLink reception while the application is in the background.
class LinkManagerTest : public CommsTest
{
    Q_OBJECT

protected slots:
    void cleanup() override;

private slots:
    void _testReconnectsDroppedAutoConnectLink();
    void _testSuppressedLinkNotReconnected();
    void _testDynamicLinkNotReconnected();
    void _testNonAutoConnectLinkNotReconnected();
    void _testNeverStartedLinkNotConnected();
    void _testLinkActiveStableAcrossReconnect();
    void _testLinkTypeStringsMapToLinkTypes();
    void _testMavlinkReceiveStopsAfterBackgroundGrace();
#ifdef QGC_ZEROCONF_ENABLED
    void _testZeroConfServiceAddsUdpLink();
#endif
#ifdef QGC_TCP_FORWARDING_LINK
    void _testMavlinkForwardingOverTcp();
    void _testMavlinkForwardingLinkFollowsSetting();
#endif

private:
    SharedLinkConfigurationPtr _addMockConfig(const QString &name, bool dynamic, bool autoConnect);
    SharedLinkConfigurationPtr _addUdpLink(const QString &name, quint16 localPort = 0);
    void _reconnect();
};
