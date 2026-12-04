/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QSet>
#include <QtCore/QString>

#include "GeoZone.h"
#include "GeoZoneBox.h"

#include <cmath>
#include <optional>

class GeoZoneCatalog;
class GeoZonePolicy;

/// Approach and entry states of the zones around one vehicle. Each zone alerts once
/// when the vehicle comes near it, by distance or by its predicted entry, once more when its predicted entry becomes
/// imminent, and once when the vehicle enters it, with
/// hysteresis so that alerts don't repeat while the vehicle stays at a limit. States are kept by GeoZone::key, so
/// reloading a source doesn't repeat alerts. The approach distances cover at least minWarningTime at the vehicle's
/// speed, so a fast vehicle is warned in time also when its entry isn't predicted.
class GeoZoneAlertTracker
{
public:
    static constexpr double hysteresisDistance = 20;        ///< Meters to move away before an alert can repeat
    static constexpr double hysteresisTime = 5;             ///< Seconds added to the approach time while a zone is near
    static constexpr double minPredictionSpeed = 0.5;       ///< Meters per second below which entries aren't predicted
    /// Seconds of flight at the current speed within which a zone is always near: 5 s of warning for the pilot and
    /// the evaluation interval of 1 s
    static constexpr double minWarningTime = 6;
    static constexpr double minPathLength = 0.01;           ///< Meters below which a predicted path is a climb or descent in place
    static constexpr double terrainPreloadFactor = 2;       ///< Times the reach of the predicted path the terrain is looked up to
    static constexpr int terrainPreloadDirections = 8;      ///< Directions around the vehicle the terrain is looked up in

    /// Velocity over ground and vertical speed
    struct Velocity {
        double north = 0;   ///< Meters per second
        double east = 0;
        double up = 0;      ///< Meters per second, 0 when unknown
        bool valid = false;

        double groundSpeed() const { return std::hypot(north, east); }
    };

    /// When a zone is near, see GeoZoneSettings
    struct Limits {
        double distance = 0;            ///< Meters horizontally, at least minWarningTime at the ground speed
        double verticalDistance = 0;    ///< Meters vertically, at least minWarningTime at the vertical speed
        double time = 0;                ///< Seconds until the predicted entry, 0 to not predict entries
        double imminentTime = 0;        ///< Seconds until the predicted entry within which it is imminent, 0 for never
    };

    /// Zone near or around the vehicle
    struct Nearby {
        const GeoZone *zone = nullptr;
        bool inside = false;
        int distance = 0;       ///< Rounded meters
        int timeToEntry = -1;   ///< Rounded seconds until the vehicle enters at its current velocity, -1 when it doesn't

        friend bool operator==(const Nearby &, const Nearby &) = default;
    };

    /// Zone newly approached or entered
    struct Alert {
        const GeoZone *zone = nullptr;
        bool inside = false;            ///< Entered, otherwise approached
        bool imminent = false;          ///< Approached with its entry predicted within Limits::imminentTime
        /// Entered without crossing its boundary: the vehicle was inside it at the previous update already, when the
        /// zone didn't apply yet, so it became active, was loaded or changed, or its authorisation ended
        bool activated = false;
        double distance = 0;            ///< Meters to the zone, 0 inside
        double timeToEntry = qQNaN();   ///< Seconds until the predicted entry of an approach, NaN when not predicted
    };

    /// Where and when the vehicle enters a zone at its current velocity
    struct Entry {
        const GeoZone *zone = nullptr;
        double time = qQNaN();          ///< Seconds
        GeoZone::Position position;
    };

    struct Update {
        QList<Nearby> nearby;   ///< The most restrictive first, then those the vehicle is in, then the closest
        QList<Alert> alerts;    ///< The most restrictive first, entries before approaches
        std::optional<Entry> firstEntry;    ///< Earliest predicted entry into a nearby zone within the approach time
    };

    /// Updates the states of the zones accepted by the policy, usually GeoZonePolicy::alerts, for a position of the
    /// vehicle. Unknown altitudes are inside all vertical limits. With a valid velocity, zones the vehicle would enter
    /// within the approach time are near too.
    Update update(const GeoZoneCatalog &catalog, const GeoZonePolicy &policy, const GeoZone::Position &position, const Velocity &velocity, const Limits &limits);

    /// Forgets the states of zones by GeoZone::key, like zones whose data changed, so that they alert again. With
    /// asEntry, like for a withdrawn permit, a vehicle inside them is alerted as having entered them, not as their
    /// activation.
    void forget(const QSet<QString> &zoneKeys, bool asEntry = false);

    /// @return Area update() looks for zones in at the position, velocity and limits: around the position within the
    ///         approach distance and along the predicted path. The zones in it have their GeoZone::active brought up
    ///         to date before an update, so that the alerts follow their schedules. Invalid for an invalid position.
    static GeoZoneBox searchArea(const GeoZone::Position &position, const Velocity &velocity, const Limits &limits);

    /// @return Straight path from the position at the velocity for the seconds, with the terrain along it from
    ///         GeoZoneTerrain where it is loaded, unknown elsewhere
    static QList<GeoZone::Position> predictedPath(const GeoZone::Position &position, const Velocity &velocity, double seconds);
    /// @return Time and position where the predicted path covering the horizon at a constant speed enters the zone
    static std::optional<Entry> predictedEntry(const GeoZone *zone, const QList<GeoZone::Position> &path, double horizon);

    /// Looks up the terrain farther than the next predicted paths reach: along the velocity, and around the position
    /// for when the vehicle turns or starts to move, terrainPreloadFactor times as far as update() looks at the
    /// position, velocity and limits. GeoZoneTerrain starts loading the terrain it doesn't have when it is looked up,
    /// so called after each update() the terrain is loaded before a predicted path gets to it. Where it isn't, limits
    /// above ground don't bound the zones, and a zone the vehicle stays below or above alerts as approached until the
    /// terrain is there.
    static void preloadTerrain(const GeoZone::Position &position, const Velocity &velocity, const Limits &limits);

private:
    enum class State {
        Away,
        Near,
        Imminent,   ///< Near, with its entry predicted within the imminent time once
        Inside,
    };

    /// @return Meters within which a zone is near
    static double _distanceLimit(const Velocity &velocity, const Limits &limits);
    /// @return true when the entries into zones are predicted along the velocity
    static bool _predicts(const Velocity &velocity, const Limits &limits);

    QHash<QString, State> _states;  ///< Zones which are not Away by GeoZone::key
    QSet<QString> _entries;         ///< Zones forgotten to alert as entries until the next update, see forget()
    GeoZone::Position _previousPosition;    ///< Of the previous update, invalid before
};

/// Velocity of a vehicle estimated from its recent positions. A position the vehicle can't have flown to, like the
/// first fix after positions at 0/0 or a glitch of the receiver, isn't taken for a velocity: the estimate starts again
/// from it, since a huge velocity would put every zone in range near the vehicle.
class GeoZoneVelocityEstimator
{
public:
    static constexpr int windowMSecs = 3000;    ///< Positions over which the velocity is estimated
    static constexpr int minSpanMSecs = 500;    ///< Positions closer in time give no velocity
    static constexpr int minStepMSecs = 100;    ///< Positions closer in time aren't compared one to the next
    /// Meters per second beyond which a move between two positions is a jump, not a flight: over the ground, and up
    /// or down
    static constexpr double maxPlausibleSpeed = 100;
    static constexpr double maxPlausibleVerticalSpeed = 50;

    /// @return Velocity from the positions of the last windowMSecs, after adding the position: not valid before they
    ///         span minSpanMSecs, for an invalid position, which is left out, and after a jump
    GeoZoneAlertTracker::Velocity add(qint64 msecs, const GeoZone::Position &position);

private:
    struct Sample {
        qint64 msecs = 0;
        GeoZone::Position position;
    };

    QList<Sample> _samples;     ///< Oldest first
};

/// Volume of a zone above or below a position
struct GeoZoneVerticalBand
{
    const GeoZone *zone = nullptr;
    double floor = qQNaN();     ///< Meters AMSL, NaN when the zone extends to the ground or the limit is unknown
    double ceiling = qQNaN();   ///< Meters AMSL, NaN without a ceiling or when the limit is unknown

    friend bool operator==(const GeoZoneVerticalBand &a, const GeoZoneVerticalBand &b)
    {
        const auto same = [](double x, double y) { return (x == y) || (std::isnan(x) && std::isnan(y)); };
        return (a.zone == b.zone) && same(a.floor, b.floor) && same(a.ceiling, b.ceiling);
    }

    /// @return Volumes of the zones accepted by the policy whose horizontal projection contains the position
    static QList<GeoZoneVerticalBand> at(const GeoZoneCatalog &catalog, const GeoZonePolicy &policy, const GeoZone::Position &position);
};
