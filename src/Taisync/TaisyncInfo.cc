#include "TaisyncInfo.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTextStream>
#include <QtNetwork/QNetworkDatagram>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QUdpSocket>
#include <algorithm>

#include "AppSettings.h"
#include "MultiVehicleManager.h"
#include "QGCLoggingCategory.h"
#include "SettingsManager.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(TaisyncInfoLog, "Taisync.TaisyncInfo")

namespace {

constexpr qsizetype kMaxDocumentSize = 10 * 1024;

// The ground side RSSI is only used as RC RSSI while the ground SNR is above this value
constexpr int kMinLinkSnr = 5;

constexpr int kRssiPercentMin = -100;  // dBm shown as 0%
constexpr int kRssiPercentMax = -50;   // dBm shown as 100%

QString jsonValueToString(const QJsonValue& value)
{
    switch (value.type()) {
        case QJsonValue::String:
            return value.toString().trimmed();
        case QJsonValue::Double:
            return QString::number(value.toDouble());
        case QJsonValue::Bool:
            return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
        case QJsonValue::Array:
            return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
        case QJsonValue::Object:
            return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
        case QJsonValue::Null:
            return QStringLiteral("NULL");
        case QJsonValue::Undefined:
            return QStringLiteral("UNDEFINED");
    }
    return QStringLiteral("UNKNOWN");
}

QVariantList commaSeparatedValues(const QJsonObject& linkData, QLatin1StringView key)
{
    QVariantList values;
    if (linkData.contains(key)) {
        const QStringList parts = jsonValueToString(linkData.value(key)).split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString& part : parts) {
            values << part;
        }
    }
    return values;
}

}  // namespace

TaisyncInfo::TaisyncInfo(QObject* parent) : TaisyncInfo(kLinkDataPort, parent) {}

TaisyncInfo::TaisyncInfo(quint16 port, QObject* parent) : QObject(parent), _socket(new QUdpSocket(this))
{
    _socket->setProxy(QNetworkProxy::NoProxy);
    if (_socket->bind(QHostAddress::AnyIPv4, port, QAbstractSocket::ReuseAddressHint | QAbstractSocket::ShareAddress)) {
        _socket->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, 64 * 1024);
        _socket->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, 128 * 1024);
        (void) connect(_socket, &QUdpSocket::readyRead, this, &TaisyncInfo::_readDatagrams);
        qCDebug(TaisyncInfoLog) << "Listening for link data on UDP port" << port;
    } else {
        qCWarning(TaisyncInfoLog) << "Failed to bind UDP port" << port << ":" << _socket->errorString();
    }

    (void) connect(SettingsManager::instance()->appSettings()->taisyncFlyDataSave(), &Fact::rawValueChanged, this,
                   &TaisyncInfo::_logSaveChanged);
    _logSaveChanged();
}

TaisyncInfo::~TaisyncInfo()
{
    qCDebug(TaisyncInfoLog) << this;
}

void TaisyncInfo::_readDatagrams()
{
    // A JSON document may be split over the datagrams which are pending together
    QByteArray document;

    while (_socket->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = _socket->receiveDatagram();
        if (!datagram.isValid()) {
            break;
        }

        document.append(datagram.data());
        if ((document.size() > kMaxDocumentSize) || receiveParse(document)) {
            document.clear();
        }
    }
}

bool TaisyncInfo::receiveParse(const QByteArray& data)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return false;
    }

    const QJsonObject linkData = document.object();
    _updateValues(linkData);
    _updateRcRssi(linkData);
    _updateNoise(linkData);
    _updateRole(linkData);
    _saveLog(data);

    return true;
}

void TaisyncInfo::_updateValues(const QJsonObject& linkData)
{
    struct Value
    {
        QLatin1StringView key;
        QString TaisyncInfo::* value;
        void (TaisyncInfo::*changed)();
    };

    static const Value values[] = {
        {QLatin1StringView("pass_a"), &TaisyncInfo::_airLDPCPass, &TaisyncInfo::airLDPCPassChanged},
        {QLatin1StringView("failed_a"), &TaisyncInfo::_airLDPCFailed, &TaisyncInfo::airLDPCFailedChanged},
        {QLatin1StringView("snr_a"), &TaisyncInfo::_airSNR, &TaisyncInfo::airSNRChanged},
        {QLatin1StringView("rssi1_a"), &TaisyncInfo::_airRSSI0, &TaisyncInfo::airRSSI0Changed},
        {QLatin1StringView("rssi2_a"), &TaisyncInfo::_airRSSI1, &TaisyncInfo::airRSSI1Changed},
        {QLatin1StringView("pass_g"), &TaisyncInfo::_gndLDPCPass, &TaisyncInfo::gndLDPCPassChanged},
        {QLatin1StringView("failed_g"), &TaisyncInfo::_gndLDPCFailed, &TaisyncInfo::gndLDPCFailedChanged},
        {QLatin1StringView("snr_g"), &TaisyncInfo::_gndSNR, &TaisyncInfo::gndSNRChanged},
        {QLatin1StringView("rssi1_g"), &TaisyncInfo::_gndRSSI0, &TaisyncInfo::gndRSSI0Changed},
        {QLatin1StringView("rssi2_g"), &TaisyncInfo::_gndRSSI1, &TaisyncInfo::gndRSSI1Changed},
        {QLatin1StringView("distance"), &TaisyncInfo::_range, &TaisyncInfo::rangeChanged},
        {QLatin1StringView("ethTx"), &TaisyncInfo::_dataRate, &TaisyncInfo::dataRateChanged},
        {QLatin1StringView("freq_rx"), &TaisyncInfo::_currFreq, &TaisyncInfo::currFreqChanged},
        {QLatin1StringView("ant_a"), &TaisyncInfo::_ant, &TaisyncInfo::antChanged},
        {QLatin1StringView("ant_g"), &TaisyncInfo::_antGnd, &TaisyncInfo::antGndChanged},
        {QLatin1StringView("mcs"), &TaisyncInfo::_mcs, &TaisyncInfo::mcsChanged},
    };

    for (const Value& value : values) {
        if (!linkData.contains(value.key)) {
            continue;
        }
        const QString newValue = jsonValueToString(linkData.value(value.key));
        if (this->*value.value != newValue) {
            this->*value.value = newValue;
            emit(this->*value.changed)();
        }
    }
}

int TaisyncInfo::rssiPercent(int rssi1, int rssi2)
{
    int rssi = rssi1;
    if (rssi2 != kInvalidRssi) {
        rssi = (rssi == kInvalidRssi) ? rssi2 : qMax(rssi, rssi2);
    }
    if (rssi == kInvalidRssi) {
        return kInvalidRssi;
    }

    if (rssi > 0) {
        rssi = -rssi;
    }
    rssi = qBound(kRssiPercentMin, rssi, kRssiPercentMax);
    return ((rssi - kRssiPercentMin) * 100) / (kRssiPercentMax - kRssiPercentMin);
}

void TaisyncInfo::_updateRcRssi(const QJsonObject& linkData)
{
    const bool linkConnected = linkData.contains(QLatin1StringView("snr_g")) && (_gndSNR.toInt() > kMinLinkSnr);

    const auto rssi = [&linkData, linkConnected](QLatin1StringView key, const QString& value) {
        if (!linkConnected || !linkData.contains(key)) {
            return kInvalidRssi;
        }
        bool ok = false;
        const int dBm = value.toInt(&ok);
        return ok ? dBm : kInvalidRssi;
    };
    const int percent =
        rssiPercent(rssi(QLatin1StringView("rssi1_g"), _gndRSSI0), rssi(QLatin1StringView("rssi2_g"), _gndRSSI1));

    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    if (vehicle) {
        vehicle->updateRCRSSI(static_cast<uint8_t>(percent));
    }
}

void TaisyncInfo::_updateNoise(const QJsonObject& linkData)
{
    if (!SettingsManager::instance()->appSettings()->showExtra()) {
        return;
    }

    _noiseValuesA = commaSeparatedValues(linkData, QLatin1StringView("noiseFloor_a"));
    _noiseValuesG = commaSeparatedValues(linkData, QLatin1StringView("noiseFloor_g"));
    _noiseTitles = commaSeparatedValues(linkData, QLatin1StringView("freq_list"));
    emit noiseChanged();
}

void TaisyncInfo::_updateRole(const QJsonObject& linkData)
{
    // "1" is the observer. A radio which does not report a role is the pilot.
    const bool observer = linkData.value(QLatin1StringView("role")).toString() == QLatin1StringView("1");
    SettingsManager::instance()->appSettings()->setIsPilot(!observer);
}

void TaisyncInfo::_logSaveChanged()
{
    if (SettingsManager::instance()->appSettings()->taisyncFlyDataSave()->rawValue().toBool()) {
        _startLogSave();
    } else {
        _logName.clear();
    }
}

void TaisyncInfo::_startLogSave()
{
    _logName.clear();

    const QString logPath = SettingsManager::instance()->appSettings()->linkLogSavePath();
    if (logPath.isEmpty()) {
        qCDebug(TaisyncInfoLog) << "No save path, link data is not logged";
        return;
    }
    if (!QDir().mkpath(logPath)) {
        qCWarning(TaisyncInfoLog) << "Failed to create the link log directory" << logPath;
        return;
    }

    _deleteOldLogs();

    const QString logName = QDir(logPath).filePath(
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddhhmmss")) + QStringLiteral(".txt"));
    if (!QFile::exists(logName)) {
        QFile file(logName);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
            qCWarning(TaisyncInfoLog) << "Failed to create the link log" << logName << ":" << file.errorString();
            return;
        }
        QTextStream stream(&file);
        stream << "time gndRssi0 gndRssi1 gndSnr gndLDPCPass gndLDPCFailed airRssi0 airRssi1 airSnr airLDPCPass "
                  "airLDPCFailed rang rate lockCnt freq ant antGnd mcs"
               << Qt::endl;
    }
    _logName = logName;
}

void TaisyncInfo::_deleteOldLogs()
{
    const QDir dir(SettingsManager::instance()->appSettings()->linkLogSavePath());
    QStringList logs =
        dir.entryList({QStringLiteral("*.txt")}, QDir::Files | QDir::Readable | QDir::Writable | QDir::NoSymLinks);
    if (logs.size() < kMaxLogFiles) {
        return;
    }

    // The logs are named after their start time
    const auto startTime = [](const QString& fileName) {
        return fileName.section(QLatin1Char('.'), 0, 0).toULongLong();
    };
    std::sort(logs.begin(), logs.end(),
              [&startTime](const QString& a, const QString& b) { return startTime(a) < startTime(b); });
    while (logs.size() >= kMaxLogFiles) {
        const QString oldLog = dir.filePath(logs.takeFirst());
        qCDebug(TaisyncInfoLog) << "Deleting old link log" << oldLog;
        (void) QFile::remove(oldLog);
    }
}

void TaisyncInfo::_saveLog(const QByteArray& data)
{
    if (_logName.isEmpty()) {
        return;
    }

    QFile file(_logName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return;
    }
    QTextStream stream(&file);
    stream << QDateTime::currentDateTime().toString(QStringLiteral("hh:mm:ss")) << ' ' << data << Qt::endl;
}
