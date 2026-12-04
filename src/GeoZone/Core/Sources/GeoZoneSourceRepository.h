/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtPositioning/QGeoCoordinate>
#include <QtPositioning/QGeoRectangle>

#include "GeoZoneAreaOfInterest.h"
#include "GeoZoneCancelToken.h"
#include "GeoZoneCredentials.h"
#include "GeoZoneDownloader.h"
#include "GeoZoneFeedCatalogueLoader.h"
#include "GeoZoneFeedFetch.h"
#include "GeoZoneLoader.h"
#include "GeoZonePackSignature.h"
#include "GeoZoneRefreshScheduler.h"
#include "GeoZoneService.h"
#include "GeoZoneServiceRegistry.h"
#include "GeoZoneSourceIndex.h"
#include "GeoZoneStore.h"

class GeoZoneSource;

/// The geozone sources: adds, loads and removes them and reports outdated data. Coordinates the downloads of the
/// feeds (GeoZoneFeedFetch), their refreshes (GeoZoneRefreshScheduler) and the copies kept for the next start
/// (GeoZoneStore, GeoZoneSourceIndex). GeoZoneManager publishes the zones of the loaded sources, and the repository to
/// QML as its repository property.
class GeoZoneSourceRepository : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool     busy            READ busy               NOTIFY busyChanged FINAL)               ///< Sources are being loaded or downloaded
    Q_PROPERTY(double   progress        READ progress           NOTIFY progressChanged FINAL)           ///< Fraction of the downloads received, negative when unknown
    Q_PROPERTY(QString  progressText    READ progressText       NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString  validityWarning READ validityWarning    NOTIFY validityWarningChanged FINAL)    ///< Sources with outdated data, one per line
    Q_PROPERTY(bool     dataInvalid     READ dataInvalid        NOTIFY validityWarningChanged FINAL)    ///< Sources turned on have outdated data treated as invalid
    Q_PROPERTY(QDateTime lastPulledAt   READ lastPulledAt       NOTIFY validityWarningChanged FINAL)    ///< See lastPulledAt()
    Q_PROPERTY(QString  lastPulledText  READ lastPulledText     NOTIFY validityWarningChanged FINAL)    ///< Like "Data pulled 09:41 today", with a line per source turned on when there are several, empty without data
    Q_PROPERTY(GeoZoneFeedCatalogueLoader *feedCatalogue READ feedCatalogue CONSTANT FINAL)             ///< The feed catalogues in use and their warnings

public:
    enum class LoadMode : quint8 {
        Synchronous,
        Background,     ///< Parse files in a worker thread
    };

    /// @param storageDir Directory in which copies of the sources are kept
    explicit GeoZoneSourceRepository(const QString &storageDir, QObject *parent = nullptr);
    ~GeoZoneSourceRepository() override;

    /// Loads the stored sources in the background, then downloads outdated feeds, warns about outdated data
    /// and refreshes feeds periodically
    void init();

    /// Loads an ED-269 or ED-318 file in the background, replacing the source loaded from the same file.
    /// loadFailed is emitted on errors and sourceAdded on success.
    void addFile(const QString &fileName);
    /// Loads files in the background like addFile. With several files, filesAdded tells the outcome once all are
    /// loaded instead of loadFailed for each. The documents of the system file picker of Android, see
    /// GeoZoneDocuments, are read into files of their names first, which are the files loaded.
    Q_INVOKABLE void addFiles(const QStringList &names);
    /// Loads a file in the background as the source it was before its entry was lost with the index of the sources,
    /// like the stored sources at the start: without the signals of a source the user adds
    void restoreFile(const QString &fileName);
    /// Downloads an ED-269 or ED-318 feed from an http, https or file URL in the background, replacing the source with
    /// the same URL. loadFailed is emitted on errors and sourceAdded on success.
    Q_INVOKABLE void addUrl(const QString &url);
    /// Adds a feed requested from a service taking credentials, a POST query or the area of interest, replacing the
    /// source with the same URL. The URL may be a template, see GeoZoneService. The secret kept for the source is
    /// forgotten when the service sends it elsewhere than before, see GeoZoneService::sameAuthTarget.
    /// @param secret Kept by credentials(), the one kept is used when empty
    /// @param allowOtherOrigins The user confirmed that the token or SHA-256 URLs may be on another server than the
    ///                          feed, see GeoZoneService::otherOrigins. The service is refused otherwise.
    void addService(const QString &url, const GeoZoneService &service, const QString &secret, bool allowOtherOrigins = false);
    /// Like addService, with the other servers the user confirmed by name
    /// @param confirmedOrigins The origins of GeoZoneService::otherOrigins shown to the user and confirmed. The service
    ///                         is refused when it sends requests to an origin which isn't one of them.
    void addService(const QString &url, const GeoZoneService &service, const QString &secret, const QStringList &confirmedOrigins);
    /// Replaces the secret of the service of a source and downloads it again. Ignored for a key without a service
    /// which sends a secret.
    Q_INVOKABLE void setSecret(const QString &key, const QString &secret);
    /// Keeps the secrets of the services
    GeoZoneCredentials &credentials() { return _services.credentials(); }

    /// Sets the area of a planned mission, part of the area of interest of the services taking it, see
    /// GeoZoneAreaOfInterest. Feeds whose downloaded area doesn't cover the area of interest are downloaded again for it.
    /// @param owner Identifies the mission, like the mission check following it
    /// @param area Invalid when the mission has no flight path
    void setMissionArea(const void *owner, const QGeoRectangle &area);
    /// Sets the position of the active vehicle, whose surroundings are part of the area of interest and look ahead by
    /// its speed, see GeoZoneAreaOfInterest: the zones are downloaded again before it reaches the edge of the area
    /// downloaded
    /// @param position Invalid without vehicle
    /// @param groundSpeed Meters per second, 0 when unknown
    /// @param course Direction of the flight over the ground in degrees from north, NaN when unknown
    void setVehiclePosition(const QGeoCoordinate &position, double groundSpeed = 0, double course = qQNaN());
    /// Sets the visible region of the map shown, part of the area of interest when it fits with the missions and the
    /// vehicle, see GeoZoneAreaOfInterest
    /// @param area Invalid to forget it
    void setViewArea(const QGeoRectangle &area);
    /// @return Bounds of the planned missions, the surroundings of the vehicle and the map view, invalid without any
    QGeoRectangle areaOfInterest() const { return _areaOfInterest.area(); }
    /// Longest wait before a failed download is tried again while the area downloaded doesn't cover the surroundings
    /// of the vehicle, rather than the retries of GeoZoneRefreshScheduler: the look-ahead leaves time for it
    static constexpr int areaRetrySecs = 60;
    /// When false, the feeds keep the area they were downloaded for
    void setFollowArea(bool follow);
    /// When false, the map view is left out of the area of interest
    void setFollowView(bool follow);

    /// @return Description of a source for offline packs: its origin, dates, service, provenance, the changes of its
    ///         last reload (lastChanges, see GeoZoneSourceChanges) and its AIRAC cycle. Holds no secrets.
    static QJsonObject sourceReport(const GeoZoneSource &source);

    /// Writes an offline pack of the stored copies of the sources with the keys, see GeoZonePack. Secrets are left out.
    /// The pack is signed with the key of setPackSigner, unless the build can't sign, see GeoZonePackSignature.
    /// @return false when it can't be written, errorString tells why
    bool exportPack(const QStringList &keys, const QString &packPath, QString &errorString) const;
    /// Signs the packs exported with an Ed25519 private key, see GeoZonePackSignature
    /// @param privateKeyFile PEM file, empty to export unsigned packs
    /// @param publisher Name the packs give for their publisher
    void setPackSigner(const QString &privateKeyFile, const QString &publisher);
    /// Publishers whose signed packs are trusted. Sources imported from signed packs are trusted or not accordingly.
    void setTrustedPublishers(const QList<GeoZonePackSignature::Publisher> &publishers);
    const QList<GeoZonePackSignature::Publisher> &trustedPublishers() const { return _trustedPublishers; }
    /// Imports the sources of an offline pack, replacing those with the same keys. They are loaded in the background,
    /// keep their dates, validators and provenance, marked as imported, and are refreshed like other sources. Sources
    /// already here keep their service and secret. New sources take the service of the pack without its custom
    /// headers and without a secret; those whose service sends requests to another server than their feed are left
    /// out.
    /// @return Number of sources imported, negative when the pack can't be read. errorString tells why, or which
    ///         sources were left out.
    /// @param signatureText Set to a sentence telling how the pack is signed
    int importPack(const QString &packPath, QString &errorString, QString *signatureText = nullptr);
    /// Downloads all feeds again. Failures keep the previous data.
    Q_INVOKABLE void refreshFeeds();
    /// Downloads the feed with the key again, files are left as they are. Failures keep the previous data.
    Q_INVOKABLE void refreshSource(const QString &key);
    /// Removes a source, its stored copy, and cancels its downloads
    Q_INVOKABLE void removeSource(int index);
    /// Removes all sources
    Q_INVOKABLE void clear();
    /// Synchronously loads a file, replacing the source loaded from the same file
    bool loadFile(const QString &fileName, QString &errorString);
    /// Loads the sources stored by a previous session. An unreadable index is moved to a backup folder with the stored
    /// copies, a newer one leaves the store untouched for the session; storageFailed is emitted in both cases.
    void loadStoredSources(LoadMode mode);

    /// The sources, in the order they were added
    const QList<GeoZoneSource*> &sources() const { return _sources; }
    QList<const GeoZoneSource*> sourceList() const;
    GeoZoneSource *source(const QString &key) const;
    /// @return true when a source has the key, the URL of a feed or the path of a file
    Q_INVOKABLE bool hasSource(const QString &key) const { return source(key.trimmed()) != nullptr; }
    /// @return Name of the stored copy of a source in storageDir, empty when it has none
    QString storedFileName(const QString &key) const { return _index.fileName(key); }
    QString storageDir() const { return _store.dir(); }
    /// Decides when the feeds are refreshed
    GeoZoneRefreshScheduler *scheduler() const { return _scheduler; }
    /// Reads the feed catalogues extending the built-in one, see GeoZoneFeedCatalogue
    GeoZoneFeedCatalogueLoader *feedCatalogue() const { return _feedCatalogue; }
    /// Tells whether the network is up, from QNetworkInformation: refreshes wait for it while it is down, and those
    /// which failed for lack of it are retried when it comes back, see GeoZoneRefreshScheduler::setNetwork
    void setNetwork(GeoZoneRefreshScheduler::Network network);

    bool busy() const { return _pendingCount > 0; }
    double progress() const;
    QString progressText() const;
    /// Sources with outdated data, one per line
    QString validityWarning() const { return _validityWarning; }
    /// @return true when sources turned on have outdated data and outdated data is treated as invalid, see
    ///         GeoZoneSource::invalid. Their zones still apply, uploads with them need the pilot's confirmation.
    bool dataInvalid() const { return _dataInvalid; }
    /// @return The latest time the data of a source turned on was downloaded, confirmed current by its server or loaded
    ///         from a file, invalid without data
    QDateTime lastPulledAt() const { return _lastPulledAt; }
    QString lastPulledText() const { return _lastPulledText; }
    /// Re-evaluates the age of the sources' data, also when GeoZoneEnvironment::sourceSettings changed
    void updateValidity();

signals:
    /// The zones of the source are about to be replaced, or the source removed
    void sourceAboutToChange(GeoZoneSource *source);
    /// The zones of the source were replaced, or the source was removed from sources()
    void sourceChanged(GeoZoneSource *source);
    void sourceAdded(GeoZoneSource *source);    ///< A source added by addFile or addUrl was loaded, not emitted when feeds are refreshed
    void sourceAppended(GeoZoneSource *source); ///< The source was appended to sources(), before it is loaded
    void sourceRemoved(int index);              ///< The source at the index was removed from sources(), it is deleted later
    void loadFailed(const QString &key, const QString &message);
    /// The files addFiles added together were loaded
    /// @param failures File name and why it failed, for each file which failed
    void filesAdded(int addedCount, const QStringList &failures);
    void storageFailed(const QString &message);
    void outdatedDataFound(const QString &message);
    void busyChanged(bool busy);
    void progressChanged();
    void validityWarningChanged();  ///< Also when dataInvalid or the last pull changed

private:
    /// Shows when the feed is refreshed next, see GeoZoneSource::nextCheckText
    void _updateNextCheck(GeoZoneSource *source);
    void _updateNextChecks();
    void _prepareJob(GeoZoneLoader::Job &job) const;
    void _startLoad(GeoZoneLoader::Job job, LoadMode mode);
    void _applyLoad(const GeoZoneLoader::Job &job, const GeoZoneLoader::Result &loadResult);
    /// Counts the outcome of a load of files added together, see addFiles
    void _batchLoaded(const GeoZoneLoader::Job &job, const GeoZoneLoader::Result &loadResult);
    void _updateStoredEntry(const GeoZoneLoader::Job &job, const GeoZoneLoader::Result &loadResult);
    void _download(const QString &url, GeoZoneLoader::Request request);
    void _fetchFinished(GeoZoneFeedFetch *fetch, const GeoZoneFeedFetch::Result &result, GeoZoneLoader::Request request);
    /// Cancels the fetch or load of the source in progress
    /// @return Token of the fetch or load replacing it
    GeoZoneCancelToken _beginOperation(const QString &key);
    /// Forgets the token of a fetch or load which finished, if it is the source's current one
    void _endOperation(const QString &key, const GeoZoneCancelToken &token);
    void _cancelOperation(const QString &key);
    void _idle();
    void _setPending(int delta);
    void _saveIndex();
    /// Appends a source to the list, enabled as stored
    GeoZoneSource *_newSource(const QString &key, const QString &url, bool enabled = true);
    void _removeLegacyFileSource(const GeoZoneLoader::Job &job);
    void _sourceEnabledChanged(GeoZoneSource *source);
    void _reportStorageError(const QString &message);
    /// Sets the service of a source, forgetting its secret and token when the service sends them elsewhere
    void _setService(const QString &key, const GeoZoneService &service);
    void _updateCredentialsMissing(const QString &key);
    /// Downloads the feeds taking the area of interest again whose area doesn't cover it, and reports on those whose
    /// service can't answer the missions, see GeoZoneSource::areaShortfall
    void _checkAreas();
    /// @return true when the feed follows the area of interest and its area doesn't cover the surroundings of the vehicle
    bool _vehicleUncovered(const GeoZoneSource &source) const;

    /// @return Where the documents added are read into files, see addFiles
    QString _importDir() const;

    GeoZoneStore _store;
    GeoZoneSourceIndex _index;
    GeoZoneDownloader *_downloader = nullptr;
    QList<GeoZoneSource*> _sources;
    GeoZoneRefreshScheduler *_scheduler = nullptr;
    GeoZoneFeedCatalogueLoader *_feedCatalogue = nullptr;
    int _pendingCount = 0;
    QHash<QString, GeoZoneCancelToken> _operations; ///< Fetch or load in progress per source key, earlier ones were canceled
    QHash<QString, GeoZoneFeedFetch*> _fetches;     ///< Feeds being downloaded, by URL
    struct FileBatch {
        int pending = 0;
        int added = 0;
        QStringList failures;
    };
    QHash<quint32, FileBatch> _fileBatches;         ///< Files added together being loaded, see addFiles
    quint32 _lastBatchId = 0;
    QHash<QString, GeoZoneParser::Companions> _companions;  ///< Companion documents of the feeds by URL, see GeoZoneFormat::companionRequests
    GeoZoneServiceRegistry _services;   ///< Of the feeds requested from a service, with their secrets and tokens
    GeoZoneAreaOfInterest _areaOfInterest;
    bool _storageErrorReported = false;
    QString _validityWarning;
    bool _dataInvalid = false;
    QDateTime _lastPulledAt;
    QString _lastPulledText;
    bool _startupRefreshPending = false;
    bool _startupCheckPending = false;
    QString _packSigningKeyFile;
    QString _packPublisher;
    QList<GeoZonePackSignature::Publisher> _trustedPublishers;
};
