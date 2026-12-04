#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/QtQmlIntegration>
#include <cstdint>

Q_DECLARE_LOGGING_CATEGORY(TaisyncInfoLog)

class QJsonObject;
class QUdpSocket;

/// Link data of the Taisync radio built into the remote controller.
///
/// The radio sends JSON documents as UDP datagrams to port 16789. Every value of the flat JSON object is
/// exposed as a string, whatever its JSON type. Besides the displayed values a datagram also drives:
/// - the RC RSSI of the active vehicle, computed from the ground side RSSI while the ground SNR is above 5 dB
/// - the pilot/observer role of this ground station (AppSettings::isPilot)
/// - the link log in AppSettings::linkLogSavePath(), while AppSettings::taisyncFlyDataSave is on
class TaisyncInfo : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString airRSSI0 READ airRSSI0 NOTIFY airRSSI0Changed)
    Q_PROPERTY(QString airRSSI1 READ airRSSI1 NOTIFY airRSSI1Changed)
    Q_PROPERTY(QString airSNR READ airSNR NOTIFY airSNRChanged)
    Q_PROPERTY(QString airLDPCPass READ airLDPCPass NOTIFY airLDPCPassChanged)
    Q_PROPERTY(QString airLDPCFailed READ airLDPCFailed NOTIFY airLDPCFailedChanged)
    Q_PROPERTY(QString gndRSSI0 READ gndRSSI0 NOTIFY gndRSSI0Changed)
    Q_PROPERTY(QString gndRSSI1 READ gndRSSI1 NOTIFY gndRSSI1Changed)
    Q_PROPERTY(QString gndSNR READ gndSNR NOTIFY gndSNRChanged)
    Q_PROPERTY(QString gndLDPCPass READ gndLDPCPass NOTIFY gndLDPCPassChanged)
    Q_PROPERTY(QString gndLDPCFailed READ gndLDPCFailed NOTIFY gndLDPCFailedChanged)
    Q_PROPERTY(QString range READ range NOTIFY rangeChanged)
    Q_PROPERTY(QString dataRate READ dataRate NOTIFY dataRateChanged)
    Q_PROPERTY(QString currFreq READ currFreq NOTIFY currFreqChanged)
    Q_PROPERTY(QString ant READ ant NOTIFY antChanged)
    Q_PROPERTY(QString antGnd READ antGnd NOTIFY antGndChanged)
    Q_PROPERTY(QString mcs READ mcs NOTIFY mcsChanged)
    Q_PROPERTY(QVariantList noiseTitles READ noiseTitles NOTIFY noiseChanged)
    Q_PROPERTY(QVariantList noiseValuesA READ noiseValuesA NOTIFY noiseChanged)
    Q_PROPERTY(QVariantList noiseValuesG READ noiseValuesG NOTIFY noiseChanged)

public:
    /// Port the radio sends its link data to
    static constexpr quint16 kLinkDataPort = 16789;

    /// At most this many link logs are kept, the oldest ones are deleted when a new one is started
    static constexpr int kMaxLogFiles = 30;

    explicit TaisyncInfo(QObject* parent = nullptr);
    /// Listens on another port than kLinkDataPort, for unit tests
    explicit TaisyncInfo(quint16 port, QObject* parent = nullptr);
    ~TaisyncInfo() override;

    /// Parses one JSON document of link data.
    ///     @return false: data is not a complete JSON document, nothing was changed
    bool receiveParse(const QByteArray& data);

    /// RC RSSI in percent for the ground side RSSI values of both antennas, -100 dBm or less is 0%, -50 dBm
    /// or more is 100%. The radio reports the values with or without the minus sign.
    ///     @param rssi1,rssi2 kInvalidRssi if not available
    ///     @return kInvalidRssi if neither value is available
    static int rssiPercent(int rssi1, int rssi2);
    static constexpr int kInvalidRssi = UINT8_MAX;

    QString airRSSI0() const { return _airRSSI0; }

    QString airRSSI1() const { return _airRSSI1; }

    QString airSNR() const { return _airSNR; }

    QString airLDPCPass() const { return _airLDPCPass; }

    QString airLDPCFailed() const { return _airLDPCFailed; }

    QString gndRSSI0() const { return _gndRSSI0; }

    QString gndRSSI1() const { return _gndRSSI1; }

    QString gndSNR() const { return _gndSNR; }

    QString gndLDPCPass() const { return _gndLDPCPass; }

    QString gndLDPCFailed() const { return _gndLDPCFailed; }

    QString range() const { return _range; }

    QString dataRate() const { return _dataRate; }

    QString currFreq() const { return _currFreq; }

    QString ant() const { return _ant; }

    QString antGnd() const { return _antGnd; }

    QString mcs() const { return _mcs; }

    QVariantList noiseTitles() const { return _noiseTitles; }

    QVariantList noiseValuesA() const { return _noiseValuesA; }

    QVariantList noiseValuesG() const { return _noiseValuesG; }

signals:
    void airRSSI0Changed();
    void airRSSI1Changed();
    void airSNRChanged();
    void airLDPCPassChanged();
    void airLDPCFailedChanged();
    void gndRSSI0Changed();
    void gndRSSI1Changed();
    void gndSNRChanged();
    void gndLDPCPassChanged();
    void gndLDPCFailedChanged();
    void rangeChanged();
    void dataRateChanged();
    void currFreqChanged();
    void antChanged();
    void antGndChanged();
    void mcsChanged();
    void noiseChanged();

private slots:
    void _readDatagrams();
    void _logSaveChanged();

private:
    void _updateValues(const QJsonObject& linkData);
    void _updateRcRssi(const QJsonObject& linkData);
    void _updateNoise(const QJsonObject& linkData);
    void _updateRole(const QJsonObject& linkData);
    void _startLogSave();
    void _deleteOldLogs();
    void _saveLog(const QByteArray& data);

    QUdpSocket* _socket = nullptr;

    QString _airRSSI0;
    QString _airRSSI1;
    QString _airSNR;
    QString _airLDPCPass;
    QString _airLDPCFailed;
    QString _gndRSSI0;
    QString _gndRSSI1;
    QString _gndSNR;
    QString _gndLDPCPass;
    QString _gndLDPCFailed;
    QString _range;
    QString _dataRate;
    QString _currFreq;
    QString _ant;
    QString _antGnd;
    QString _mcs;
    QVariantList _noiseTitles;
    QVariantList _noiseValuesA;
    QVariantList _noiseValuesG;

    QString _logName;
};
