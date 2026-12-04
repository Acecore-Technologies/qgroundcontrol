/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/
#pragma once

#include <QtCore/QCoreApplication>
#include <QtCore/QString>

/// The documents which the system file picker of Android gives instead of files: content: URIs. QFile reads and
/// writes them while the application holds the permission the picker granted, which ends with the application, and
/// they have neither a folder nor a suffix to tell their format by. So documents picked to load are copied to files
/// of their names first, see importTo, and an export is written to a file and then copied to the document picked,
/// see Output. Files are handled the same way, as themselves.
class GeoZoneDocuments
{
    Q_DECLARE_TR_FUNCTIONS(GeoZoneDocuments)

public:
    /// @return true where the system file picker gives documents: files are then picked with it in any folder,
    ///         like the downloads, rather than in the folders of the application, which other applications may not
    ///         write to
    static bool systemPicker();

    /// @return true for a document, false for the path or the file: URL of a file
    static bool isDocument(const QString &name);

    /// @return Name of the document as its provider tells it, like "zones.json", or the file name of a path, without
    ///         characters which aren't for file names. "document" when the provider tells none.
    static QString displayName(const QString &name);

    /// Copies a document, or a file, into the directory under its displayName, replacing the file of that name
    /// @param maxBytes Larger ones are refused
    /// @return Path of the copy, empty on errors
    static QString importTo(const QString &name, const QString &dir, qint64 maxBytes, QString &errorString);

    /// Copies the file to the document, or the file, replacing its content
    static bool exportTo(const QString &path, const QString &name, QString &errorString);

    /// Where to write an export for a file or document: to path(), then commit()
    class Output
    {
        Q_DISABLE_COPY_MOVE(Output)

    public:
        explicit Output(const QString &name);
        /// Removes the temporary file of a document
        ~Output();

        /// @return The file itself, or for a document a temporary file of its name, in a folder of its own in the
        ///         cache of the application
        QString path() const { return _path; }
        /// Copies the file written to the document
        /// @param writtenPath path(), or the path written instead in its folder, like with a suffix added
        /// @return false on errors. true for a file, which is written already.
        bool commit(const QString &writtenPath, QString &errorString) const;

    private:
        const QString _name;
        QString _dir;       ///< Of the temporary file, empty for a file
        QString _path;
    };
};
