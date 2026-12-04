/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "GeoZoneDisplay.h"
#include "GeoZoneSettings.h"
#include "GeoZoneVertical.h"

#include <algorithm>

void GeoZoneAltitudeRange::add(const GeoZone::Position &position)
{
    if (std::isnan(position.altitudeAMSL)) {
        return;
    }
    // fmin and fmax ignore the NaN of an empty range
    minAMSL = std::fmin(minAMSL, position.altitudeAMSL);
    maxAMSL = std::fmax(maxAMSL, position.altitudeAMSL);
    if (!std::isnan(position.terrainAMSL)) {
        const double heightAboveTerrain = position.altitudeAMSL - position.terrainAMSL;
        minAGL = std::fmin(minAGL, heightAboveTerrain);
        maxAGL = std::fmax(maxAGL, heightAboveTerrain);
    }
}

bool GeoZoneAltitudeRange::isNear(const GeoZoneAltitudeRange &other, double tolerance) const
{
    const auto close = [tolerance](double a, double b) {
        return (std::isnan(a) && std::isnan(b)) || (std::abs(a - b) < tolerance);
    };
    return close(minAMSL, other.minAMSL) && close(maxAMSL, other.maxAMSL) && close(minAGL, other.minAGL) && close(maxAGL, other.maxAGL);
}

bool GeoZoneMapFilter::isActive() const
{
    return (hiddenRestrictions != 0) || !source.isEmpty() || altitudes || (schedule != AnyTime);
}

bool GeoZoneMapFilter::accepts(const GeoZone &zone, const QDateTime &now, const GeoZoneAltitudeRange &altitudeRange) const
{
    if ((hiddenRestrictions & (1 << zone.restriction())) || (!source.isEmpty() && !zone.fromSource(source))) {
        return false;
    }

    switch (schedule) {
    case AnyTime:
        break;
    case ActiveNow:
        if (!zone.active()) {
            return false;
        }
        break;
    case ActiveSoon:
        if (!zone.active() && !zone.isActiveDuring(now, now.addSecs(qint64{ scheduleHours } * 3600))) {
            return false;
        }
        break;
    case ActiveAtFlightTime:
        if (flightStart.isValid() ? !zone.isActiveDuring(flightStart.addSecs(-scheduleToleranceSecs), (flightEnd.isValid() ? flightEnd : flightStart).addSecs(scheduleToleranceSecs)) :
                                    !zone.active()) {
            return false;
        }
        break;
    }

    return !altitudes || nearAltitudes(zone, altitudeRange);
}

bool GeoZoneMapFilter::nearAltitudes(const GeoZone &zone, const GeoZoneAltitudeRange &range)
{
    const QList<GeoZone::Volume> &volumes = zone.data().volumes;
    if (!range.isValid() || volumes.isEmpty()) {
        return true;
    }

    // The terrain elevations give limits above ground in the heights above the terrain of the range
    const GeoZone::Position highest{ zone.center(), range.maxAMSL, range.maxAMSL - range.maxAGL };
    const GeoZone::Position lowest{ zone.center(), range.minAMSL, range.minAMSL - range.minAGL };
    for (const GeoZone::Volume &volume : volumes) {
        const double floor = GeoZoneVertical::limitAMSL(volume, GeoZoneVertical::Limit::Lower, highest);
        const double ceiling = GeoZoneVertical::limitAMSL(volume, GeoZoneVertical::Limit::Upper, lowest);
        if ((std::isnan(floor) || (floor <= (range.maxAMSL + altitudeMargin))) && (std::isnan(ceiling) || (ceiling >= (range.minAMSL - altitudeMargin)))) {
            return true;
        }
    }
    return false;
}

GeoZoneDisplay::GeoZoneDisplay(QObject *parent)
    : QObject(parent)
{
    GeoZoneSettings *const settings = GeoZoneSettings::instance();
    (void) connect(settings->outlinesOnly(), &Fact::rawValueChanged, this, [this]() { emit outlinesOnlyChanged(outlinesOnly()); });
    (void) connect(settings->hiddenRestrictions(), &Fact::rawValueChanged, this, &GeoZoneDisplay::hiddenRestrictionsChanged);
    for (Fact *const fact : { settings->hiddenRestrictions(), settings->altitudeFilter(), settings->scheduleFilter(), settings->mapSource() }) {
        (void) connect(fact, &Fact::rawValueChanged, this, &GeoZoneDisplay::filtersChanged);
    }
}

bool GeoZoneDisplay::outlinesOnly() const
{
    return GeoZoneSettings::instance()->outlinesOnly()->rawValue().toBool();
}

void GeoZoneDisplay::setOutlinesOnly(bool outlinesOnly)
{
    GeoZoneSettings::instance()->outlinesOnly()->setRawValue(outlinesOnly);
}

int GeoZoneDisplay::hiddenRestrictions() const
{
    return GeoZoneSettings::instance()->hiddenRestrictions()->rawValue().toInt();
}

void GeoZoneDisplay::setRestrictionVisible(int restriction, bool visible)
{
    const int bit = 1 << restriction;
    const int hidden = visible ? (hiddenRestrictions() & ~bit) : (hiddenRestrictions() | bit);
    GeoZoneSettings::instance()->hiddenRestrictions()->setRawValue(hidden);
}

GeoZoneMapFilter GeoZoneDisplay::filter() const
{
    GeoZoneSettings *const settings = GeoZoneSettings::instance();
    GeoZoneMapFilter filter;
    filter.hiddenRestrictions = hiddenRestrictions();
    filter.source = settings->mapSource()->rawValue().toString();
    filter.altitudes = settings->altitudeFilter()->rawValue().toBool();
    filter.schedule = static_cast<GeoZoneMapFilter::Schedule>(std::clamp(settings->scheduleFilter()->rawValue().toInt(),
                                                                         static_cast<int>(GeoZoneMapFilter::AnyTime), static_cast<int>(GeoZoneMapFilter::ActiveAtFlightTime)));
    return filter;
}

void GeoZoneDisplay::resetFilters()
{
    GeoZoneSettings *const settings = GeoZoneSettings::instance();
    settings->hiddenRestrictions()->setRawValue(0);
    settings->altitudeFilter()->setRawValue(false);
    settings->scheduleFilter()->setRawValue(static_cast<int>(GeoZoneMapFilter::AnyTime));
    settings->mapSource()->setRawValue(QString());
}
