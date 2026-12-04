/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/
#include "GeoZoneDocuments.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtCore/QUuid>

namespace {

constexpr qint64 kChunkBytes = 1024 * 1024;

QString localName(const QString &name)
{
    return name.startsWith(QStringLiteral("file:")) ? QUrl(name).toLocalFile() : name;
}

/// Copies up to maxBytes, negative for any size
/// @return false on errors, with the text of the device at fault, or that of the size
bool copy(QFile &source, QFile &target, qint64 maxBytes, QString &errorString)
{
    qint64 copied = 0;
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(kChunkBytes);
        if (chunk.isEmpty()) {
            if (source.error() != QFileDevice::NoError) {
                errorString = source.errorString();
                return false;
            }
            break;
        }
        copied += chunk.size();
        if ((maxBytes >= 0) && (copied > maxBytes)) {
            errorString = GeoZoneDocuments::tr("It is larger than %1.").arg(QLocale::c().formattedDataSize(maxBytes));
            return false;
        }
        if (target.write(chunk) != chunk.size()) {
            errorString = target.errorString();
            return false;
        }
    }
    return true;
}

} // namespace

bool GeoZoneDocuments::systemPicker()
{
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}

bool GeoZoneDocuments::isDocument(const QString &name)
{
    return name.startsWith(QStringLiteral("content:"));
}

QString GeoZoneDocuments::displayName(const QString &name)
{
    // Of a document, QFileInfo asks its provider
    QString displayName = QFileInfo(localName(name)).fileName();
    // Providers may tell a path or an identifier, like "primary:Download/zones.json"
    static const QRegularExpression separators(QStringLiteral("[/\\\\:]"));
    displayName = displayName.section(separators, -1).trimmed();
    static const QRegularExpression unsafe(QStringLiteral("[\\x00-\\x1f<>\"|?*]"));
    displayName.replace(unsafe, QStringLiteral("_"));
    if (displayName.isEmpty() || (displayName == QStringLiteral(".")) || (displayName == QStringLiteral(".."))) {
        return QStringLiteral("document");
    }
    return displayName;
}

QString GeoZoneDocuments::importTo(const QString &name, const QString &dir, qint64 maxBytes, QString &errorString)
{
    const QString shownName = displayName(name);
    QFile source(localName(name));
    if (!source.open(QIODevice::ReadOnly)) {
        errorString = tr("Can't read %1: %2").arg(shownName, source.errorString());
        return QString();
    }
    if (!QDir().mkpath(dir)) {
        errorString = tr("Can't create %1").arg(dir);
        return QString();
    }
    const QString path = QDir(dir).filePath(shownName);
    QFile target(path);
    QString copyError;
    if (!target.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        copyError = target.errorString();
    } else if (copy(source, target, maxBytes, copyError)) {
        target.close();
        if (target.error() == QFileDevice::NoError) {
            return path;
        }
        copyError = target.errorString();
    }
    target.close();
    (void) QFile::remove(path);
    errorString = tr("Can't read %1: %2").arg(shownName, copyError);
    return QString();
}

bool GeoZoneDocuments::exportTo(const QString &path, const QString &name, QString &errorString)
{
    const QString shownName = displayName(name);
    QFile source(path);
    QFile target(localName(name));
    QString copyError;
    if (!source.open(QIODevice::ReadOnly)) {
        copyError = source.errorString();
    } else if (!target.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        copyError = target.errorString();
    } else if (copy(source, target, -1, copyError)) {
        target.close();
        if (target.error() == QFileDevice::NoError) {
            return true;
        }
        copyError = target.errorString();
    }
    errorString = tr("Can't write %1: %2").arg(shownName, copyError);
    return false;
}

GeoZoneDocuments::Output::Output(const QString &name)
    : _name(name)
    , _path(name)
{
    if (isDocument(name)) {
        // Without the folder the write fails, and tells the path
        _dir = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                   .filePath(QStringLiteral("GeoZoneExports/%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        (void) QDir().mkpath(_dir);
        _path = QDir(_dir).filePath(displayName(name));
    }
}

GeoZoneDocuments::Output::~Output()
{
    if (!_dir.isEmpty()) {
        (void) QDir(_dir).removeRecursively();
    }
}

bool GeoZoneDocuments::Output::commit(const QString &writtenPath, QString &errorString) const
{
    return !isDocument(_name) || exportTo(writtenPath, _name, errorString);
}
