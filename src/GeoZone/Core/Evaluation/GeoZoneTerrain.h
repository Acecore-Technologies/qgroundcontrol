/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtPositioning/QGeoCoordinate>

#include "GeoZone.h"

/// Ground elevations from GeoZoneEnvironment::terrainElevation, the terrain tiles of QGroundControl in the application,
/// for limits above ground along paths whose terrain isn't known otherwise. Lookups don't wait: they use the tiles
/// already loaded and start loading missing ones.
namespace GeoZoneTerrain {

constexpr double defaultSpacing = 100;  ///< Meters between the positions added along paths
constexpr int maxPositions = 1000;      ///< Positions of a path after adding the terrain, the spacing grows for longer paths

/// @return Ground elevation in meters AMSL at the coordinate, NaN when its terrain tile isn't loaded
double elevationAt(const QGeoCoordinate &coordinate);

/// @return The path with the terrain elevation at the positions without one, and with positions added between them,
///         so that limits above ground follow the terrain. Altitudes of the added positions are interpolated. Where the
///         tile isn't loaded the terrain is NaN, so limits above ground don't bound the zones there.
QList<GeoZone::Position> withTerrain(const QList<GeoZone::Position> &path, double spacing = defaultSpacing);

} // namespace GeoZoneTerrain

/// Loads the terrain a check missed, with GeoZoneEnvironment::loadTerrain, so that the check can be made again with it:
/// a lookup only starts loading the first tile it misses, and nothing tells when it is there. A check which still
/// misses terrain after maxLoads loads in a row doesn't load more, rather than checking without end.
class GeoZoneTerrainLoad : public QObject
{
    Q_OBJECT

public:
    explicit GeoZoneTerrainLoad(QObject *parent = nullptr);

    /// Loads the terrain at the coordinates, unless there are none, a load is on its way or maxLoads were made
    void load(const QList<QGeoCoordinate> &coordinates);
    /// The check has its terrain, or what it checks changed: the loads count from the first again
    void reset() { _loads = 0; }
    bool loading() const { return _loading; }

    static constexpr int maxLoads = 3;

signals:
    /// The terrain asked for is there: check again
    void loaded();

private:
    bool _loading = false;
    int _loads = 0;     ///< Which gave their terrain since the last reset
};
