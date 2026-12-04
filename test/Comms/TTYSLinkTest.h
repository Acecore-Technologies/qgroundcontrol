#pragma once

#include "CommsTest.h"
#include "LinkConfiguration.h"

class LinkInterface;

/// Tests for TTYSLink, the POSIX serial link on a built-in UART. A pseudo terminal stands in for the UART.
class TTYSLinkTest : public CommsTest
{
    Q_OBJECT

protected slots:
    void init() override;
    void cleanup() override;

private slots:
    void _testSettingsRoundtrip();
    void _testExchangesBytesWithDevice();
    void _testOpenFailureClosesLink();

private:
    LinkInterface* _createLink(const QString& devFile);
    QByteArray _readFromDevice(qsizetype size);

    SharedLinkConfigurationPtr _config;
    int _deviceFd = -1;  ///< Master side of the pseudo terminal: what the UART is wired to
    QString _devFile;    ///< Slave side of the pseudo terminal: what the link opens
};
