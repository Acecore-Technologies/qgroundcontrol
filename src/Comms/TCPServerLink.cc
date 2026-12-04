#include "TCPServerLink.h"

#include <QtCore/QThread>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include "QGCLoggingCategory.h"
#include "QGCNetworkHelper.h"

QGC_LOGGING_CATEGORY(TCPServerLinkLog, "Comms.TCPServerLink")

namespace {
constexpr int TYPE_OF_SERVICE = 32;  // Set ToS to priority for low delay
}

/*===========================================================================*/

TCPServerConfiguration::TCPServerConfiguration(const QString& name, QObject* parent) : LinkConfiguration(name, parent)
{
    qCDebug(TCPServerLinkLog) << this;
}

TCPServerConfiguration::TCPServerConfiguration(const TCPServerConfiguration* copy, QObject* parent)
    : LinkConfiguration(copy, parent), _port(copy->port())
{
    qCDebug(TCPServerLinkLog) << this;
}

TCPServerConfiguration::~TCPServerConfiguration()
{
    qCDebug(TCPServerLinkLog) << this;
}

void TCPServerConfiguration::setPort(quint16 port)
{
    if (port != _port) {
        _port = port;
        emit portChanged();
    }
}

void TCPServerConfiguration::setHost(const QString& host)
{
    const qsizetype separator = host.lastIndexOf(QLatin1Char(':'));
    setPort((separator >= 0) ? host.mid(separator + 1).toUShort() : kDefaultPort);
}

void TCPServerConfiguration::copyFrom(const LinkConfiguration* source)
{
    LinkConfiguration::copyFrom(source);

    const TCPServerConfiguration* const tcpServerSource = qobject_cast<const TCPServerConfiguration*>(source);

    setPort(tcpServerSource->port());
}

void TCPServerConfiguration::loadSettings(QSettings& settings, const QString& root)
{
    settings.beginGroup(root);

    setPort(static_cast<quint16>(settings.value(QStringLiteral("port"), kDefaultPort).toUInt()));

    settings.endGroup();
}

void TCPServerConfiguration::saveSettings(QSettings& settings, const QString& root) const
{
    settings.beginGroup(root);

    settings.setValue(QStringLiteral("port"), port());

    settings.endGroup();
}

/*===========================================================================*/

TCPServerWorker::TCPServerWorker(const TCPServerConfiguration* config, QObject* parent)
    : QObject(parent), _config(config)
{
    qCDebug(TCPServerLinkLog) << this;
}

TCPServerWorker::~TCPServerWorker()
{
    stopListening();

    qCDebug(TCPServerLinkLog) << this;
}

bool TCPServerWorker::isListening() const
{
    // Called cross-thread from TCPServerLink; must not touch the thread-affine _server
    return _isListening;
}

bool TCPServerWorker::isClientConnected() const
{
    // Called cross-thread from TCPServerLink; must not touch the thread-affine _client
    return _isClientConnected;
}

void TCPServerWorker::setupServer()
{
    if (!_server) {
        _server = new QTcpServer(this);
        (void) connect(_server, &QTcpServer::newConnection, this, &TCPServerWorker::_onNewConnection);
    }
}

void TCPServerWorker::startListening()
{
    if (isListening()) {
        qCWarning(TCPServerLinkLog) << "Already listening on port" << _config->port();
        return;
    }

    _errorEmitted = false;

    if (!_server->listen(QHostAddress::Any, _config->port())) {
        qCWarning(TCPServerLinkLog) << "Failed to listen on port" << _config->port() << _server->errorString();
        // The link is kept, as for a UDP link which fails to bind: closing it would make
        // LinkManager re-create the forwarding link, and report the same error, every second.
        emit errorOccurred(tr("Failed to listen on port: %1").arg(_server->errorString()));
        return;
    }

    qCDebug(TCPServerLinkLog) << "Listening on port" << _config->port();
    _isListening = true;
    emit listening();
}

void TCPServerWorker::stopListening()
{
    if (!isListening()) {
        qCDebug(TCPServerLinkLog) << "Already stopped listening on port" << _config->port();
        return;
    }

    qCDebug(TCPServerLinkLog) << "Stop listening on port" << _config->port();

    _server->close();
    _dropClient();

    _isListening = false;
    _errorEmitted = false;
    emit stopped();
}

void TCPServerWorker::_dropClient()
{
    if (!_client) {
        return;
    }

    // Prevents stale signals of the dropped client from being taken for the next one
    (void) _client->disconnect(this);
    _client->disconnectFromHost();
    _client->deleteLater();
    _client = nullptr;
    _isClientConnected = false;
}

void TCPServerWorker::_onNewConnection()
{
    while (_server->hasPendingConnections()) {
        if (_client) {
            qCDebug(TCPServerLinkLog) << "Replacing client" << _client->peerAddress() << _client->peerPort();
            _dropClient();
        }

        _client = _server->nextPendingConnection();
        qCDebug(TCPServerLinkLog) << "Client connected" << _client->peerAddress() << _client->peerPort();

        _client->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        _client->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
        _client->setSocketOption(QAbstractSocket::TypeOfServiceOption, TYPE_OF_SERVICE);

        (void) connect(_client, &QTcpSocket::disconnected, this, &TCPServerWorker::_onClientDisconnected);
        (void) connect(_client, &QTcpSocket::readyRead, this, &TCPServerWorker::_onClientReadyRead);
        (void) connect(_client, &QTcpSocket::errorOccurred, this, &TCPServerWorker::_onClientErrorOccurred);

        _errorEmitted = false;
        _isClientConnected = true;
    }
}

void TCPServerWorker::writeData(const QByteArray& data)
{
    if (data.isEmpty()) {
        emit errorOccurred(tr("Data to Send is Empty"));
        return;
    }

    // Not an error: a forwarding link is written to all the time, whether or not somebody listens
    if (!_client || !isClientConnected()) {
        return;
    }

    qint64 totalBytesWritten = 0;
    while (totalBytesWritten < data.size()) {
        const qint64 bytesWritten =
            _client->write(data.constData() + totalBytesWritten, data.size() - totalBytesWritten);
        if (bytesWritten == -1) {
            emit errorOccurred(tr("Could Not Send Data - Write Failed: %1").arg(_client->errorString()));
            return;
        } else if (bytesWritten == 0) {
            emit errorOccurred(tr("Could Not Send Data - Write Returned 0 Bytes"));
            return;
        }
        totalBytesWritten += bytesWritten;
    }

    emit dataSent(data.first(totalBytesWritten));
}

void TCPServerWorker::_onClientDisconnected()
{
    qCDebug(TCPServerLinkLog) << "Client disconnected, still listening on port" << _config->port();
    _dropClient();
    _errorEmitted = false;
}

void TCPServerWorker::_onClientReadyRead()
{
    const QByteArray data = _client->readAll();
    if (!data.isEmpty()) {
        emit dataReceived(data);
    }
}

void TCPServerWorker::_onClientErrorOccurred(QAbstractSocket::SocketError socketError)
{
    const QString errorString = _client->errorString();
    qCWarning(TCPServerLinkLog) << "Socket error:" << socketError << errorString;

    if (!_errorEmitted) {
        _errorEmitted = true;
        emit errorOccurred(errorString);
    }
}

/*===========================================================================*/

TCPServerLink::TCPServerLink(SharedLinkConfigurationPtr& config, QObject* parent)
    : LinkInterface(config, parent),
      _tcpServerConfig(qobject_cast<const TCPServerConfiguration*>(config.get())),
      _worker(new TCPServerWorker(_tcpServerConfig)),
      _workerThread(new QThread(this))
{
    qCDebug(TCPServerLinkLog) << this;

    _workerThread->setObjectName(QStringLiteral("TCPServer_%1").arg(_tcpServerConfig->name()));

    _worker->moveToThread(_workerThread);

    (void) connect(_workerThread, &QThread::started, _worker, &TCPServerWorker::setupServer);
    (void) connect(_workerThread, &QThread::finished, _worker, &QObject::deleteLater);

    (void) connect(_worker, &TCPServerWorker::listening, this, &TCPServerLink::_onListening, Qt::QueuedConnection);
    (void) connect(_worker, &TCPServerWorker::stopped, this, &TCPServerLink::_onStopped, Qt::QueuedConnection);
    (void) connect(_worker, &TCPServerWorker::errorOccurred, this, &TCPServerLink::_onErrorOccurred,
                   Qt::QueuedConnection);
    (void) connect(_worker, &TCPServerWorker::dataReceived, this, &TCPServerLink::_onDataReceived,
                   Qt::QueuedConnection);
    (void) connect(_worker, &TCPServerWorker::dataSent, this, &TCPServerLink::_onDataSent, Qt::QueuedConnection);

    _workerThread->start();
}

TCPServerLink::~TCPServerLink()
{
    if (_worker->isListening()) {
        // Queued, not blocking: keeps a wedged worker from hanging the destructor before
        // _shutdownWorkerThread can bound the wait. If quit() beats the queued call,
        // ~TCPServerWorker still stops the server on thread finish.
        (void) QMetaObject::invokeMethod(_worker, "stopListening", Qt::QueuedConnection);
        _onStopped();
    }

    _shutdownWorkerThread(_workerThread, TCPServerLinkLog());

    qCDebug(TCPServerLinkLog) << this;
}

bool TCPServerLink::isConnected() const
{
    return _worker && _worker->isClientConnected();
}

bool TCPServerLink::_connect()
{
    return QMetaObject::invokeMethod(_worker, "startListening", Qt::QueuedConnection);
}

void TCPServerLink::disconnect()
{
    if (_worker->isListening()) {
        (void) QMetaObject::invokeMethod(_worker, "stopListening", Qt::QueuedConnection);
    } else {
        // Nothing to stop when listening failed, but the link still has to go away
        _onStopped();
    }
}

void TCPServerLink::_onListening()
{
    _disconnectedEmitted = false;
    emit connected();
}

void TCPServerLink::_onStopped()
{
    if (!_disconnectedEmitted.exchange(true)) {
        emit disconnected();
    }
}

void TCPServerLink::_onErrorOccurred(const QString& errorString)
{
    qCWarning(TCPServerLinkLog) << "Communication error:" << errorString;
    emit communicationError(
        tr("TCP Server Link Error"),
        tr("Link %1: (Port: %2) %3").arg(_tcpServerConfig->name()).arg(_tcpServerConfig->port()).arg(errorString));
}

void TCPServerLink::_onDataReceived(const QByteArray& data)
{
    emit bytesReceived(this, data);
}

void TCPServerLink::_onDataSent(const QByteArray& data)
{
    emit bytesSent(this, data);
}

void TCPServerLink::_writeBytes(const QByteArray& bytes)
{
    (void) QMetaObject::invokeMethod(_worker, "writeData", Qt::QueuedConnection, Q_ARG(QByteArray, bytes));
}

bool TCPServerLink::isSecureConnection() const
{
    return QGCNetworkHelper::isNetworkEthernet();
}
