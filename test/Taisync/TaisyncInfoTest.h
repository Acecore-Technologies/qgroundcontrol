#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

/// Tests TaisyncInfo: the link data which the radio in the remote controller sends as JSON over UDP.
class TaisyncInfoTest : public VehicleTestManualConnect
{
    Q_OBJECT

protected slots:
    void init() override;
    void cleanup() override;

private slots:
    void _testDatagramUpdatesLinkData();
    void _testInvalidDocumentIgnored();
    void _testRole_data();
    void _testRole();
    void _testNoiseFloorOnlyWithShowExtra();
    void _testRssiPercent_data();
    void _testRssiPercent();
    void _testGroundRssiDrivesRcRssi();
    void _testLinkLog();
    void _testOldLinkLogsDeleted();

private:
    QStringList _linkLogs() const;

    bool _savedLogSave = false;
};
