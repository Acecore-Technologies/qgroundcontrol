/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtPositioning/QGeoRectangle>

#include "GeoZone.h"
#include "GeoZoneCatalog.h"
#include "GeoZoneProviders.h"
#include "GeoZoneSettings.h"
#include "GeoZoneSourceRepository.h"

Q_DECLARE_LOGGING_CATEGORY(GeoZoneManagerLog)

class GeoZoneDisplay;
class GeoZoneOperatorZones;
class GeoZonePlanning;
class GeoZoneShape;
class GeoZoneSource;
class QmlObjectListModel;
class QTimer;
class Vehicle;

/// UAS geographical zones of the sources of GeoZoneSourceRepository, for display on the maps, mission checks, flight
/// alerts and conversion to GeoFence exclusion areas, with the queries they use.
class GeoZoneManager : public QObject
{
    Q_OBJECT
    Q_MOC_INCLUDE("QmlObjectListModel.h")
    Q_MOC_INCLUDE("GeoZoneSource.h")
    Q_MOC_INCLUDE("GeoZoneDisplay.h")
    Q_MOC_INCLUDE("GeoZonePlanning.h")
    Q_MOC_INCLUDE("GeoZoneOperatorZones.h")

    Q_PROPERTY(int                  zoneCount           READ zoneCount          NOTIFY zoneCountChanged FINAL)            ///< Zones of all sources, those several publish alike once
    Q_PROPERTY(QmlObjectListModel*  sources             READ sources            CONSTANT FINAL)                           ///< GeoZoneSource objects
    Q_PROPERTY(GeoZoneDisplay*      display             READ display            CONSTANT FINAL)                           ///< Which zones the maps draw
    Q_PROPERTY(GeoZonePlanning*     planning            READ planning           CONSTANT FINAL)                           ///< Planned flight start and authorisations for mission checks
    Q_PROPERTY(GeoZoneOperatorZones* operatorZones      READ operatorZones      CONSTANT FINAL)                           ///< The zones the operator draws in the Plan view
    Q_PROPERTY(GeoZoneSettings*     settings            READ settings           CONSTANT FINAL)
    Q_PROPERTY(QGeoRectangle        boundingBox         READ boundingBox        NOTIFY boundingBoxChanged FINAL)                ///< Bounding box of all zones
    Q_PROPERTY(int                  disabledSourceCount READ disabledSourceCount NOTIFY zoneCountChanged FINAL)           ///< Sources whose zones are left out
    Q_PROPERTY(GeoZoneSourceRepository* repository      READ repository         CONSTANT FINAL)                           ///< Adds, loads, refreshes and removes the sources
    Q_PROPERTY(QStringList          fileDialogFilters   READ fileDialogFilters  CONSTANT FINAL)
    /// Geozone files are picked with the system file picker, in any folder, see GeoZoneDocuments::systemPicker
    Q_PROPERTY(bool                 systemFilePicker    READ systemFilePicker   CONSTANT FINAL)
    Q_PROPERTY(QVariantList         feedPresets         READ feedPresets        NOTIFY feedCatalogueChanged FINAL)  ///< See GeoZoneProviders::feedPresets
    Q_PROPERTY(QVariantList         areaProviders       READ areaProviders      NOTIFY feedCatalogueChanged FINAL)  ///< See areaProviders()
    Q_PROPERTY(QVariantList         serviceTemplates    READ serviceTemplates   NOTIFY feedCatalogueChanged FINAL)  ///< Of the service form, see GeoZoneProviders::serviceTemplateList
    Q_PROPERTY(bool                 packSigningAvailable READ packSigningAvailable CONSTANT FINAL)  ///< The build can sign packs and check their signatures
    Q_PROPERTY(QString              packPublicKey       READ packPublicKey      NOTIFY packSigningChanged FINAL)   ///< Base64 public key of the pack signing key, empty without
    Q_PROPERTY(QString              packKeyId           READ packKeyId          NOTIFY packSigningChanged FINAL)   ///< See GeoZonePackSignature::keyId
    Q_PROPERTY(QVariantList         trustedPublishers   READ trustedPublishers  NOTIFY trustedPublishersChanged FINAL) ///< Maps with name, publicKey (base64) and keyId
    Q_PROPERTY(QString              trustedPublishersWarning READ trustedPublishersWarning NOTIFY trustedPublishersChanged FINAL) ///< The trusted publishers kept in the settings can't all be read, empty otherwise, see discardUnreadablePublishers
    Q_PROPERTY(int                  mergedZoneCount     READ mergedZoneCount    NOTIFY zoneCountChanged FINAL)        ///< Zones left out of zoneCount since an earlier source publishes them alike, see GeoZoneCatalog
    Q_PROPERTY(QString              sourceNote          READ sourceNote         NOTIFY sourceNoteChanged FINAL)       ///< About the source the user added last, like most of its zones being loaded from another source already, empty without

public:
    static constexpr int maxLabelCount = 200;           ///< Limits the number of label items created on a map
    static constexpr double sharedSourceFraction = 0.8; ///< Of the zones of an added source loaded from another source already, above which sourceNote tells

    /// @param storageDir Directory in which copies of the sources are kept. Empty for the default application data location.
    explicit GeoZoneManager(const QString &storageDir = QString(), QObject *parent = nullptr);
    ~GeoZoneManager();

    static GeoZoneManager *instance();

    /// Loads the stored sources in the background, then downloads outdated feeds, warns about outdated data
    /// and refreshes feeds periodically
    void init();
    /// Follows whether the network is up with QNetworkInformation, so that feeds missed while offline are refreshed as
    /// soon as it is back, see GeoZoneSourceRepository::setNetwork. Without a backend telling it, refreshes are tried.
    void watchNetwork();

    /// Downloads a feed from a service taking credentials, an ED-318 query or the area of interest, see
    /// GeoZoneSourceRepository::addService
    /// @param service Fields of GeoZoneService::toVariantMap
    /// @param secret API key, token, password or client secret, kept by GeoZoneCredentials, the one kept when empty
    /// @param confirmedOrigins The other servers of serviceOtherOrigins the user was shown and confirmed. The service is
    ///                         refused when it sends requests to another one, like after its addresses were edited.
    Q_INVOKABLE void addService(const QString &url, const QVariantMap &service, const QString &secret, const QStringList &confirmedOrigins)
    {
        _repository->addService(url, GeoZoneService::fromVariantMap(service), secret, confirmedOrigins);
    }
    /// Like addService for callers which don't show the other servers, not callable from QML
    /// @param allowOtherOrigins All other servers of the service count as confirmed
    void addService(const QString &url, const QVariantMap &service, const QString &secret, bool allowOtherOrigins = false)
    {
        _repository->addService(url, GeoZoneService::fromVariantMap(service), secret, allowOtherOrigins);
    }

    /// @return Origins of the token and SHA-256 URLs of the service which aren't the feed's, which the user confirms
    ///         before addService, see GeoZoneService::otherOrigins
    Q_INVOKABLE QStringList serviceOtherOrigins(const QString &url, const QVariantMap &service) const
    {
        return GeoZoneService::fromVariantMap(service).otherOrigins(url.trimmed());
    }

    /// @return Fields of GeoZoneService::toVariantMap of the service form: the template at the index of serviceTemplates
    ///         with the fields of the form, see GeoZoneService::toForm
    Q_INVOKABLE QVariantMap serviceFromForm(int templateIndex, const QVariantMap &form) const
    {
        return GeoZoneProviders::serviceFromForm(templateIndex, form).toVariantMap();
    }

    /// Writes an offline pack of the sources, see GeoZonePack. fileOperationFinished tells the outcome.
    /// @param keys Of the sources, those turned on when empty
    Q_INVOKABLE bool exportPack(const QString &fileName, const QStringList &keys = QStringList());
    /// Imports the sources of an offline pack, loaded in the background. fileOperationFinished tells the outcome and
    /// how the pack is signed.
    Q_INVOKABLE bool importPack(const QString &fileName);
    /// Imports several packs like importPack, fileOperationFinished telling the outcome of all of them at once
    /// @return false when a pack can't be read
    Q_INVOKABLE bool importPacks(const QStringList &fileNames);

    /// Trusts the signed packs of a publisher, see GeoZoneSettings::trustedPackPublishers
    /// @param publicKey Ed25519 public key, see GeoZonePackSignature::parsePublicKey
    /// @return false when the key isn't valid, fileOperationFinished then tells why
    Q_INVOKABLE bool trustPublisher(const QString &name, const QString &publicKey);
    /// No longer trusts the publisher with the base64 public key
    Q_INVOKABLE void distrustPublisher(const QString &publicKey);
    /// Keeps only the trusted publishers which can be read in the settings. While trustedPublishersWarning tells that
    /// some can't, trustPublisher and distrustPublisher leave the setting as it is and fileOperationFinished tells why.
    Q_INVOKABLE void discardUnreadablePublishers();
    /// Trusts the publisher of the pack a source was imported from, with the name the pack gives
    /// @return false unless the source has an untrusted pack signature, see GeoZoneSource::untrustedPack
    Q_INVOKABLE bool trustSourcePublisher(const QString &sourceKey);
    /// Writes a new Ed25519 private key to sign packs with, and selects it. fileOperationFinished tells the outcome.
    Q_INVOKABLE bool createSigningKey(const QString &fileName);

    /// @return Zones shown on maps whose horizontal projection contains the coordinate at any altitude, the most
    ///         restrictive and active first
    Q_INVOKABLE QVariantList zonesAt(const QGeoCoordinate &coordinate) const;

    /// @return Zones whose name or identifier contains the text, ignoring case, limited to maxResults. Names
    ///         starting with the text come first, then the most restrictive.
    Q_INVOKABLE QVariantList searchZones(const QString &text, int maxResults = 50) const;

    /// Asks the visible map to show the zone and its details
    Q_INVOKABLE void showZone(const QVariant &zone);

    int zoneCount() const { return static_cast<int>(_catalog.zones().count()); }
    int mergedZoneCount() const { return _catalog.mergedZoneCount(); }
    QString sourceNote() const { return _sourceNote; }
    /// Dismisses sourceNote
    Q_INVOKABLE void clearSourceNote();
    /// Zones of all sources, in the order of the sources, those several publish alike once, see GeoZoneCatalog
    const QList<GeoZone*> &zoneList() const { return _catalog.zones(); }
    /// Zones of all sources with their spatial index
    const GeoZoneCatalog &catalog() const { return _catalog; }
    /// Re-evaluates GeoZone::active now for the zones whose bounding box intersects the area, notifying
    /// activeZonesChanged. The flight alerts do it around their vehicles at each evaluation, so that the alerts and
    /// the map there follow the schedules of the zones to the second. All zones are re-evaluated every minute.
    /// @return true when a zone became active or inactive
    bool updateActive(const GeoZoneBox &area);
    QmlObjectListModel *sources() const { return _sources; }
    GeoZoneSourceRepository *repository() const { return _repository; }
    GeoZoneDisplay *display() const { return _display; }
    GeoZonePlanning *planning() const { return _planning; }
    GeoZoneOperatorZones *operatorZones() const { return _operatorZones; }
    static GeoZoneSettings *settings() { return GeoZoneSettings::instance(); }
    /// Polygons and circles of all zones for map display
    const QList<GeoZoneShape*> &shapes() const { return _catalog.shapes(); }
    /// @return Shapes of the zones whose bounding box intersects the bounds in degrees
    QList<const GeoZoneShape*> shapesInArea(double south, double west, double north, double east) const { return _catalog.shapesInArea(south, west, north, east); }
    QGeoRectangle boundingBox() const { return _catalog.boundingBox(); }
    int disabledSourceCount() const;
    QStringList fileDialogFilters() const;
    bool systemFilePicker() const;
    static QVariantList feedPresets() { return GeoZoneProviders::feedPresets(); }
    /// See GeoZoneProviders::areaProviders
    static QVariantList areaProviders() { return GeoZoneProviders::areaProviders(); }
    static QVariantList serviceTemplates() { return GeoZoneProviders::serviceTemplateList(); }
    static bool packSigningAvailable() { return GeoZonePackSignature::available(); }
    QString packPublicKey() const;
    QString packKeyId() const;
    QVariantList trustedPublishers() const;
    QString trustedPublishersWarning() const { return _trustedPublishersWarning; }
    /// Adds a feed downloading the zones of the provider in the area, like the area of a map, which is then kept for
    /// offline use and refreshed like other feeds. loadFailed is emitted when the area is too large.
    Q_INVOKABLE bool addArea(const QString &provider, const QGeoRectangle &area);
    /// @return true when a source downloaded the zones of the provider in the whole area, see GeoZoneProviders::areaDownloaded
    Q_INVOKABLE bool areaDownloaded(const QString &provider, const QGeoRectangle &area) const;
    /// Takes the visible region of the map shown as part of the area of interest of the services, a second after it
    /// stops moving, see GeoZoneSourceRepository::setViewArea. Maps call it while they are visible.
    Q_INVOKABLE void setMapView(const QGeoRectangle &view);
    static constexpr int mapViewDelayMSecs = 1000;

signals:
    /// The zones and shapes of the source are about to be deleted, because it is reloaded or removed
    void zonesAboutToChange(GeoZoneSource *source);
    /// The zones of the source changed, zones() and the queries include them unless it was removed. The source is
    /// null when the vertical limits of all zones changed, after a new QNH converts their flight levels differently.
    void zonesChanged(GeoZoneSource *source);
    void boundingBoxChanged();
    void showZoneRequested(const QVariant &zone);   ///< GeoZoneInfo
    void zoneCountChanged();
    /// Zones became active or inactive with the time, see GeoZone::active
    void activeZonesChanged();
    void sourceAdded(GeoZoneSource *source);    ///< A source added by addFile or addUrl was loaded, not emitted when feeds are refreshed
    void loadFailed(const QString &key, const QString &message);   ///< Loading or downloading a source requested by the user failed
    void storageFailed(const QString &message); ///< Stored copies can't be read or written, emitted once per session
    void outdatedDataFound(const QString &message); ///< Some sources have outdated data after the startup refresh, which the indicator shows from GeoZoneSourceRepository::validityWarning
    void fileOperationFinished(bool success, const QString &message);  ///< An export or import the user asked for finished
    void packSigningChanged();
    void trustedPublishersChanged();
    void sourceNoteChanged();
    void feedCatalogueChanged();    ///< The feeds, area providers and service templates of the catalogue changed

private slots:
    void _updateActive();

private:
    void _endZonesChange(GeoZoneSource *source);
    /// Sets sourceNote when most zones of the source the user added are loaded from another source already
    void _noteSharedZones(GeoZoneSource *source);
    /// Applies the pack signing settings to the repository
    void _updatePackSigning();
    void _filesAdded(int addedCount, const QStringList &failures);
    /// @return false when the pack can't be read, message tells the outcome
    /// @param complete Set to false when sources were left out or the pack can't be read
    bool _importPack(const QString &fileName, QString &message, bool &complete);
    void _updateTrustedPublishers();
    /// @return false, with fileOperationFinished telling why, when the trusted publishers of the settings couldn't all
    ///         be read, so that writing those read would drop the others
    bool _trustedPublishersWritable();
    /// @return The public key of the pack signing key, empty without
    QByteArray _packPublicKey() const;
    void _activeVehicleChanged(Vehicle *vehicle);

    QmlObjectListModel *_sources = nullptr;     ///< The sources of the repository for QML, deleted before them
    GeoZoneSourceRepository *_repository = nullptr;
    GeoZoneDisplay *_display = nullptr;
    GeoZonePlanning *_planning = nullptr;
    GeoZoneOperatorZones *_operatorZones = nullptr;
    GeoZoneCatalog _catalog;
    QTimer *_activeTimer = nullptr;
    QTimer *_mapViewTimer = nullptr;
    QGeoRectangle _mapView;     ///< Waiting for _mapViewTimer
    QMetaObject::Connection _vehicleConnection;
    QString _sourceNote;
    QString _sourceNoteKey;     ///< Of the source sourceNote is about
    QString _trustedPublishersWarning;

    static constexpr int _activeUpdateIntervalMSecs = 60 * 1000;
};
