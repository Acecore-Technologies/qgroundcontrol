/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "GeoZoneAlertTracker.h"
#include "GeoZoneCatalog.h"
#include "GeoZonePolicy.h"
#include "GeoZoneTerrain.h"
#include "GeoZoneVertical.h"

#include <QtCore/QSet>
#include <QtCore/QtMath>
#include <QtPositioning/QGeoCircle>

#include <algorithm>
#include <limits>

GeoZoneAlertTracker::Update GeoZoneAlertTracker::update(const GeoZoneCatalog &catalog, const GeoZonePolicy &policy, const GeoZone::Position &position, const Velocity &velocity, const Limits &limits)
{
    Update update;
    if (!position.coordinate.isValid()) {
        return update;
    }

    const double distanceLimit = _distanceLimit(velocity, limits);
    const double verticalLimit = velocity.valid ? (std::max)(limits.verticalDistance, std::abs(velocity.up) * minWarningTime) : limits.verticalDistance;

    const GeoZoneBox area = searchArea(position, velocity, limits);
    // Zones the vehicle would enter at its velocity within the approach time are near too
    const bool predict = _predicts(velocity, limits);
    const double horizon = limits.time + hysteresisTime;
    QList<GeoZone::Position> ahead;
    if (predict) {
        ahead = predictedPath(position, velocity, horizon);
    }

    QSet<QString> nearbyZones;
    for (const GeoZone *zone : catalog.zonesInArea(area, policy)) {
        // Authorised within an area or below a ceiling the vehicle is in
        if (policy.authorisedAt(zone, position)) {
            continue;
        }
        const QString &key = zone->key();
        const State previous = _states.value(key, State::Away);
        const double nearLimit = distanceLimit + ((previous != State::Away) ? hysteresisDistance : 0);
        // The approach margin includes the inside margin, so a zone which isn't near isn't entered either
        const double nearDistance = zone->distanceTo(position, verticalLimit + ((previous != State::Away) ? hysteresisDistance : 0), nearLimit);
        const bool nearByDistance = (nearDistance <= nearLimit);
        double insideDistance = qInf();
        if (nearByDistance) {
            insideDistance = zone->distanceTo(position, (previous == State::Inside) ? hysteresisDistance : 0, hysteresisDistance);
        }
        const bool inside = (insideDistance <= 0) || ((previous == State::Inside) && (insideDistance <= hysteresisDistance));

        std::optional<Entry> entry;
        if (!inside && predict) {
            entry = predictedEntry(zone, ahead, horizon);
        }
        const double entryTime = entry ? entry->time : qQNaN();
        const double timeLimit = limits.time + ((previous != State::Away) ? hysteresisTime : 0);
        const bool nearByTime = !std::isnan(entryTime) && (entryTime <= timeLimit);
        if (nearByTime && (!update.firstEntry || (entryTime < update.firstEntry->time))) {
            update.firstEntry = entry;
        }
        if (!inside && !nearByDistance && !nearByTime) {
            continue;
        }

        // Once imminent, it stays so while near, like the approach
        const bool imminent = !std::isnan(entryTime) && (entryTime <= limits.imminentTime);
        const State state = inside ? State::Inside : ((imminent || (previous == State::Imminent)) ? State::Imminent : State::Near);
        // Zones only near in time can be far, or above or below the vehicle
        const double distance = nearByDistance ? (std::min)(insideDistance, nearDistance) : zone->distanceTo(position, std::numeric_limits<double>::max());

        nearbyZones.insert(key);
        _states[key] = state;
        update.nearby.append(Nearby{ zone, inside, static_cast<int>(std::lround(distance)), std::isnan(entryTime) ? -1 : static_cast<int>(std::lround(entryTime)) });
        if (state > previous) {
            // Inside at the previous position, where the zone didn't apply
            const bool activated = inside && (previous == State::Away) && _previousPosition.coordinate.isValid() && zone->contains(_previousPosition) &&
                                   !_entries.contains(key);
            update.alerts.append(Alert{ zone, inside, !inside && (state == State::Imminent), activated, inside ? 0 : distance, entryTime });
        }
    }

    // Zones out of range or no longer active can alert again
    for (auto it = _states.begin(); it != _states.end();) {
        it = nearbyZones.contains(it.key()) ? std::next(it) : _states.erase(it);
    }
    _previousPosition = position;
    _entries.clear();

    std::stable_sort(update.alerts.begin(), update.alerts.end(), [](const Alert &a, const Alert &b) {
        const int severityA = GeoZone::restrictionSeverity(a.zone->restriction());
        const int severityB = GeoZone::restrictionSeverity(b.zone->restriction());
        return (severityA != severityB) ? (severityA < severityB) : (a.inside && !b.inside);
    });

    // The most restrictive first, so being inside large U-space airspace doesn't hide a prohibited zone ahead
    std::stable_sort(update.nearby.begin(), update.nearby.end(), [](const Nearby &a, const Nearby &b) {
        const int severityA = GeoZone::restrictionSeverity(a.zone->restriction());
        const int severityB = GeoZone::restrictionSeverity(b.zone->restriction());
        if (severityA != severityB) {
            return severityA < severityB;
        }
        if (a.inside != b.inside) {
            return a.inside;
        }
        return a.distance < b.distance;
    });

    return update;
}

double GeoZoneAlertTracker::_distanceLimit(const Velocity &velocity, const Limits &limits)
{
    // Never less than minWarningTime at the current speed, so the distance alone warns fast vehicles in time too
    return velocity.valid ? (std::max)(limits.distance, velocity.groundSpeed() * minWarningTime) : limits.distance;
}

bool GeoZoneAlertTracker::_predicts(const Velocity &velocity, const Limits &limits)
{
    return velocity.valid && (limits.time > 0) && ((velocity.groundSpeed() >= minPredictionSpeed) || (std::abs(velocity.up) >= minPredictionSpeed));
}

GeoZoneBox GeoZoneAlertTracker::searchArea(const GeoZone::Position &position, const Velocity &velocity, const Limits &limits)
{
    if (!position.coordinate.isValid()) {
        return GeoZoneBox();
    }
    GeoZoneBox area(QGeoCircle(position.coordinate, _distanceLimit(velocity, limits) + hysteresisDistance).boundingGeoRectangle());
    if (_predicts(velocity, limits)) {
        // To where predictedPath() ends
        const double course = qRadiansToDegrees(std::atan2(velocity.east, velocity.north));
        const QGeoCoordinate end = position.coordinate.atDistanceAndAzimuth(velocity.groundSpeed() * (limits.time + hysteresisTime), course);
        area = area.united(GeoZoneBox::fromPath({ position.coordinate, end }));
    }
    return area;
}

void GeoZoneAlertTracker::forget(const QSet<QString> &zoneKeys, bool asEntry)
{
    for (const QString &zoneKey : zoneKeys) {
        (void) _states.remove(zoneKey);
    }
    if (asEntry) {
        _entries.unite(zoneKeys);
    }
}

QList<GeoZone::Position> GeoZoneAlertTracker::predictedPath(const GeoZone::Position &position, const Velocity &velocity, double seconds)
{
    GeoZone::Position predicted;
    const double course = qRadiansToDegrees(std::atan2(velocity.east, velocity.north));
    predicted.coordinate = position.coordinate.atDistanceAndAzimuth(velocity.groundSpeed() * seconds, course);
    if (!std::isnan(position.altitudeAMSL)) {
        predicted.altitudeAMSL = position.altitudeAMSL + (velocity.up * seconds);
    }
    return GeoZoneTerrain::withTerrain({ position, predicted });
}

std::optional<GeoZoneAlertTracker::Entry> GeoZoneAlertTracker::predictedEntry(const GeoZone *zone, const QList<GeoZone::Position> &path, double horizon)
{
    const auto entry = zone->pathEntry(path);
    if (!entry) {
        return std::nullopt;
    }
    // The vehicle moves along the path at a constant velocity, so the time is proportional to the distance
    double total = 0;
    double toEntry = 0;
    for (qsizetype i = 1; i < path.count(); i++) {
        const double length = path[i - 1].coordinate.distanceTo(path[i].coordinate);
        if ((i - 1) < entry->segment) {
            toEntry += length;
        } else if ((i - 1) == entry->segment) {
            toEntry += length * entry->fraction;
        }
        total += length;
    }
    // Climbing or descending in place
    const double time = (total < minPathLength) ? (entry->fraction * horizon) : ((toEntry / total) * horizon);
    return Entry{ zone, time, entry->position };
}

void GeoZoneAlertTracker::preloadTerrain(const GeoZone::Position &position, const Velocity &velocity, const Limits &limits)
{
    if (!position.coordinate.isValid()) {
        return;
    }
    // Ahead first, where the next predicted paths end: the terrain may load one piece at a time
    double reach = _distanceLimit(velocity, limits);
    if (_predicts(velocity, limits)) {
        const double horizon = limits.time + hysteresisTime;
        (void) predictedPath(position, velocity, terrainPreloadFactor * horizon);
        reach = (std::max)(reach, velocity.groundSpeed() * horizon);
    }
    // A turn, or a start from the hover, puts the end of the predicted path anywhere within its reach
    for (const double distance : { reach, terrainPreloadFactor * reach }) {
        for (int direction = 0; direction < terrainPreloadDirections; direction++) {
            (void) GeoZoneTerrain::elevationAt(position.coordinate.atDistanceAndAzimuth(distance, direction * 360.0 / terrainPreloadDirections));
        }
    }
}

GeoZoneAlertTracker::Velocity GeoZoneVelocityEstimator::add(qint64 msecs, const GeoZone::Position &position)
{
    GeoZoneAlertTracker::Velocity velocity;
    if (!position.coordinate.isValid()) {
        return velocity;
    }
    _samples.removeIf([msecs](const Sample &sample) { return (msecs - sample.msecs) > windowMSecs; });

    // Meters per second over the ground and up from a sample to the position
    const auto speeds = [msecs, &position](const Sample &from) {
        const double seconds = static_cast<double>(msecs - from.msecs) / 1000.0;
        const bool altitudes = !std::isnan(from.position.altitudeAMSL) && !std::isnan(position.altitudeAMSL);
        return std::pair<double, double>{ from.position.coordinate.distanceTo(position.coordinate) / seconds,
                                          altitudes ? ((position.altitudeAMSL - from.position.altitudeAMSL) / seconds) : 0 };
    };
    const auto plausible = [](const std::pair<double, double> &speed) {
        return (speed.first <= maxPlausibleSpeed) && (std::abs(speed.second) <= maxPlausibleVerticalSpeed);
    };
    // A jump from the last position, or over the window, starts the estimate again
    const bool jumped = !_samples.isEmpty() &&
                        ((((msecs - _samples.constLast().msecs) >= minStepMSecs) && !plausible(speeds(_samples.constLast()))) ||
                         (((msecs - _samples.constFirst().msecs) >= minSpanMSecs) && !plausible(speeds(_samples.constFirst()))));
    if (jumped) {
        _samples.clear();
    }
    _samples.append(Sample{ msecs, position });

    const Sample &oldest = _samples.constFirst();
    if ((msecs - oldest.msecs) < minSpanMSecs) {
        return velocity;
    }
    const auto [groundSpeed, climb] = speeds(oldest);
    const double azimuth = qDegreesToRadians(oldest.position.coordinate.azimuthTo(position.coordinate));
    velocity.north = groundSpeed * std::cos(azimuth);
    velocity.east = groundSpeed * std::sin(azimuth);
    velocity.up = climb;
    velocity.valid = true;
    return velocity;
}

QList<GeoZoneVerticalBand> GeoZoneVerticalBand::at(const GeoZoneCatalog &catalog, const GeoZonePolicy &policy, const GeoZone::Position &position)
{
    QList<GeoZoneVerticalBand> bands;
    for (const GeoZone *zone : catalog.zonesAt(position.coordinate)) {
        if (!policy.accepts(zone)) {
            continue;
        }
        const QList<GeoZone::Volume> &volumes = zone->data().volumes;
        for (qsizetype i = 0; i < volumes.count(); i++) {
            const GeoZone::Volume &volume = volumes[i];
            if (zone->volumeContains(i, position.coordinate)) {
                bands.append(GeoZoneVerticalBand{ zone, GeoZoneVertical::limitAMSL(volume, GeoZoneVertical::Limit::Lower, position),
                                                  GeoZoneVertical::limitAMSL(volume, GeoZoneVertical::Limit::Upper, position) });
            }
        }
    }
    return bands;
}
