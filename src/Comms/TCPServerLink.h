#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtNetwork/QAbstractSocket>
#include <atomic>

#include "LinkConfiguration.h"
#include "LinkInterface.h"

class QTcpServer;
class QTcpSocket;
class QThread;

/*===========================================================================*/

/// Settings of a link on which QGC listens for a TCP client instead of connecting to a server.
/// LinkManager creates it dynamically when MAVLink forwarding is set to use TCP.
class TCPServerConfiguration : public LinkConfiguration
{
    Q_OBJECT

    Q_PROPERTY(quint16 port READ port WRITE setPort NOTIFY portChanged)

public:
    explicit TCPServerConfiguration(const QString& name, QObject* parent = nullptr);
    explicit TCPServerConfiguration(const TCPServerConfiguration* copy, QObject* parent = nullptr);
    ~TCPServerConfiguration() override;

    LinkType type() const override { return LinkConfiguration::TypeTcpServer; }

    void copyFrom(const LinkConfiguration* source) override;
    void loadSettings(QSettings& settings, const QString& root) override;
    void saveSettings(QSettings& settings, const QString& root) const override;

    QString settingsURL() const override { return QStringLiteral("TcpServerSettings.qml"); }

    QString settingsTitle() const override { return tr("TCP Server Link Settings"); }

    quint16 port() const { return _port; }

    void setPort(quint16 port);

    /// Takes the listen port from a "host:port" string, the format of the MAVLink forwarding host setting.
    /// The host part is not used, and the default port applies when the string has no port.
    void setHost(const QString& host);

    static constexpr quint16 kDefaultPort = 5760;

signals:
    void portChanged();

private:
    quint16 _port = kDefaultPort;
};

/*===========================================================================*/

/// Runs in the link's worker thread. Serves one client at a time: a new client replaces the current one.
class TCPServerWorker : public QObject
{
    Q_OBJECT

public:
    explicit TCPServerWorker(const TCPServerConfiguration* config, QObject* parent = nullptr);
    ~TCPServerWorker() override;

    bool isListening() const;
    bool isClientConnected() const;

signals:
    void listening();
    void stopped();
    void errorOccurred(const QString& errorString);
    void dataReceived(const QByteArray& data);
    void dataSent(const QByteArray& data);

public slots:
    void setupServer();
    void startListening();
    void stopListening();
    void writeData(const QByteArray& data);

private slots:
    void _onNewConnection();
    void _onClientDisconnected();
    void _onClientReadyRead();
    void _onClientErrorOccurred(QAbstractSocket::SocketError socketError);

private:
    void _dropClient();

    const TCPServerConfiguration* _config = nullptr;
    QTcpServer* _server = nullptr;
    QTcpSocket* _client = nullptr;
    std::atomic<bool> _isListening{false};
    std::atomic<bool> _isClientConnected{false};
    bool _errorEmitted = false;
};

/*===========================================================================*/

class TCPServerLink : public LinkInterface
{
    Q_OBJECT

public:
    explicit TCPServerLink(SharedLinkConfigurationPtr& config, QObject* parent = nullptr);
    ~TCPServerLink() override;

    /// True while a client is connected: nothing can be sent before that.
    bool isConnected() const override;
    void disconnect() override;
    bool isSecureConnection() const override;

private slots:
    void _writeBytes(const QByteArray& bytes) override;
    void _onListening();
    void _onStopped();
    void _onErrorOccurred(const QString& errorString);
    void _onDataReceived(const QByteArray& data);
    void _onDataSent(const QByteArray& data);

private:
    bool _connect() override;

    const TCPServerConfiguration* _tcpServerConfig = nullptr;
    TCPServerWorker* _worker = nullptr;
    QThread* _workerThread = nullptr;
    std::atomic<bool> _disconnectedEmitted{false};
};
