#pragma once

#include "UnitTest.h"

/// Tests the remaining charge which BatteryFactGroup derives from BATTERY_STATUS.
class BatteryFactGroupTest : public UnitTest
{
    Q_OBJECT

protected slots:
    void init() override;
    void cleanup() override;

private slots:
    void _testPercentRemaining_data();
    void _testPercentRemaining();

private:
    QVariant _savedMaxVoltage;
    QVariant _savedMinVoltage;
};
