/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include "GeoZoneTestBase.h"

class GeoZoneGeometryTest : public GeoZoneTestBase
{
    Q_OBJECT

private slots:
    void _testIsActiveAt();
    void _testDaylightEvents();
    void _testIsActiveDuring();
    void _testScheduleTimeZones_data();
    void _testScheduleTimeZones();
    void _testDailyWindowEnds_data();
    void _testDailyWindowEnds();
    void _testScheduleCacheValidation_data();
    void _testScheduleCacheValidation();
    void _testOutwardSimplification();
    void _testSpatialIndex();
    void _testExclusionShapes();
    void _testFenceCapacity();
    void _testFenceCoversOverlaps();
    void _testFenceSelection();
    void _testFencePrediction();
    void _testContainsAndPaths();
    void _testInvalidCoordinates();
    void _testZoneKeys();
    void _testSourceTexts();
    void _testRingContainment();
    void _testAltitudeLimits();
    void _testVerticalOverlap_data();
    void _testVerticalOverlap();
    void _testFlightLevels_data();
    void _testFlightLevels();
    void _testAreaIntersection();
    void _testShapeSimplification();
    void _testSharedGeometryHelpers();
#ifndef GEOZONE_CORE_TEST
    void _testMapLayerTriangulation();
    void _testMapLayerNodes();
#endif
    void _testAntimeridian();
    void _testBoxAcrossAntimeridian();
    void _testGreatCircleEdges_data();
    void _testGreatCircleEdges();
    void _testGreatCirclePaths();
    void _testGreatCircleBounds_data();
    void _testGreatCircleBounds();
    void _testPathEntryPieces();
    void _testMercatorEdges();
    void _testProjectionContinuity();
    void _testConcurrentQueries();
};
