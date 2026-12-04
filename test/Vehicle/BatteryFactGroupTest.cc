#include "BatteryFactGroupTest.h"

#include <QtTest/QTest>

#include "BatteryFactGroupListModel.h"
#include "FlyViewSettings.h"
#include "MAVLinkLib.h"
#include "SettingsManager.h"

UT_REGISTER_TEST(BatteryFactGroupTest, TestLabel::Unit, TestLabel::Vehicle)

void BatteryFactGroupTest::init()
{
    UnitTest::init();

    FlyViewSettings* const flyViewSettings = SettingsManager::instance()->flyViewSettings();
    _savedMaxVoltage = flyViewSettings->batteryMaxVoltage()->rawValue();
    _savedMinVoltage = flyViewSettings->batteryMinVoltage()->rawValue();
}

void BatteryFactGroupTest::cleanup()
{
    FlyViewSettings* const flyViewSettings = SettingsManager::instance()->flyViewSettings();
    flyViewSettings->batteryMaxVoltage()->setRawValue(_savedMaxVoltage);
    flyViewSettings->batteryMinVoltage()->setRawValue(_savedMinVoltage);

    UnitTest::cleanup();
}

void BatteryFactGroupTest::_testPercentRemaining_data()
{
    QTest::addColumn<int>("reportedPercent");  // -1: not reported by the vehicle
    QTest::addColumn<int>("cellMillivolts");   // Each of the two cells, UINT16_MAX: voltage not reported
    QTest::addColumn<double>("minVoltage");
    QTest::addColumn<double>("maxVoltage");
    QTest::addColumn<double>("expectedPercent");

    QTest::newRow("reported by vehicle") << 75 << 3600 << 6.0 << 8.4 << 75.0;
    QTest::newRow("not reported, no limits") << -1 << 3600 << 0.0 << 0.0 << qQNaN();
    QTest::newRow("not reported, only maximum set") << -1 << 3600 << 0.0 << 8.4 << qQNaN();
    QTest::newRow("not reported, maximum not above minimum") << -1 << 3600 << 8.4 << 8.4 << qQNaN();
    QTest::newRow("not reported, no voltage") << -1 << int(UINT16_MAX) << 6.0 << 8.4 << qQNaN();
    QTest::newRow("from voltage") << -1 << 3600 << 6.0 << 8.4 << 50.0;
    QTest::newRow("from voltage, below minimum") << -1 << 2900 << 6.0 << 8.4 << 0.0;
    QTest::newRow("from voltage, above maximum") << -1 << 4300 << 6.0 << 8.4 << 100.0;
}

void BatteryFactGroupTest::_testPercentRemaining()
{
    QFETCH(int, reportedPercent);
    QFETCH(int, cellMillivolts);
    QFETCH(double, minVoltage);
    QFETCH(double, maxVoltage);
    QFETCH(double, expectedPercent);

    FlyViewSettings* const flyViewSettings = SettingsManager::instance()->flyViewSettings();
    flyViewSettings->batteryMinVoltage()->setRawValue(minVoltage);
    flyViewSettings->batteryMaxVoltage()->setRawValue(maxVoltage);

    mavlink_battery_status_t batteryStatus{};
    batteryStatus.id = 0;
    for (int cell = 0; cell < 10; cell++) {
        batteryStatus.voltages[cell] = (cell < 2) ? static_cast<uint16_t>(cellMillivolts) : UINT16_MAX;
    }
    batteryStatus.temperature = INT16_MAX;
    batteryStatus.current_battery = -1;
    batteryStatus.current_consumed = -1;
    batteryStatus.battery_remaining = static_cast<int8_t>(reportedPercent);
    mavlink_message_t message{};
    (void) mavlink_msg_battery_status_encode(1, MAV_COMP_ID_AUTOPILOT1, &message, &batteryStatus);

    BatteryFactGroup battery(batteryStatus.id);
    battery.handleMessage(nullptr, message);

    const double percent = battery.percentRemaining()->rawValue().toDouble();
    if (qIsNaN(expectedPercent)) {
        QVERIFY2(qIsNaN(percent), qPrintable(QString::number(percent)));
    } else {
        QCOMPARE(percent, expectedPercent);
    }
}
