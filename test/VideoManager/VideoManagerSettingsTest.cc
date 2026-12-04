#include "VideoManagerSettingsTest.h"

#include "Fixtures/RAIIFixtures.h"
#include "SettingsManager.h"
#include "VideoManager.h"
#include "VideoReceiver.h"
#include "VideoSettings.h"

namespace {

class StubVideoReceiver : public VideoReceiver
{
public:
    void start(uint32_t /*timeout*/) override {}

    void stop() override {}

    void startDecoding(VideoSinkHandle /*sink*/) override {}

    void stopDecoding() override {}

    void startRecording(const QString& /*videoFile*/, FILE_FORMAT /*format*/) override {}

    void stopRecording() override {}

    void takeScreenshot(const QString& /*imageFile*/) override {}
};

}  // namespace

void VideoManagerSettingsTest::_testUdpUrlWithPortOnly_data()
{
    QTest::addColumn<QString>("videoSource");
    QTest::addColumn<QString>("udpUrl");
    QTest::addColumn<QString>("expectedUri");

    const QString h264 = QString::fromLatin1(VideoSettings::videoSourceUDPH264);
    const QString h265 = QString::fromLatin1(VideoSettings::videoSourceUDPH265);

    QTest::newRow("h264 port only") << h264 << QStringLiteral("5600") << QStringLiteral("udp://0.0.0.0:5600");
    QTest::newRow("h265 port only") << h265 << QStringLiteral("5601") << QStringLiteral("udp265://0.0.0.0:5601");
    QTest::newRow("address and port") << h264 << QStringLiteral("239.1.2.3:5600")
                                      << QStringLiteral("udp://239.1.2.3:5600");
}

void VideoManagerSettingsTest::_testUdpUrlWithPortOnly()
{
    QFETCH(QString, videoSource);
    QFETCH(QString, udpUrl);
    QFETCH(QString, expectedUri);

    VideoSettings* videoSettings = SettingsManager::instance()->videoSettings();
    TestFixtures::SettingsFixture settings;
    settings.setFactValue(videoSettings->videoSource(), videoSource);
    settings.setFactValue(videoSettings->udpUrl(), udpUrl);

    VideoManager videoManager;
    StubVideoReceiver receiver;

    QVERIFY(videoManager._updateSettings(&receiver));
    QCOMPARE(receiver.uri(), expectedUri);
}

void VideoManagerSettingsTest::_testMultiVideoSelectsLink_data()
{
    QTest::addColumn<QString>("videoSource");
    QTest::addColumn<int>("multiVideoIndex");
    QTest::addColumn<QString>("expectedUdpUrl");
    QTest::addColumn<QString>("expectedRtspUrl");

    const QString udpUrl = QStringLiteral("0.0.0.0:5600");
    const QString udpUrl1 = QStringLiteral("0.0.0.0:5601");
    const QString udpUrl2 = QStringLiteral("0.0.0.0:5602");
    const QString rtspUrl = QStringLiteral("rtsp://10.0.0.1/main");
    const QString rtspUrl1 = QStringLiteral("rtsp://10.0.0.1/first");
    const QString rtspUrl2 = QStringLiteral("rtsp://10.0.0.1/second");

    QTest::newRow("udp h264 link 1") << QString::fromLatin1(VideoSettings::videoSourceUDPH264) << 1 << udpUrl1
                                     << rtspUrl;
    QTest::newRow("udp h265 link 2") << QString::fromLatin1(VideoSettings::videoSourceUDPH265) << 2 << udpUrl2
                                     << rtspUrl;
    QTest::newRow("rtsp link 2") << QString::fromLatin1(VideoSettings::videoSourceRTSP) << 2 << udpUrl << rtspUrl2;
    QTest::newRow("tcp has no links") << QString::fromLatin1(VideoSettings::videoSourceTCP) << 2 << udpUrl << rtspUrl;
}

void VideoManagerSettingsTest::_testMultiVideoSelectsLink()
{
    QFETCH(QString, videoSource);
    QFETCH(int, multiVideoIndex);
    QFETCH(QString, expectedUdpUrl);
    QFETCH(QString, expectedRtspUrl);

    VideoSettings* videoSettings = SettingsManager::instance()->videoSettings();
    TestFixtures::SettingsFixture settings;
    settings.setFactValue(videoSettings->videoSource(), videoSource);
    settings.setFactValue(videoSettings->udpUrl(), QStringLiteral("0.0.0.0:5600"));
    settings.setFactValue(videoSettings->udpUrl1(), QStringLiteral("0.0.0.0:5601"));
    settings.setFactValue(videoSettings->udpUrl2(), QStringLiteral("0.0.0.0:5602"));
    settings.setFactValue(videoSettings->rtspUrl(), QStringLiteral("rtsp://10.0.0.1/main"));
    settings.setFactValue(videoSettings->rtspUrl1(), QStringLiteral("rtsp://10.0.0.1/first"));
    settings.setFactValue(videoSettings->rtspUrl2(), QStringLiteral("rtsp://10.0.0.1/second"));
    settings.setFactValue(videoSettings->multiVideoIndex(), multiVideoIndex);

    VideoManager videoManager;
    videoManager._applyMultiVideoUrl();

    QCOMPARE(videoSettings->udpUrl()->rawValue().toString(), expectedUdpUrl);
    QCOMPARE(videoSettings->rtspUrl()->rawValue().toString(), expectedRtspUrl);
}

void VideoManagerSettingsTest::_testEmptyUriIsStoredOnce()
{
    VideoManager videoManager;
    StubVideoReceiver receiver;
    QVERIFY(receiver.uri().isNull());

    // An empty uri compares equal to the initial null one. If the receiver did not store it, every
    // further update would report a change again, which restarts the video in an endless loop.
    QVERIFY(videoManager._updateVideoUri(&receiver, QStringLiteral("")));
    QVERIFY(!videoManager._updateVideoUri(&receiver, QStringLiteral("")));
}

UT_REGISTER_TEST(VideoManagerSettingsTest, TestLabel::Unit)
