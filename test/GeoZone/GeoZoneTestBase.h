/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

/// Base of the geozone tests which also run without the application, in GeoZoneCoreTest. That build defines
/// GEOZONE_CORE_TEST and leaves out the parts which need QGroundControl.
///
/// GEOZONE_TEST(Class) in the source of a test class registers it with QGroundControl's UnitTest, or with
/// GeoZoneCoreTest, which runs those of geoZoneCoreTests(). CMakeLists.txt lists the classes each builds.
#ifdef GEOZONE_CORE_TEST
#include <QtCore/QMap>
#include <QtCore/QObject>

#include <functional>
#include <memory>

using GeoZoneTestBase = QObject;
/// Makes the test of each class registered with GEOZONE_TEST, by class name
using GeoZoneCoreTests = QMap<QString, std::function<std::unique_ptr<QObject>()>>;
GeoZoneCoreTests &geoZoneCoreTests();
#define GEOZONE_TEST(Class) \
    [[maybe_unused]] static const bool Class##Registered = \
        (geoZoneCoreTests().insert(QStringLiteral(#Class), []() -> std::unique_ptr<QObject> { return std::make_unique<Class>(); }), true);
#else
#include "UnitTest.h"
#include "VehicleTestManualConnect.h"

#include <QtCore/QRegularExpression>

/// A test base of QGroundControl for the geozone tests. UnitTest fails a test which logs a message it didn't expect.
/// The tests of the module check what a failing load, download or store returns and shows to the user, each also
/// logged as a warning by the module, so the warnings of the module's categories are left out of that check, with the
/// request to restart the application after a change of the units and the warnings of a vehicle taking off on a host
/// without pressure sensor.
template<class Base>
class GeoZoneAppTest : public Base
{
public:
    using Base::Base;

protected:
    void init() override
    {
        Base::init();
        static const QRegularExpression any(QStringLiteral(".*"));
        for (const char *const category : { "qgc.geozone.geozonealertthresholds", "qgc.geozone.geozoneauthorisations", "qgc.geozone.geozonemanager",
                                            "qgc.geozone.geozonemonitor", "qgc.geozone.geozoneparser", "qgc.geozone.geozonesource" }) {
            Base::ignoreLogMessage(category, QtWarningMsg, any);
        }
        Base::ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression(QStringLiteral("Restart application for changes to take effect")));
        Base::ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend|Error Initializing Pressure Sensor")));
    }
};

using GeoZoneTestBase = GeoZoneAppTest<UnitTest>;
/// For the tests which connect MockLink vehicles themselves, with _connectMockLink()
using GeoZoneVehicleTestBase = GeoZoneAppTest<VehicleTestManualConnect>;
#define GEOZONE_TEST(Class) static const UnitTestWrapper<Class> Class##Registration(QStringLiteral(#Class), false);
#endif
