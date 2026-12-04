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
#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QMutex>
#include <QtCore/QSharedPointer>
#include <QtCore/QRectF>
#include <QtCore/QStringList>
#include <QtCore/QTime>
#include <QtPositioning/QGeoCircle>
#include <QtPositioning/QGeoCoordinate>
#include <QtPositioning/QGeoRectangle>

#include <cmath>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

#include "GeoZoneBox.h"
#include "GeoZoneGeometry.h"
#include "GeoZoneSchedule.h"

/// Text naming the source of zones with the date of its data, like "Name (issued 2026-08-13)". The zones of one load
/// of a source share it, so that it follows the source when a download confirms them current, also for the zones
/// listing the source among their GeoZone::otherSources. Written by the source on the GUI thread, read from any
/// thread.
class GeoZoneSourceLabel
{
    Q_DISABLE_COPY_MOVE(GeoZoneSourceLabel)

public:
    explicit GeoZoneSourceLabel(const QString &text = QString()) : _text(text) {}

    QString text() const;
    void setText(const QString &text);

private:
    mutable QMutex _mutex;
    QString _text;  ///< Guarded by _mutex
};

/// A UAS geographical zone loaded from a geozone source. Zones are plain objects owned by their source through
/// shared pointers, QML gets GeoZoneInfo values describing them. The class is a gadget for its enums.
class GeoZone : public QEnableSharedFromThis<GeoZone>
{
    Q_GADGET
    Q_DISABLE_COPY_MOVE(GeoZone)

public:
    /// Plan files and the parse cache keep the values and QML uses them: they must not change. Unknown stays the
    /// last, which the readers of the cache check against.
    enum Restriction : int {
        Prohibited = 0,
        ReqAuthorisation = 1,
        Conditional = 2,
        NoRestriction = 3,
        USpace = 4,
        Unknown = 5,
    };
    Q_ENUM(Restriction)

    /// Datum of a vertical limit
    enum class VerticalReference {
        Unknown,        ///< Missing or unsupported, the limit can't be compared
        Ground,         ///< AGL or SFC
        MeanSeaLevel,   ///< AMSL or MSL
        Ellipsoid,      ///< WGS84
        FlightLevel,    ///< STD, pressure altitude converted with the QNH, see GeoZoneVertical::pressureAltitudeToAMSL
    };

    /// Altitude of a position relative to the vertical limits of a volume
    enum class VerticalPosition {
        Below,          ///< Under the floor
        Inside,         ///< Between the limits, or not comparable with them
        Above,          ///< Over the ceiling
    };

    /// Unclosed polygon boundary, x is longitude and y latitude in degrees. Much smaller than QGeoCoordinate vertices.
    /// The rings of a zone are continuous across the antimeridian, so their longitudes can exceed 180 degrees.
    using Ring = QList<QPointF>;

    static Ring toRing(const QList<QGeoCoordinate> &coordinates);
    static QList<QGeoCoordinate> toCoordinates(const Ring &ring);
    static QGeoCoordinate toCoordinate(const QPointF &vertex) { return QGeoCoordinate(vertex.y(), std::remainder(vertex.x(), 360.0)); }

    /// Horizontal projection plus vertical limits of one airspace volume of a zone
    struct Volume {
        bool isCircle = false;
        QList<Ring> rings;                  ///< Polygon only: [0] is the outer boundary, others are holes
        QGeoCoordinate center;              ///< Circle only
        double radius = 0;                  ///< Circle only, meters
        double lowerLimit = qQNaN();        ///< As published, in feet when \c feet is set. NaN when not specified.
        double upperLimit = qQNaN();
        VerticalReference lowerReference = VerticalReference::Unknown;
        VerticalReference upperReference = VerticalReference::Unknown;
        QString lowerReferenceCode;         ///< As published, for display
        QString upperReferenceCode;
        bool feet = false;

        /// Sets the references from the published codes
        void setReferences(const QString &lowerCode, const QString &upperCode);

        /// @return true if a limit is a flight level, whose height above mean sea level is approximated from the
        ///         QNH of GeoZoneEnvironment when it is compared or shown
        bool approximateLimits() const { return (lowerReference == VerticalReference::FlightLevel) || (upperReference == VerticalReference::FlightLevel); }

        /// Of the outer ring or the circle, invalid without them
        GeoZoneBox boundingBox() const;

        /// Binary serialization of the volume as parsed, see GeoZoneDataStream. Fields added to it must be serialized
        /// too.
        friend QDataStream &operator<<(QDataStream &stream, const Volume &volume);
        friend QDataStream &operator>>(QDataStream &stream, Volume &volume);
    };

    /// Horizontal position with optional altitudes
    struct Position {
        QGeoCoordinate coordinate;
        double altitudeAMSL = qQNaN();  ///< NaN when unknown
        double terrainAMSL = qQNaN();   ///< Ground elevation for limits relative to the ground, NaN when unknown
    };

    using DailyPeriod = GeoZoneSchedule::DailyPeriod;
    using TimePeriod = GeoZoneSchedule::TimePeriod;

    struct Data {
        QString identifier;
        QString country;
        QString name;
        QString restrictionCode;    ///< Restriction/type value as published
        Restriction restriction = Unknown;
        QStringList reasons;
        QString otherReasonInfo;
        QString restrictionConditions;
        QString message;
        QStringList authorities;    ///< One human readable line per zone authority
        QString notificationAuthority;  ///< Name or contact of the authority to notify, may be empty
        qint64 notificationLeadSecs = -1;   ///< How long before a flight the authority must be notified, 0 when the
                                            ///< zone publishes no notice period, -1 when it names no authority to notify
        bool authorisationAuthority = false;    ///< The zone names an authority which authorises flights in it
        QList<TimePeriod> applicability;
        QList<Volume> volumes;
        QString uSpaceClass;            ///< ED-269/ED-318 U-space classification, as published
        QString regulationExemption;    ///< ED-269/ED-318 YES or NO, as published
        QStringList extendedProperties; ///< Publisher specific properties, one "name: value" line each
        QStringList issues;             ///< Problems found while reading the zone, translated, like an unknown unit
        QByteArray contentHash;         ///< Of the published feature, to recognize changed zones when a source reloads

        /// Binary serialization of the zone as parsed, see GeoZoneDataStream. Fields added above must be serialized
        /// too.
        friend QDataStream &operator<<(QDataStream &stream, const Data &data);
        friend QDataStream &operator>>(QDataStream &stream, Data &data);
    };

    explicit GeoZone(const Data &data);

    const Data &data() const { return _data; }

    QString identifier() const { return _data.identifier; }
    QString name() const { return _data.name; }
    QString displayName() const { return _data.name.isEmpty() ? _data.identifier : _data.name; }
    QString country() const { return _data.country; }
    Restriction restriction() const { return _data.restriction; }
    QString restrictionConditions() const { return _data.restrictionConditions; }
    QString message() const { return _data.message; }
    QString authorityText() const { return _data.authorities.join(QStringLiteral("\n")); }
    QString uSpaceClass() const { return _data.uSpaceClass; }
    QString extendedPropertiesText() const { return _data.extendedProperties.join(QStringLiteral("\n")); }
    QString issuesText() const { return _data.issues.join(QStringLiteral("\n")); }

    /// @return true if the heights of some limits are approximate, see Volume::approximateLimits
    bool approximateLimits() const;
    QGeoCoordinate center() const { return _box.center(); }
    /// Bounds of all volumes, which may cross the antimeridian
    const GeoZoneBox &box() const { return _box; }
    /// Same as box, for QML and maps
    QGeoRectangle boundingBox() const { return _box.toRectangle(); }
    bool active() const { return _active.load(std::memory_order_relaxed); }
    QString sourceKey() const { return _sourceKey; }
    /// @return Names the source with the date of its data, as it is now, see GeoZoneSourceLabel. From any thread.
    QString sourceText() const { return _sourceLabel ? _sourceLabel->text() : QString(); }
    const QSharedPointer<const GeoZoneSourceLabel> &sourceLabel() const { return _sourceLabel; }
    /// Set by the source before the zone is published, and not changed after: the source changes the text of the
    /// label it shares with its zones instead
    void setSourceKey(const QString &sourceKey);
    void setSourceLabel(const QSharedPointer<const GeoZoneSourceLabel> &label);
    /// Sets a label of the zone's own with the text, for zones without a source keeping it current
    void setSourceText(const QString &sourceText);

    /// Another source publishing the same zone, see otherSources
    struct OtherSource {
        QString key;
        QSharedPointer<const GeoZoneSourceLabel> label;    ///< Of the zone of that source which was left out
        /// @return See sourceText, as it is now
        QString text() const { return label ? label->text() : QString(); }
        friend bool operator==(const OtherSource &, const OtherSource &) = default;
    };
    /// Other sources publishing the same zone with the same content, which GeoZoneCatalog keeps once from this zone's
    /// source. Set by GeoZoneCatalog::rebuild, may be read from any thread.
    QList<OtherSource> otherSources() const;
    void setOtherSources(const QList<OtherSource> &sources);
    /// @return Number of sources publishing the zone: its own and otherSources
    int sourceCount() const { return 1 + _otherSourceCount.load(std::memory_order_relaxed); }
    /// @return true if the zone is from the source, or one of otherSources
    bool fromSource(const QString &sourceKey) const;

    /// @return Identifies the zone among all zones and across reloads of its source: the source key, identifier, name
    ///         and restriction. Zones of a source with the same ones, like the parts of a restriction published as
    ///         features of their own, are told apart by an ordinal the second and later ones get appended, see
    ///         disambiguateKeys. Keys are kept in plans, authorisations and the alert log.
    const QString &key() const { return _key; }
    /// Makes the keys of the zones of one source unique, once the source set its key on them and before it publishes
    /// them. Of zones with the same key, the first keeps it and the others get their ordinal appended, from 2. They
    /// are ordered by their content hashes, then as listed, so that the keys don't depend on the order the source
    /// lists its zones in and stay with their zones over reloads while these zones don't change.
    static void disambiguateKeys(const QList<GeoZone*> &zones);

    /// Re-evaluates the active state against the specified UTC time
    /// @return true if the state changed
    bool updateActive(const QDateTime &now);

    /// @return true if the zone applies at the specified time. Daylight events are computed at the zone center.
    bool isActiveAt(const QDateTime &dateTime) const;

    /// @return true if the zone applies at any time between start and end inclusive
    bool isActiveDuring(const QDateTime &start, const QDateTime &end) const;

    /// @return true if the zone applies at every time between start and end inclusive, see
    ///         GeoZoneSchedule::isActiveThroughout
    bool isActiveThroughout(const QDateTime &start, const QDateTime &end) const;

    /// @return true if the schedule can't be fully evaluated, like daily periods from or to an unknown daylight event,
    ///         which are then taken from the start or to the end of the day, so the zone is assumed active longer
    bool scheduleAssumed() const { return _scheduleAssumed; }

    /// Outer boundaries of all polygon volumes, clockwise and without duplicates. Holes are dropped
    /// so that excluding these polygons is always conservative.
    /// @param simplifyTolerance Meters. When positive, polygons are reduced to fewer vertices which still enclose
    ///                          the zone, see GeoZoneGeometry::simplifyOutward. The tolerance is rounded to
    ///                          simplifiedCacheResolution, and the results of the last simplifiedCacheSize tolerances
    ///                          are cached.
    QList<QList<QGeoCoordinate>> exclusionPolygons(double simplifyTolerance = 0) const;
    static constexpr double simplifiedCacheResolution = 0.1;   ///< Meters
    static constexpr qsizetype simplifiedCacheSize = 4;

    /// Circle volumes without duplicates
    QList<QGeoCircle> exclusionCircles() const;

    /// @return true if the position is inside a volume. Unknown altitudes are inside all vertical limits. An invalid
    ///         coordinate is in no zone: contains, volumeContains and distanceTo agree on it.
    bool contains(const Position &position) const;
    bool contains(const QGeoCoordinate &coordinate) const { return contains(Position{ coordinate }); }

    /// @return Horizontal distance in meters from the position to the closest volume whose vertical limits are
    ///         within verticalMargin meters of the position's altitude. 0 when inside, infinity without such a volume
    ///         or for an invalid coordinate.
    /// @param maxDistance Polygons farther than this may be skipped, the result is then larger than maxDistance
    double distanceTo(const Position &position, double verticalMargin = 0, double maxDistance = qInf()) const;
    double distanceTo(const QGeoCoordinate &coordinate) const { return distanceTo(Position{ coordinate }); }

    /// Where a path enters a zone
    struct PathEntry {
        qsizetype segment = 0;  ///< From path[segment] towards path[segment + 1]
        double fraction = 0;    ///< Along the segment, 0 at its start. 0 at the first position when it is inside.
        Position position;      ///< Interpolated entry position
    };

    /// @return First position of the path inside a volume, horizontally and between its vertical limits, nothing
    ///         when the path doesn't enter the zone. The path follows the great circles between the positions, see
    ///         horizontalIntervals, and altitudes and terrain elevations are interpolated linearly between them, so
    ///         paths following terrain need a position at each terrain sample.
    std::optional<PathEntry> pathEntry(const QList<Position> &path) const;

    /// @return true if the path enters a volume, see pathEntry
    bool intersectsPath(const QList<Position> &path) const { return pathEntry(path).has_value(); }
    bool intersectsPath(const QList<QGeoCoordinate> &path) const;

    /// Area flown over by a mission item, like a survey polygon, with the range of its altitudes
    struct Area {
        QList<QGeoCoordinate> polygon;  ///< Unclosed
        GeoZone::Position lowest;       ///< Lowest altitude, with the highest terrain for limits above ground
        GeoZone::Position highest;      ///< Highest altitude, with the lowest terrain
    };

    /// @return true if the area overlaps a volume horizontally and vertically
    bool intersectsArea(const Area &area) const;

    /// @return true if the coordinate is inside the horizontal projection of the volume at the index, false for an
    ///         invalid coordinate
    bool volumeContains(qsizetype volumeIndex, const QGeoCoordinate &coordinate) const;

    /// @return Fractions of the great circle between the coordinates, which vehicles fly along, inside the horizontal
    ///         projection of the volume at the index, ordered and with touching intervals merged. The boundary is
    ///         inside, so a segment touching it has an empty interval there. Long segments are checked in pieces
    ///         straight in latitude and longitude within GeoZoneGeometry::kPathGreatCircleToleranceMeters of the great
    ///         circle, see GeoZoneGeometry::greatCircleFractions. The segment takes the shorter way, which may cross the
    ///         antimeridian.
    QList<GeoZoneGeometry::Interval> horizontalIntervals(qsizetype volumeIndex, const QGeoCoordinate &from, const QGeoCoordinate &to) const;

    static VerticalReference verticalReferenceFromString(const QString &reference);
    static Restriction restrictionFromString(const QString &restriction);

    /// @return 0 for the most restrictive zones, increasing for less restrictive ones
    static int restrictionSeverity(Restriction restriction);

private:
    /// Polygon volumes projected around the zone center, so that queries don't project them again
    struct Projected {
        explicit Projected(const QGeoCoordinate &origin) : projection(origin) {}
        GeoZoneGeometry::LocalProjection projection;
        QList<QList<QList<QPointF>>> volumeRings;   ///< In meters, empty for circles
    };
    /// Made on first use, from any thread, since most zones are never queried
    const Projected &_projected() const;
    /// @return Fractions of the straight segment between the coordinates inside the volume, see horizontalIntervals
    QList<GeoZoneGeometry::Interval> _straightIntervals(qsizetype volumeIndex, const QGeoCoordinate &from, const QGeoCoordinate &to) const;
    /// The great circle between two coordinates as the pieces straight in latitude and longitude which the queries
    /// check for it, see horizontalIntervals. The same for all volumes and zones.
    struct GreatCirclePieces {
        QList<double> fractions;            ///< Of the great circle at the ends of the pieces, from 0 to 1
        QList<QGeoCoordinate> coordinates;  ///< There
    };
    static GreatCirclePieces _greatCirclePieces(const QGeoCoordinate &from, const QGeoCoordinate &to);
    /// @return Fractions of the great circle of the pieces inside the volume, see horizontalIntervals
    QList<GeoZoneGeometry::Interval> _pieceIntervals(qsizetype volumeIndex, const GreatCirclePieces &pieces) const;

    const Data _data;
    QList<GeoZoneBox> _volumeBoxes; ///< Outer ring extents of the polygon volumes, invalid for circles
    GeoZoneBox _box;
    std::atomic<bool> _active = true;   ///< Updated on the GUI thread, read by checks on worker threads
    bool _scheduleAssumed = false;
    QString _sourceKey;
    QSharedPointer<const GeoZoneSourceLabel> _sourceLabel;
    QString _key;
    mutable QMutex _otherSourcesMutex;
    QList<OtherSource> _otherSources;               ///< Guarded by _otherSourcesMutex
    std::atomic<int> _otherSourceCount = 0;
    mutable QMutex _simplifiedMutex;
    /// By tolerance in units of simplifiedCacheResolution, the most recently used first, guarded by _simplifiedMutex
    mutable QList<std::pair<qint64, QList<QList<QGeoCoordinate>>>> _simplifiedPolygons;
    mutable std::once_flag _projectedOnce;
    mutable std::unique_ptr<const Projected> _projectedData;
};
