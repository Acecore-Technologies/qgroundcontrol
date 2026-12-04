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

class GeoZoneMonitorTest : public GeoZoneTestBase
{
    Q_OBJECT

private slots:
    void _testMonitorAlerts();
    void _testMonitorAlertOrder();
    void _testMonitorTimeToEntry();
    void _testMinimumWarningTime();
    void _testTerrainAhead();
    void _testTerrainPreload();
    void _testVehicleTelemetry();
    void _testUnknownVelocity();
    void _testAlertProfiles();
    void _testMonitorMultipleVehicles();
    void _testAlertLog();
    void _testAlertLogFailure();
    void _testPilotEventLog();
    void _testAlertHistory();
    void _testFenceStatus();
    void _testFenceWarning();
    void _testFenceBreachWithoutStatus();
    void _testFenceTakeControl();
    void _testVerticalBandSeverity();
    void _testFenceAlertSequence();
    void _testVehicleMonitors();
    void _testAlertArbiter();
    void _testSpokenAlerts();
    void _testPositionLoss();
    void _testAlertActions();
    void _testTraffic();
    void _testGroundAlerts();
    void _testAwareness();
    void _testPermits();
    void _testAlertLevels();
    void _testZoneActivation();
    void _testActivationCaution();
};
