#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <atomic>

#include "LinkConfiguration.h"
#include "LinkInterface.h"

class QSocketNotifier;
class QThread;

/*===========================================================================*/

/// Settings of a TTYS link: a POSIX serial link on a UART device node (/dev/tty*) of the device QGC runs on,
/// as used by Android ground stations whose data link radio is wired to a built-in UART.
class TTYSConfiguration : public LinkConfiguration
{
    Q_OBJECT

    Q_PROPERTY(QString devFile READ devFile WRITE setDevFile NOTIFY devFileChanged)
    Q_PROPERTY(QString baudRate READ baudRate WRITE setBaudRate NOTIFY baudRateChanged)

public:
    explicit TTYSConfiguration(const QString& name, QObject* parent = nullptr);
    explicit TTYSConfiguration(const TTYSConfiguration* copy, QObject* parent = nullptr);
    ~TTYSConfiguration() override;

    LinkType type() const override { return LinkConfiguration::TypeTtys; }

    void copyFrom(const LinkConfiguration* source) override;
    void loadSettings(QSettings& settings, const QString& root) override;
    void saveSettings(QSettings& settings, const QString& root) const override;

    QString settingsURL() const override { return QStringLiteral("TtysSettings.qml"); }

    QString settingsTitle() const override { return tr("TTYS Link Settings"); }

    QString devFile() const { return _devFile; }

    void setDevFile(const QString& devFile);

    QString baudRate() const { return _baudRate; }

    void setBaudRate(const QString& baudRate);

signals:
    void devFileChanged();
    void baudRateChanged();

private:
    QString _devFile;
    QString _baudRate;
};

/*===========================================================================*/

/// Runs in the link's worker thread and owns the file descriptor of the device.
class TTYSWorker : public QObject
{
    Q_OBJECT

public:
    explicit TTYSWorker(const TTYSConfiguration* config, QObject* parent = nullptr);
    ~TTYSWorker() override;

    bool isConnected() const;

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& errorString);
    void dataReceived(const QByteArray& data);
    void dataSent(const QByteArray& data);

public slots:
    void connectToDevice();
    void disconnectFromDevice();
    void writeData(const QByteArray& data);

private slots:
    void _onReadyRead();

private:
    bool _configureDevice();
    void _emitErrorOnce(const QString& errorString);

    const TTYSConfiguration* _config = nullptr;
    QSocketNotifier* _readNotifier = nullptr;
    int _fd = -1;
    std::atomic<bool> _isConnected{false};
    bool _errorEmitted = false;
};

/*===========================================================================*/

class TTYSLink : public LinkInterface
{
    Q_OBJECT

public:
    explicit TTYSLink(SharedLinkConfigurationPtr& config, QObject* parent = nullptr);
    ~TTYSLink() override;

    bool isConnected() const override;
    void disconnect() override;

private slots:
    void _writeBytes(const QByteArray& bytes) override;
    void _onConnected();
    void _onDisconnected();
    void _onErrorOccurred(const QString& errorString);
    void _onDataReceived(const QByteArray& data);
    void _onDataSent(const QByteArray& data);

private:
    bool _connect() override;

    const TTYSConfiguration* _ttysConfig = nullptr;
    TTYSWorker* _worker = nullptr;
    QThread* _workerThread = nullptr;
    std::atomic<bool> _disconnectedEmitted{false};
};
