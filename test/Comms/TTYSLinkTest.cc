#include "TTYSLinkTest.h"

#include <QtCore/QSettings>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

#include "LinkManager.h"
#include "TTYSLink.h"

void TTYSLinkTest::init()
{
    CommsTest::init();

    _deviceFd = ::posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    QVERIFY(_deviceFd >= 0);
    QCOMPARE(::grantpt(_deviceFd), 0);
    QCOMPARE(::unlockpt(_deviceFd), 0);
    _devFile = QString::fromLocal8Bit(::ptsname(_deviceFd));
    QVERIFY(!_devFile.isEmpty());
}

void TTYSLinkTest::cleanup()
{
    // The device closes in the worker thread of the link: wait for the link to be gone so that it does not leak into
    // the next test
    (void) QTest::qWaitFor(
        [this]() {
            linkManager()->disconnectAll();
            return linkManager()->links().isEmpty();
        },
        TestTimeout::mediumMs());
    _config.reset();

    if (_deviceFd >= 0) {
        (void) ::close(_deviceFd);
        _deviceFd = -1;
    }

    CommsTest::cleanup();
}

LinkInterface* TTYSLinkTest::_createLink(const QString& devFile)
{
    TTYSConfiguration* const ttysConfig = new TTYSConfiguration(QStringLiteral("TtysTest"));
    ttysConfig->setDynamic(true);
    ttysConfig->setDevFile(devFile);
    ttysConfig->setBaudRate(QStringLiteral("115200"));

    _config = linkManager()->addConfiguration(ttysConfig);
    if (!linkManager()->createConnectedLink(_config)) {
        return nullptr;
    }

    return _config->link();
}

QByteArray TTYSLinkTest::_readFromDevice(qsizetype size)
{
    QByteArray data;
    (void) QTest::qWaitFor(
        [this, &data, size]() {
            char buffer[256];
            const ssize_t bytesRead = ::read(_deviceFd, buffer, sizeof(buffer));
            if (bytesRead > 0) {
                (void) data.append(buffer, bytesRead);
            }
            return data.size() >= size;
        },
        TestTimeout::mediumMs());
    return data;
}

void TTYSLinkTest::_testSettingsRoundtrip()
{
    const QString root = QStringLiteral("TTYSLinkTest");
    QSettings settings;
    const auto removeSettings = qScopeGuard([&settings, &root]() { settings.remove(root); });

    TTYSConfiguration saved(QStringLiteral("Saved"));
    saved.setDevFile(QStringLiteral(" /dev/ttyHS1 "));
    saved.setBaudRate(QStringLiteral("57600"));
    saved.saveSettings(settings, root);

    // The keys which the links saved by earlier versions use
    QCOMPARE(settings.value(root + QStringLiteral("/TTYSFile")).toString(), QStringLiteral("/dev/ttyHS1"));
    QCOMPARE(settings.value(root + QStringLiteral("/baudRate")).toString(), QStringLiteral("57600"));

    TTYSConfiguration loaded(QStringLiteral("Loaded"));
    loaded.loadSettings(settings, root);
    QCOMPARE(loaded.devFile(), QStringLiteral("/dev/ttyHS1"));
    QCOMPARE(loaded.baudRate(), QStringLiteral("57600"));
    QCOMPARE(loaded.type(), LinkConfiguration::TypeTtys);

    const std::unique_ptr<LinkConfiguration> duplicate(LinkConfiguration::duplicateSettings(&loaded));
    QVERIFY(duplicate);
    QCOMPARE(qobject_cast<TTYSConfiguration*>(duplicate.get())->devFile(), QStringLiteral("/dev/ttyHS1"));
    QCOMPARE(qobject_cast<TTYSConfiguration*>(duplicate.get())->baudRate(), QStringLiteral("57600"));
}

void TTYSLinkTest::_testExchangesBytesWithDevice()
{
    LinkInterface* const link = _createLink(_devFile);
    QVERIFY(link);
    QSignalSpy receivedSpy(link, &LinkInterface::bytesReceived);
    QSignalSpy sentSpy(link, &LinkInterface::bytesSent);
    QTRY_VERIFY_WITH_TIMEOUT(link->isConnected(), TestTimeout::mediumMs());

    // Device -> link. Binary data with the bytes a terminal in cooked mode would alter or act on.
    const QByteArray fromDevice = QByteArrayLiteral("\xFD\x09\x00\x00\r\n\x03\x11\x13\x7F\x00\xFF");
    QCOMPARE(::write(_deviceFd, fromDevice.constData(), static_cast<size_t>(fromDevice.size())), fromDevice.size());
    QByteArray received;
    QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                                 while (!receivedSpy.isEmpty()) {
                                     received += receivedSpy.takeFirst().at(1).toByteArray();
                                 }
                                 return received.size() >= fromDevice.size();
                             })(),
                             TestTimeout::mediumMs());
    QCOMPARE(received, fromDevice);

    // Link -> device
    const QByteArray toDevice = QByteArrayLiteral("\xFD\x02\r\n\x00\x80\xFE");
    link->writeBytesThreadSafe(toDevice.constData(), static_cast<int>(toDevice.size()));
    QCOMPARE(_readFromDevice(toDevice.size()), toDevice);
    QTRY_COMPARE_WITH_TIMEOUT(sentSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(sentSpy.constFirst().at(1).toByteArray(), toDevice);

    link->disconnect();
    QTRY_VERIFY_WITH_TIMEOUT(_config->link() == nullptr, TestTimeout::mediumMs());
}

void TTYSLinkTest::_testOpenFailureClosesLink()
{
    expectLogMessage("Comms.TTYSLink", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to open")));
    expectLogMessage("Comms.TTYSLink", QtWarningMsg, QRegularExpression(QStringLiteral("Communication error")));
    expectAppMessage(QRegularExpression(QStringLiteral("Connection Failed")));

    QVERIFY(_createLink(QStringLiteral("/dev/qgc-no-such-tty")));
    QTRY_VERIFY_WITH_TIMEOUT(_config->link() == nullptr, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

UT_REGISTER_TEST(TTYSLinkTest, TestLabel::Integration, TestLabel::Comms)
