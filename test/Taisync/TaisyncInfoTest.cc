#include "TaisyncInfoTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtNetwork/QUdpSocket>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "SettingsManager.h"
#include "TaisyncInfo.h"
#include "Vehicle.h"

UT_REGISTER_TEST(TaisyncInfoTest, TestLabel::Integration, TestLabel::Vehicle)

namespace {

// Not the port of the radio, so that a running QGroundControl does not get the test data
constexpr quint16 kTestPort = 56231;

// What the radio sends: all values are strings
const QByteArray kLinkData = QByteArrayLiteral(
    R"({"rssi1_a":"62","rssi2_a":"65","snr_a":"18","pass_a":"1200","failed_a":"3",)"
    R"("rssi1_g":"60","rssi2_g":" 70 ","snr_g":"20","pass_g":"1180","failed_g":"0",)"
    R"("distance":"1520","ethTx":"2048","freq_rx":"2450","ant_a":"1","ant_g":"2","mcs":"5","role":"0"})");

AppSettings* appSettings()
{
    return SettingsManager::instance()->appSettings();
}

}  // namespace

void TaisyncInfoTest::init()
{
    VehicleTestManualConnect::init();

    _savedLogSave = appSettings()->taisyncFlyDataSave()->rawValue().toBool();
    appSettings()->taisyncFlyDataSave()->setRawValue(false);
    QVERIFY(!appSettings()->linkLogSavePath().isEmpty());
    QVERIFY(QDir(appSettings()->linkLogSavePath()).removeRecursively());
}

void TaisyncInfoTest::cleanup()
{
    appSettings()->taisyncFlyDataSave()->setRawValue(_savedLogSave);
    appSettings()->setIsPilot(true);
    appSettings()->setShowExtra(false);

    VehicleTestManualConnect::cleanup();
}

QStringList TaisyncInfoTest::_linkLogs() const
{
    return QDir(appSettings()->linkLogSavePath()).entryList({QStringLiteral("*.txt")}, QDir::Files, QDir::Name);
}

void TaisyncInfoTest::_testDatagramUpdatesLinkData()
{
    TaisyncInfo info(kTestPort);
    QSignalSpy mcsSpy(&info, &TaisyncInfo::mcsChanged);

    QUdpSocket radio;
    QCOMPARE(radio.writeDatagram(kLinkData, QHostAddress::LocalHost, kTestPort), kLinkData.size());
    QVERIFY_SIGNAL_WAIT(mcsSpy, TestTimeout::mediumMs());

    QCOMPARE(info.airRSSI0(), QStringLiteral("62"));
    QCOMPARE(info.airRSSI1(), QStringLiteral("65"));
    QCOMPARE(info.airSNR(), QStringLiteral("18"));
    QCOMPARE(info.airLDPCPass(), QStringLiteral("1200"));
    QCOMPARE(info.airLDPCFailed(), QStringLiteral("3"));
    QCOMPARE(info.gndRSSI0(), QStringLiteral("60"));
    QCOMPARE(info.gndRSSI1(), QStringLiteral("70"));
    QCOMPARE(info.gndSNR(), QStringLiteral("20"));
    QCOMPARE(info.gndLDPCPass(), QStringLiteral("1180"));
    QCOMPARE(info.gndLDPCFailed(), QStringLiteral("0"));
    QCOMPARE(info.range(), QStringLiteral("1520"));
    QCOMPARE(info.dataRate(), QStringLiteral("2048"));
    QCOMPARE(info.currFreq(), QStringLiteral("2450"));
    QCOMPARE(info.ant(), QStringLiteral("1"));
    QCOMPARE(info.antGnd(), QStringLiteral("2"));
    QCOMPARE(info.mcs(), QStringLiteral("5"));

    // Values which are not strings are converted, values which are not sent are kept
    QVERIFY(info.receiveParse(QByteArrayLiteral(R"({"distance":1520.5,"mcs":6,"ant_a":true,"freq_rx":null})")));
    QCOMPARE(info.range(), QStringLiteral("1520.5"));
    QCOMPARE(info.mcs(), QStringLiteral("6"));
    QCOMPARE(info.ant(), QStringLiteral("true"));
    QCOMPARE(info.currFreq(), QStringLiteral("NULL"));
    QCOMPARE(info.gndSNR(), QStringLiteral("20"));
}

void TaisyncInfoTest::_testInvalidDocumentIgnored()
{
    TaisyncInfo info(kTestPort);
    QVERIFY(info.receiveParse(kLinkData));

    QSignalSpy mcsSpy(&info, &TaisyncInfo::mcsChanged);
    QVERIFY(!info.receiveParse(QByteArrayLiteral(R"({"mcs":"7")")));
    QCOMPARE(mcsSpy.count(), 0);
    QCOMPARE(info.mcs(), QStringLiteral("5"));
}

void TaisyncInfoTest::_testRole_data()
{
    QTest::addColumn<QByteArray>("linkData");
    QTest::addColumn<bool>("isPilot");

    QTest::newRow("observer") << QByteArrayLiteral(R"({"role":"1"})") << false;
    QTest::newRow("pilot") << QByteArrayLiteral(R"({"role":"0"})") << true;
    QTest::newRow("no role") << QByteArrayLiteral(R"({"mcs":"5"})") << true;
}

void TaisyncInfoTest::_testRole()
{
    QFETCH(QByteArray, linkData);
    QFETCH(bool, isPilot);

    // Start from the other role, so that every row has to change it
    appSettings()->setIsPilot(!isPilot);

    TaisyncInfo info(kTestPort);
    QVERIFY(info.receiveParse(linkData));
    QCOMPARE(appSettings()->isPilot(), isPilot);
}

void TaisyncInfoTest::_testNoiseFloorOnlyWithShowExtra()
{
    const QByteArray linkData =
        QByteArrayLiteral(R"({"freq_list":"2410,2420,,2430","noiseFloor_a":"-95,-96,-97,","noiseFloor_g":"-90,-91"})");

    TaisyncInfo info(kTestPort);
    QVERIFY(info.receiveParse(linkData));
    QVERIFY(info.noiseTitles().isEmpty());
    QVERIFY(info.noiseValuesA().isEmpty());
    QVERIFY(info.noiseValuesG().isEmpty());

    appSettings()->setShowExtra(true);
    QVERIFY(info.receiveParse(linkData));
    QCOMPARE(info.noiseTitles(),
             QVariantList({QStringLiteral("2410"), QStringLiteral("2420"), QStringLiteral("2430")}));
    QCOMPARE(info.noiseValuesA(), QVariantList({QStringLiteral("-95"), QStringLiteral("-96"), QStringLiteral("-97")}));
    QCOMPARE(info.noiseValuesG(), QVariantList({QStringLiteral("-90"), QStringLiteral("-91")}));

    // The values are those of the last document
    QVERIFY(info.receiveParse(QByteArrayLiteral(R"({"mcs":"5"})")));
    QVERIFY(info.noiseValuesA().isEmpty());
}

void TaisyncInfoTest::_testRssiPercent_data()
{
    QTest::addColumn<int>("rssi1");
    QTest::addColumn<int>("rssi2");
    QTest::addColumn<int>("percent");

    const int invalid = TaisyncInfo::kInvalidRssi;
    QTest::newRow("no value") << invalid << invalid << invalid;
    QTest::newRow("lower limit") << -100 << invalid << 0;
    QTest::newRow("below lower limit") << -120 << invalid << 0;
    QTest::newRow("middle") << -75 << invalid << 50;
    QTest::newRow("upper limit") << -50 << invalid << 100;
    QTest::newRow("above upper limit") << -30 << invalid << 100;
    QTest::newRow("without minus sign") << 75 << invalid << 50;
    QTest::newRow("second antenna only") << invalid << -60 << 80;
    QTest::newRow("better antenna") << -80 << -60 << 80;
}

void TaisyncInfoTest::_testRssiPercent()
{
    QFETCH(int, rssi1);
    QFETCH(int, rssi2);
    QFETCH(int, percent);

    QCOMPARE(TaisyncInfo::rssiPercent(rssi1, rssi2), percent);
}

void TaisyncInfoTest::_testGroundRssiDrivesRcRssi()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QVERIFY(_vehicle);
    Fact* const rcRSSI = _vehicle->rcRSSI();

    TaisyncInfo info(kTestPort);
    QVERIFY(info.receiveParse(QByteArrayLiteral(R"({"snr_g":"20","rssi1_g":"-75"})")));
    QCOMPARE(rcRSSI->rawValue().toInt(), 50);

    // RC_CHANNELS of the vehicle carries an RSSI as well, which must not replace the one of the radio
    QSignalSpy rcChannelsSpy(_vehicle, &Vehicle::rcChannelsRawChanged);
    mavlink_message_t rcChannels{};
    (void) mavlink_msg_rc_channels_pack_chan(static_cast<uint8_t>(_vehicle->id()), MAV_COMP_ID_AUTOPILOT1,
                                             _mockLink->mavlinkChannel(), &rcChannels,
                                             0,                                               // time_boot_ms
                                             8,                                               // chancount
                                             1500, 1500, 1500, 1500, 1500, 1500, 1500, 1500,  // channel 1-8
                                             UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX,
                                             UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX,
                                             30);  // rssi
    _mockLink->respondWithMavlinkMessage(rcChannels);
    QTRY_COMPARE_WITH_TIMEOUT(rcChannelsSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(rcRSSI->rawValue().toInt(), 50);

    // Without a usable link (SNR of 5 dB or less) there is no RC RSSI
    QVERIFY(info.receiveParse(QByteArrayLiteral(R"({"snr_g":"5","rssi1_g":"-75"})")));
    QCOMPARE(rcRSSI->rawValue().toInt(), TaisyncInfo::kInvalidRssi);
}

void TaisyncInfoTest::_testLinkLog()
{
    appSettings()->taisyncFlyDataSave()->setRawValue(true);

    TaisyncInfo info(kTestPort);
    QCOMPARE(_linkLogs().count(), 1);
    QVERIFY(info.receiveParse(kLinkData));

    // No longer logged once the setting is turned off
    appSettings()->taisyncFlyDataSave()->setRawValue(false);
    QVERIFY(info.receiveParse(QByteArrayLiteral(R"({"mcs":"7"})")));

    QFile log(QDir(appSettings()->linkLogSavePath()).filePath(_linkLogs().constFirst()));
    QVERIFY(log.open(QIODevice::ReadOnly | QIODevice::Text));
    const QList<QByteArray> lines = log.readAll().trimmed().split('\n');
    QCOMPARE(lines.count(), 2);
    QVERIFY2(lines.at(0).startsWith("time gndRssi0 "), lines.at(0).constData());
    // "hh:mm:ss <document>"
    QCOMPARE(lines.at(1).mid(9), kLinkData);
}

void TaisyncInfoTest::_testOldLinkLogsDeleted()
{
    const QDir logDir(appSettings()->linkLogSavePath());
    QVERIFY(logDir.mkpath(QStringLiteral(".")));
    for (int i = 1; i <= TaisyncInfo::kMaxLogFiles + 1; i++) {
        QFile oldLog(logDir.filePath(QStringLiteral("%1.txt").arg(i)));
        QVERIFY(oldLog.open(QIODevice::WriteOnly));
    }

    appSettings()->taisyncFlyDataSave()->setRawValue(true);
    TaisyncInfo info(kTestPort);

    // The oldest logs made room for the new one
    const QStringList logs = _linkLogs();
    QCOMPARE(logs.count(), TaisyncInfo::kMaxLogFiles);
    QVERIFY(!logs.contains(QStringLiteral("1.txt")));
    QVERIFY(!logs.contains(QStringLiteral("2.txt")));
    QVERIFY(logs.contains(QStringLiteral("3.txt")));
}
