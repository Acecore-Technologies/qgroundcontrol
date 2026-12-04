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

/// Simulated flights and a mission through real geozone data: an extract of the Swiss geozones around Zurich
class GeoZoneFlightTest : public GeoZoneVehicleTestBase
{
    Q_OBJECT

private slots:
    void cleanup() final;

    void _testFlightAlertSequence();
    void _testMissionCrossedZones();
    void _testMockLinkVehicle();
    void _testTerrainQueryRetry();
    void _testReturnParameterChanges();
    void _testGuidedReturnLandMission();
    void _testPreflightChecklist();
    void _testFlightRecord();
    void _testRemoteId();
    void _testConformance();
    void _testGroundInsideZone();
    void _testChecklistButton();
    void _testChecklistReset();
    void _testGuidedActionWarning();
    void _testAltitudeStrip();
    void _testPreflightPermits();
    void _testPreflightCheckUpdates();
    void _testChecksFollowSchedules();
    void _testArduPilotTakeoff();
    void _testFlyViewMissionTerrain();
};
