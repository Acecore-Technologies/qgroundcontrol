#pragma once

#include "CommsTest.h"
#include "LinkConfiguration.h"

class LinkInterface;

/// Tests for TCPServerLink, the link on which QGC listens for a TCP client (MAVLink forwarding over TCP).
class TCPServerLinkTest : public CommsTest
{
    Q_OBJECT

protected slots:
    void cleanup() override;

private slots:
    void _testSetHostTakesPort_data();
    void _testSetHostTakesPort();
    void _testSettingsRoundtrip();
    void _testExchangesBytesWithClient();
    void _testNewClientReplacesCurrentOne();
    void _testKeepsListeningAfterClientLeft();
    void _testListenFailureIsReported();

private:
    /// Creates a TCP server link on a free port and waits until it listens.
    LinkInterface* _createListeningLink(quint16& port);

    SharedLinkConfigurationPtr _config;
};
