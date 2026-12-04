#include "TTYSLink.h"

#include <QtCore/QFile>
#include <QtCore/QSocketNotifier>
#include <QtCore/QThread>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(TTYSLinkLog, "Comms.TTYSLink")

namespace {
constexpr qsizetype READ_CHUNK_SIZE = 1024;
constexpr qsizetype READ_TRIGGER_SIZE = 10 * 1024;
constexpr int WRITE_TIMEOUT_MS = 1000;

bool baudRateToSpeed(int baudRate, speed_t& speed)
{
    switch (baudRate) {
        case 9600:
            speed = B9600;
            return true;
        case 57600:
            speed = B57600;
            return true;
        case 115200:
            speed = B115200;
            return true;
        case 230400:
            speed = B230400;
            return true;
        default:
            return false;
    }
}
}  // namespace

/*===========================================================================*/

TTYSConfiguration::TTYSConfiguration(const QString& name, QObject* parent) : LinkConfiguration(name, parent)
{
    qCDebug(TTYSLinkLog) << this;
}

TTYSConfiguration::TTYSConfiguration(const TTYSConfiguration* copy, QObject* parent)
    : LinkConfiguration(copy, parent), _devFile(copy->devFile()), _baudRate(copy->baudRate())
{
    qCDebug(TTYSLinkLog) << this;
}

TTYSConfiguration::~TTYSConfiguration()
{
    qCDebug(TTYSLinkLog) << this;
}

void TTYSConfiguration::setDevFile(const QString& devFile)
{
    const QString cleanDevFile = devFile.trimmed();
    if (!cleanDevFile.isEmpty() && (cleanDevFile != _devFile)) {
        _devFile = cleanDevFile;
        emit devFileChanged();
    }
}

void TTYSConfiguration::setBaudRate(const QString& baudRate)
{
    const QString cleanBaudRate = baudRate.trimmed();
    if (!cleanBaudRate.isEmpty() && (cleanBaudRate != _baudRate)) {
        _baudRate = cleanBaudRate;
        emit baudRateChanged();
    }
}

void TTYSConfiguration::copyFrom(const LinkConfiguration* source)
{
    LinkConfiguration::copyFrom(source);

    const TTYSConfiguration* const ttysSource = qobject_cast<const TTYSConfiguration*>(source);

    setDevFile(ttysSource->devFile());
    setBaudRate(ttysSource->baudRate());
}

void TTYSConfiguration::loadSettings(QSettings& settings, const QString& root)
{
    settings.beginGroup(root);

    setDevFile(settings.value(QStringLiteral("TTYSFile")).toString());
    setBaudRate(settings.value(QStringLiteral("baudRate")).toString());

    settings.endGroup();
}

void TTYSConfiguration::saveSettings(QSettings& settings, const QString& root) const
{
    settings.beginGroup(root);

    settings.setValue(QStringLiteral("TTYSFile"), devFile());
    settings.setValue(QStringLiteral("baudRate"), baudRate());

    settings.endGroup();
}

/*===========================================================================*/

TTYSWorker::TTYSWorker(const TTYSConfiguration* config, QObject* parent) : QObject(parent), _config(config)
{
    qCDebug(TTYSLinkLog) << this;
}

TTYSWorker::~TTYSWorker()
{
    disconnectFromDevice();

    qCDebug(TTYSLinkLog) << this;
}

bool TTYSWorker::isConnected() const
{
    // Called cross-thread from TTYSLink; must not touch the thread-affine _fd
    return _isConnected;
}

void TTYSWorker::connectToDevice()
{
    if (isConnected()) {
        qCWarning(TTYSLinkLog) << "Already connected to" << _config->devFile() << _config->baudRate();
        return;
    }

    _errorEmitted = false;

    qCDebug(TTYSLinkLog) << "Attempting to open" << _config->devFile() << "baud rate:" << _config->baudRate();
    _fd = ::open(QFile::encodeName(_config->devFile()).constData(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (_fd < 0) {
        const QString reason = QString::fromLocal8Bit(std::strerror(errno));
        qCWarning(TTYSLinkLog) << "Failed to open" << _config->devFile() << reason;
        _emitErrorOnce(tr("Connection Failed: %1").arg(reason));
        emit disconnected();
        return;
    }

    if (!_configureDevice()) {
        // Not fatal: the device is used with the settings it has
        qCWarning(TTYSLinkLog) << "Failed to configure" << _config->devFile();
    }

    _readNotifier = new QSocketNotifier(_fd, QSocketNotifier::Read, this);
    (void) connect(_readNotifier, &QSocketNotifier::activated, this, &TTYSWorker::_onReadyRead);

    qCDebug(TTYSLinkLog) << "Connected to" << _config->devFile() << _config->baudRate();
    _isConnected = true;
    emit connected();
}

bool TTYSWorker::_configureDevice()
{
    struct termios tio{};
    if (::tcgetattr(_fd, &tio) != 0) {
        return false;
    }

    speed_t speed = B0;
    if (baudRateToSpeed(_config->baudRate().toInt(), speed)) {
        (void) ::cfsetispeed(&tio, speed);
        (void) ::cfsetospeed(&tio, speed);
    } else {
        qCWarning(TTYSLinkLog) << "Unsupported baud rate" << _config->baudRate() << "- keeping the current one";
    }

    // Raw 8N1 without software flow control; hardware flow control is left as the device has it
    tio.c_iflag &= ~static_cast<tcflag_t>(IGNBRK | BRKINT | PARMRK | INPCK | ISTRIP | INLCR | IGNCR | ICRNL | IXON |
                                          IXOFF | IXANY);
    tio.c_oflag &= ~static_cast<tcflag_t>(OPOST | ONLCR | OCRNL | ONOCR | ONLRET | OFILL | OFDEL);
    tio.c_lflag &= ~static_cast<tcflag_t>(ISIG | ICANON | ECHO | ECHOE | ECHONL | ECHOCTL | IEXTEN);
    tio.c_cflag &= ~static_cast<tcflag_t>(CSIZE | CSTOPB | PARENB);
    tio.c_cflag |= CS8 | CLOCAL | CREAD;
    tio.c_cc[VMIN] = 1;
    tio.c_cc[VTIME] = 128;

    (void) ::tcflush(_fd, TCIOFLUSH);

    return (::tcsetattr(_fd, TCSANOW, &tio) == 0);
}

void TTYSWorker::disconnectFromDevice()
{
    if (!isConnected()) {
        qCDebug(TTYSLinkLog) << "Already disconnected from" << _config->devFile();
        return;
    }

    qCDebug(TTYSLinkLog) << "Disconnecting from" << _config->devFile();

    // May be called from the notifier's own activated() signal: disable it now, delete it later
    _readNotifier->setEnabled(false);
    _readNotifier->deleteLater();
    _readNotifier = nullptr;

    (void) ::close(_fd);
    _fd = -1;

    _isConnected = false;
    _errorEmitted = false;
    emit disconnected();
}

void TTYSWorker::writeData(const QByteArray& data)
{
    if (data.isEmpty()) {
        emit errorOccurred(tr("Data to Send is Empty"));
        return;
    }

    if (!isConnected()) {
        emit errorOccurred(tr("TTYS is not connected"));
        return;
    }

    qsizetype totalBytesWritten = 0;
    while (totalBytesWritten < data.size()) {
        const ssize_t bytesWritten =
            ::write(_fd, data.constData() + totalBytesWritten, static_cast<size_t>(data.size() - totalBytesWritten));
        if (bytesWritten > 0) {
            totalBytesWritten += bytesWritten;
            continue;
        }

        if ((bytesWritten < 0) && (errno == EINTR)) {
            continue;
        }

        if ((bytesWritten < 0) && ((errno == EAGAIN) || (errno == EWOULDBLOCK))) {
            // The output buffer of the non-blocking device is full: give it time to drain
            struct pollfd pollFd{};
            pollFd.fd = _fd;
            pollFd.events = POLLOUT;
            if (::poll(&pollFd, 1, WRITE_TIMEOUT_MS) > 0) {
                continue;
            }
            _emitErrorOnce(tr("Could Not Send Data - Write Timed Out"));
        } else {
            _emitErrorOnce(
                tr("Could Not Send Data - Write Failed: %1").arg(QString::fromLocal8Bit(std::strerror(errno))));
        }
        break;
    }

    if (totalBytesWritten > 0) {
        emit dataSent(data.first(totalBytesWritten));
    }
}

void TTYSWorker::_onReadyRead()
{
    QByteArray data;
    char buffer[READ_CHUNK_SIZE];

    // Bounded, so that a continuous stream cannot keep the worker from handling writes
    while (data.size() < READ_TRIGGER_SIZE) {
        const ssize_t bytesRead = ::read(_fd, buffer, sizeof(buffer));
        if (bytesRead > 0) {
            (void) data.append(buffer, bytesRead);
            continue;
        }

        if ((bytesRead < 0) && (errno == EINTR)) {
            continue;
        }

        if ((bytesRead < 0) && (errno != EAGAIN) && (errno != EWOULDBLOCK)) {
            const QString reason = QString::fromLocal8Bit(std::strerror(errno));
            qCWarning(TTYSLinkLog) << "Read failed on" << _config->devFile() << reason;
            _emitErrorOnce(tr("Could Not Read Data: %1").arg(reason));
            if (!data.isEmpty()) {
                emit dataReceived(data);
            }
            disconnectFromDevice();
            return;
        }

        break;
    }

    if (!data.isEmpty()) {
        emit dataReceived(data);
    }
}

void TTYSWorker::_emitErrorOnce(const QString& errorString)
{
    if (!_errorEmitted) {
        _errorEmitted = true;
        emit errorOccurred(errorString);
    }
}

/*===========================================================================*/

TTYSLink::TTYSLink(SharedLinkConfigurationPtr& config, QObject* parent)
    : LinkInterface(config, parent),
      _ttysConfig(qobject_cast<const TTYSConfiguration*>(config.get())),
      _worker(new TTYSWorker(_ttysConfig)),
      _workerThread(new QThread(this))
{
    qCDebug(TTYSLinkLog) << this;

    _workerThread->setObjectName(QStringLiteral("TTYS_%1").arg(_ttysConfig->name()));

    _worker->moveToThread(_workerThread);

    (void) connect(_workerThread, &QThread::finished, _worker, &QObject::deleteLater);

    (void) connect(_worker, &TTYSWorker::connected, this, &TTYSLink::_onConnected, Qt::QueuedConnection);
    (void) connect(_worker, &TTYSWorker::disconnected, this, &TTYSLink::_onDisconnected, Qt::QueuedConnection);
    (void) connect(_worker, &TTYSWorker::errorOccurred, this, &TTYSLink::_onErrorOccurred, Qt::QueuedConnection);
    (void) connect(_worker, &TTYSWorker::dataReceived, this, &TTYSLink::_onDataReceived, Qt::QueuedConnection);
    (void) connect(_worker, &TTYSWorker::dataSent, this, &TTYSLink::_onDataSent, Qt::QueuedConnection);

    _workerThread->start();
}

TTYSLink::~TTYSLink()
{
    if (isConnected()) {
        // Queued, not blocking: keeps a wedged worker from hanging the destructor before
        // _shutdownWorkerThread can bound the wait. If quit() beats the queued call,
        // ~TTYSWorker still closes the device on thread finish.
        (void) QMetaObject::invokeMethod(_worker, "disconnectFromDevice", Qt::QueuedConnection);
        _onDisconnected();
    }

    _shutdownWorkerThread(_workerThread, TTYSLinkLog());

    qCDebug(TTYSLinkLog) << this;
}

bool TTYSLink::isConnected() const
{
    return _worker && _worker->isConnected();
}

bool TTYSLink::_connect()
{
    return QMetaObject::invokeMethod(_worker, "connectToDevice", Qt::QueuedConnection);
}

void TTYSLink::disconnect()
{
    if (isConnected()) {
        (void) QMetaObject::invokeMethod(_worker, "disconnectFromDevice", Qt::QueuedConnection);
    }
}

void TTYSLink::_onConnected()
{
    _disconnectedEmitted = false;
    emit connected();
}

void TTYSLink::_onDisconnected()
{
    if (!_disconnectedEmitted.exchange(true)) {
        emit disconnected();
    }
}

void TTYSLink::_onErrorOccurred(const QString& errorString)
{
    qCWarning(TTYSLinkLog) << "Communication error:" << errorString;
    emit communicationError(tr("TTYS Link Error"), tr("Link %1: (Device: %2 Baud: %3) %4")
                                                       .arg(_ttysConfig->name(), _ttysConfig->devFile(),
                                                            _ttysConfig->baudRate(), errorString));
}

void TTYSLink::_onDataReceived(const QByteArray& data)
{
    emit bytesReceived(this, data);
}

void TTYSLink::_onDataSent(const QByteArray& data)
{
    emit bytesSent(this, data);
}

void TTYSLink::_writeBytes(const QByteArray& bytes)
{
    (void) QMetaObject::invokeMethod(_worker, "writeData", Qt::QueuedConnection, Q_ARG(QByteArray, bytes));
}
