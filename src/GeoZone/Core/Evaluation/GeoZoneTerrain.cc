/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "GeoZoneTerrain.h"
#include "GeoZoneEnvironment.h"
#include "GeoZonePathEvaluator.h"

namespace GeoZoneTerrain {

double elevationAt(const QGeoCoordinate &coordinate)
{
    if (!coordinate.isValid()) {
        return qQNaN();
    }
    return GeoZoneEnvironment::terrainElevation(coordinate);
}

QList<GeoZone::Position> withTerrain(const QList<GeoZone::Position> &path, double spacing)
{
    return GeoZonePathEvaluator::withTerrain(path, elevationAt, spacing, maxPositions);
}

} // namespace GeoZoneTerrain

GeoZoneTerrainLoad::GeoZoneTerrainLoad(QObject *parent)
    : QObject(parent)
{
}

void GeoZoneTerrainLoad::load(const QList<QGeoCoordinate> &coordinates)
{
    if (coordinates.isEmpty() || _loading || (_loads >= maxLoads)) {
        return;
    }
    _loading = true;
    const bool loads = GeoZoneEnvironment::loadTerrain(coordinates, this, [this](bool available) {
        _loading = false;
        // Terrain which can't be loaded, like without a connection, doesn't make the check again
        if (available) {
            _loads++;
            emit loaded();
        }
    });
    if (!loads) {
        _loading = false;
    }
}
