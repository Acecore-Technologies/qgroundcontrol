#include "GStreamerTest.h"

#ifdef QGC_GST_STREAMING

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtNetwork/QNetworkDatagram>
#include <QtNetwork/QUdpSocket>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>
#include <atomic>
#include <gst/gst.h>

#include "GStreamerHelpers.h"
#include "GstVideoReceiver.h"

namespace {

// Binds @p socket to a free loopback port of the range reserved for these tests. Returns 0 if there is none.
quint16 bindFreeUdpPort(QUdpSocket& socket)
{
    for (quint16 port = 56100; port < 56200; ++port) {
        if (socket.bind(QHostAddress::LocalHost, port, QAbstractSocket::DontShareAddress)) {
            return port;
        }
    }
    return 0;
}

GstPadProbeReturn countDecodedFrameProbe([[maybe_unused]] GstPad* pad, [[maybe_unused]] GstPadProbeInfo* info,
                                         gpointer userData)
{
    static_cast<std::atomic<int>*>(userData)->fetch_add(1, std::memory_order_relaxed);
    return GST_PAD_PROBE_OK;
}

}  // namespace

void GStreamerTest::_testForwardHostParsing_data()
{
    QTest::addColumn<QString>("forwardHost");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<QString>("host");
    QTest::addColumn<int>("port");

    QTest::newRow("host and port") << QStringLiteral("192.168.144.60:5600") << true << QStringLiteral("192.168.144.60")
                                   << 5600;
    QTest::newRow("default port") << QStringLiteral("192.168.144.60") << true << QStringLiteral("192.168.144.60")
                                  << 8000;
    QTest::newRow("surrounding blanks") << QStringLiteral(" 10.0.0.2:5600 ") << true << QStringLiteral("10.0.0.2")
                                        << 5600;
    QTest::newRow("ipv6") << QStringLiteral("[fe80::1]:5600") << true << QStringLiteral("fe80::1") << 5600;
    QTest::newRow("udp scheme") << QStringLiteral("udp://10.0.0.2:5600") << true << QStringLiteral("10.0.0.2") << 5600;
    QTest::newRow("empty") << QString() << false << QString() << 0;
    QTest::newRow("port zero") << QStringLiteral("10.0.0.2:0") << false << QString() << 0;
    QTest::newRow("port out of range") << QStringLiteral("10.0.0.2:70000") << false << QString() << 0;
    QTest::newRow("port not a number") << QStringLiteral("10.0.0.2:video") << false << QString() << 0;
}

void GStreamerTest::_testForwardHostParsing()
{
    QFETCH(QString, forwardHost);
    QFETCH(bool, valid);
    QFETCH(QString, host);
    QFETCH(int, port);

    QString parsedHost;
    int parsedPort = 0;
    QCOMPARE(GstVideoReceiver::_parseForwardHost(forwardHost, parsedHost, parsedPort), valid);
    if (valid) {
        QCOMPARE(parsedHost, host);
        QCOMPARE(parsedPort, port);
    }
}

void GStreamerTest::_testForwardSinkPayloader_data()
{
    QTest::addColumn<QString>("capsString");
    QTest::addColumn<QString>("payloaderFactory");

    QTest::newRow("h264 byte-stream") << QStringLiteral("video/x-h264,stream-format=byte-stream,alignment=au")
                                      << QStringLiteral("rtph264pay");
    QTest::newRow("h264 avc") << QStringLiteral("video/x-h264,stream-format=avc,alignment=au")
                              << QStringLiteral("rtph264pay");
    QTest::newRow("h265 byte-stream") << QStringLiteral("video/x-h265,stream-format=byte-stream,alignment=au")
                                      << QStringLiteral("rtph265pay");
    QTest::newRow("not forwardable") << QStringLiteral("video/mpeg,mpegversion=4") << QString();
}

void GStreamerTest::_testForwardSinkPayloader()
{
    QFETCH(QString, capsString);
    QFETCH(QString, payloaderFactory);

    for (const char* factoryName : {"capsfilter", "rtph264pay", "rtph265pay", "udpsink"}) {
        GstElementFactory* factory = gst_element_factory_find(factoryName);
        if (!factory) {
            QSKIP(qPrintable(
                QStringLiteral("Required GStreamer factory is unavailable: %1").arg(QString::fromLatin1(factoryName))));
        }
        gst_object_unref(factory);
    }

    GstCaps* inputCaps = gst_caps_from_string(capsString.toUtf8().constData());
    QVERIFY(inputCaps);
    GstElement* source = nullptr;
    GstElement* sink = nullptr;
    GstElement* payloader = nullptr;
    bool linked = false;
    const auto cleanup = qScopeGuard([&]() {
        if (linked) {
            gst_element_unlink(source, sink);
        }
        gst_clear_object(&payloader);
        gst_clear_object(&sink);
        gst_clear_object(&source);
        gst_clear_caps(&inputCaps);
    });

    if (payloaderFactory.isEmpty()) {
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                         QRegularExpression(QStringLiteral("Only H.264 and H.265 streams can be forwarded")));
        sink = GstVideoReceiver::_makeForwardSink(QStringLiteral("127.0.0.1"), 56100, inputCaps);
        verifyExpectedLogMessage();
        QVERIFY(!sink);
        return;
    }

    sink = GstVideoReceiver::_makeForwardSink(QStringLiteral("127.0.0.1"), 56100, inputCaps);
    QVERIFY(sink);
    (void) gst_object_ref_sink(sink);

    payloader = gst_bin_get_by_name(GST_BIN(sink), "forwardpay");
    QVERIFY(payloader);
    QCOMPARE(QString::fromUtf8(GST_OBJECT_NAME(gst_element_get_factory(payloader))), payloaderFactory);

    // The branch has to accept the elementary stream exactly as the source bin delivers it.
    source = gst_element_factory_make("capsfilter", nullptr);
    QVERIFY(source);
    (void) gst_object_ref_sink(source);
    g_object_set(source, "caps", inputCaps, nullptr);
    linked = gst_element_link(source, sink);
    QVERIFY2(linked, qPrintable(QStringLiteral("Forward sink rejected %1").arg(capsString)));
}

// The whole Acecore receive path on a live stream: the stream is forwarded as RTP to a second
// host, and pausing the decoder (application in the background) stops decoding without the
// watchdog restarting the stream and without interrupting the forwarding.
void GStreamerTest::_testReceiverForwardsWhileDecodingIsPaused()
{
    for (const char* factoryName : {"videotestsrc", "x264enc", "rtph264pay", "udpsink", "udpsrc", "rtph264depay",
                                    "h264parse", "avdec_h264", "decodebin3", "fakesink"}) {
        GstElementFactory* factory = gst_element_factory_find(factoryName);
        if (!factory) {
            QSKIP(qPrintable(
                QStringLiteral("Required GStreamer factory is unavailable: %1").arg(QString::fromLatin1(factoryName))));
        }
        gst_object_unref(factory);
    }

    // Hardware decoders may be registered without a usable device; the software decoder always works.
    GStreamer::setCodecPriorities(GStreamer::ForceVideoDecoderSoftware);

    // What the live pipeline warns about depends on the decoders and drivers of the machine.
    ignoreLogMessage("Video.GStreamer.GStreamerLogging", QtWarningMsg, QRegularExpression(QStringLiteral(".*")));
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("GStreamer warning")));

    QUdpSocket forwardTarget;
    const quint16 forwardPort = bindFreeUdpPort(forwardTarget);
    QVERIFY2(forwardPort != 0, "No free UDP port for the forward target");
    quint16 streamPort = 0;
    {
        QUdpSocket probe;
        streamPort = bindFreeUdpPort(probe);
    }
    QVERIFY2(streamPort != 0, "No free UDP port for the video stream");

    int forwardedPackets = 0;
    int malformedPackets = 0;
    (void) connect(&forwardTarget, &QUdpSocket::readyRead, this, [&]() {
        while (forwardTarget.hasPendingDatagrams()) {
            const QByteArray packet = forwardTarget.receiveDatagram().data();
            // RTP version 2 with the dynamic payload type of the payloader
            const bool isRtp = (packet.size() >= 12) && ((static_cast<quint8>(packet.at(0)) >> 6) == 2) &&
                               ((static_cast<quint8>(packet.at(1)) & 0x7f) == 96);
            ++forwardedPackets;
            if (!isRtp) {
                ++malformedPackets;
            }
        }
    });

    const QByteArray senderDescription =
        QStringLiteral(
            "videotestsrc is-live=true ! video/x-raw,width=160,height=120,framerate=30/1 ! "
            "x264enc tune=zerolatency key-int-max=15 ! rtph264pay config-interval=1 pt=96 ! "
            "udpsink host=127.0.0.1 port=%1")
            .arg(streamPort)
            .toUtf8();
    GError* senderError = nullptr;
    GstElement* sender = gst_parse_launch(senderDescription.constData(), &senderError);
    const QString senderFailure = senderError ? QString::fromUtf8(senderError->message) : QString();
    g_clear_error(&senderError);
    QVERIFY2(sender && senderFailure.isEmpty(), qPrintable(senderFailure));
    const auto senderCleanup = qScopeGuard([&] {
        (void) gst_element_set_state(sender, GST_STATE_NULL);
        gst_object_unref(sender);
    });
    QVERIFY(gst_element_set_state(sender, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);

    GstElement* videoSink = gst_element_factory_make("fakesink", nullptr);
    QVERIFY(videoSink);
    (void) gst_object_ref_sink(videoSink);
    std::atomic<int> decodedFrames{0};
    GstPad* videoSinkPad = gst_element_get_static_pad(videoSink, "sink");
    QVERIFY(videoSinkPad);
    const gulong frameProbe =
        gst_pad_add_probe(videoSinkPad, GST_PAD_PROBE_TYPE_BUFFER, countDecodedFrameProbe, &decodedFrames, nullptr);
    const auto videoSinkCleanup = qScopeGuard([&] {
        gst_pad_remove_probe(videoSinkPad, frameProbe);
        gst_object_unref(videoSinkPad);
        gst_object_unref(videoSink);
    });

    QQuickItem widget;
    GstVideoReceiver receiver;
    receiver.setWidget(&widget);
    receiver.setLowLatency(true);
    receiver.setUri(QStringLiteral("udp://127.0.0.1:%1").arg(streamPort));
    receiver.setForwardHost(QStringLiteral("127.0.0.1:%1").arg(forwardPort));

    QSignalSpy startSpy(&receiver, &VideoReceiver::onStartComplete);
    QSignalSpy stopSpy(&receiver, &VideoReceiver::onStopComplete);
    QSignalSpy watchdogSpy(&receiver, &VideoReceiver::timeout);

    constexpr uint32_t watchdogTimeoutSecs = 1;
    receiver.start(watchdogTimeoutSecs);
    QVERIFY_SIGNAL_WAIT(startSpy, TestTimeout::mediumMs());
    QCOMPARE(startSpy.first().first().toInt(), static_cast<int>(VideoReceiver::STATUS_OK));

    receiver.startDecoding(videoSink);
    QVERIFY_TRUE_WAIT(decodedFrames.load() > 0, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(forwardedPackets > 0, TestTimeout::mediumMs());

    receiver.pauseDecoding();
    QVERIFY_TRUE_WAIT(receiver._decodingPaused.load(), TestTimeout::shortMs());
    const int framesAtPause = decodedFrames.load();
    const int packetsAtPause = forwardedPackets;

    // Unpaused, the decoder watchdog restarts the stream after 2 x timeout without a decoded frame.
    QVERIFY_NO_SIGNAL_WAIT(watchdogSpy, 4500);
    // A few frames may still have been on their way through the decoder when the valve closed.
    QVERIFY2((decodedFrames.load() - framesAtPause) < 15, "Decoding went on while paused");
    QVERIFY2(forwardedPackets > packetsAtPause, "Forwarding stopped while decoding was paused");

    const int framesAtResume = decodedFrames.load();
    receiver.resumeDecoding();
    QVERIFY_TRUE_WAIT(decodedFrames.load() > (framesAtResume + 15), TestTimeout::mediumMs());

    QCOMPARE(malformedPackets, 0);
    QCOMPARE(watchdogSpy.count(), 0);

    receiver.stop();
    QVERIFY_SIGNAL_WAIT(stopSpy, TestTimeout::mediumMs());
}

#endif
