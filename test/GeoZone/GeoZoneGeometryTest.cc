/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "GeoZoneGeometryTest.h"
#include "GeoZoneTestHelpers.h"
#include "GeoZoneAlertTracker.h"
#include "GeoZoneFencePrediction.h"
#include "GeoZoneFences.h"
#include "GeoZoneText.h"
#include "GeoZoneVertical.h"
#ifndef GEOZONE_CORE_TEST
#include "GeoZoneAlertArbiter.h"

#include <QtGui/QImage>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGRendererInterface>
#endif

using namespace GeoZoneTestHelpers;

void GeoZoneGeometryTest::_testIsActiveAt()
{
    const GeoZoneParser::Result ed269 = _parseResource(QStringLiteral("ed269_test.json"));
    const GeoZoneParser::Result ed318 = _parseResource(QStringLiteral("ed318_test.json"));
    QCOMPARE(ed269.zones.count(), 3);
    QCOMPARE(ed318.zones.count(), 3);

    const GeoZone permanent(ed269.zones[0]);
    QVERIFY(permanent.isActiveAt(_utc(QDate(2035, 1, 1), QTime(0, 0))));

    // Mondays and Tuesdays 05:00-18:00 UTC between 2026-03-29 and 2026-10-25
    const GeoZone scheduled(ed269.zones[2]);
    const QDate monday(2026, 6, 1);
    QVERIFY(scheduled.isActiveAt(_utc(monday, QTime(10, 0))));
    QVERIFY(scheduled.isActiveAt(QDateTime(monday, QTime(12, 0), QTimeZone::fromSecondsAheadOfUtc(2 * 3600))));
    QVERIFY(!scheduled.isActiveAt(_utc(monday, QTime(4, 59))));
    QVERIFY(!scheduled.isActiveAt(_utc(monday, QTime(18, 1))));
    QVERIFY(!scheduled.isActiveAt(_utc(monday.addDays(2), QTime(10, 0))));
    QVERIFY(!scheduled.isActiveAt(_utc(QDate(2026, 11, 2), QTime(10, 0))));

    // Sunrise to sunset at the zone in southern Sweden, within the date range
    const GeoZone daylightZone(ed318.zones[0]);
    QVERIFY(daylightZone.isActiveAt(_utc(QDate(2026, 6, 1), QTime(12, 0))));
    QVERIFY(!daylightZone.isActiveAt(_utc(QDate(2026, 6, 1), QTime(23, 30))));
    QVERIFY(!daylightZone.isActiveAt(_utc(QDate(2026, 12, 1), QTime(7, 0))));
    QVERIFY(!daylightZone.isActiveAt(_utc(QDate(2027, 1, 2), QTime(12, 0))));
    QVERIFY(daylightZone.isActiveDuring(_utc(QDate(2026, 6, 1), QTime(22, 0)), _utc(QDate(2026, 6, 2), QTime(3, 0))));
    QVERIFY(!daylightZone.isActiveDuring(_utc(QDate(2026, 12, 1), QTime(16, 0)), _utc(QDate(2026, 12, 2), QTime(6, 0))));
    QCOMPARE(GeoZoneSchedule::text(daylightZone.data().applicability), QStringLiteral("From 2026-01-01 00:00 UTC to 2026-12-31 23:59 UTC\n  Every day sunrise-sunset"));

    // Schedules wrapping past midnight continue into the morning after the listed day
    GeoZoneParser::Result result;
    QString errorString;
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "N", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["FRI"], "startTime": "22:00Z", "endTime": "02:00Z" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [8, 47], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone night(result.zones[0]);
    const QDate friday(2026, 6, 5);
    QVERIFY(night.isActiveAt(_utc(friday, QTime(23, 0))));
    QVERIFY(night.isActiveAt(_utc(friday.addDays(1), QTime(1, 0))));
    QVERIFY(!night.isActiveAt(_utc(friday, QTime(1, 0))));
    QVERIFY(!night.isActiveAt(_utc(friday.addDays(1), QTime(23, 0))));

    // Days and times with a UTC offset are evaluated in that offset: Monday 01:00-03:00 UTC+2 is Sunday 23:00 to Monday 01:00 UTC
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "O", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["MON"], "startTime": "01:00+02:00", "endTime": "01:00Z" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [8, 47], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone::DailyPeriod &offsetPeriod = result.zones[0].applicability[0].schedule[0];
    QCOMPARE(offsetPeriod.utcOffsetSecs, 2 * 3600);
    QCOMPARE(offsetPeriod.startTime, QTime(1, 0));
    QCOMPARE(offsetPeriod.endTime, QTime(3, 0));
    const GeoZone offset(result.zones[0]);
    QVERIFY(offset.isActiveAt(_utc(monday.addDays(-1), QTime(23, 30))));
    QVERIFY(offset.isActiveAt(_utc(monday, QTime(0, 30))));
    QVERIFY(!offset.isActiveAt(_utc(monday, QTime(1, 30))));
    QVERIFY(!offset.isActiveAt(_utc(monday, QTime(23, 30))));
    QCOMPARE(GeoZoneSchedule::text(offset.data().applicability), QStringLiteral("  MON 01:00-03:00 UTC+02:00"));
}

void GeoZoneGeometryTest::_testDaylightEvents()
{
    // An event without a time is far from every time: QDateTime::secsTo is 0 for an invalid time
    const auto minutesFrom = [](const QDateTime &time, const QDateTime &expected) {
        return time.isValid() ? (qAbs(time.secsTo(expected)) / 60.0) : qInf();
    };

    // Published times for Zurich at midsummer and London at midwinter
    const QGeoCoordinate zurich(47.37, 8.54);
    const QDate midsummer(2026, 6, 21);
    const QDateTime zurichSunrise = GeoZoneSchedule::daylightEventTime(QStringLiteral("SR"), midsummer, zurich);
    const QDateTime zurichSunset = GeoZoneSchedule::daylightEventTime(QStringLiteral("SS"), midsummer, zurich);
    const QDateTime zurichDawn = GeoZoneSchedule::daylightEventTime(QStringLiteral("BMCT"), midsummer, zurich);
    const QDateTime zurichDusk = GeoZoneSchedule::daylightEventTime(QStringLiteral("EECT"), midsummer, zurich);
    for (const QDateTime &time : { zurichSunrise, zurichSunset, zurichDawn, zurichDusk }) {
        QVERIFY(time.isValid());
        QCOMPARE(time.timeSpec(), Qt::UTC);
    }
    QCOMPARE_LT(minutesFrom(zurichSunrise, _utc(midsummer, QTime(3, 30))), 3.0);
    QCOMPARE_LT(minutesFrom(zurichSunset, _utc(midsummer, QTime(19, 26))), 3.0);
    // Civil twilight lasts 35 to 45 minutes there at midsummer
    QCOMPARE_LT(zurichDawn, zurichSunrise);
    QCOMPARE_GT(zurichDusk, zurichSunset);
    QCOMPARE_LT(minutesFrom(zurichDawn, zurichSunrise.addSecs(-40 * 60)), 6.0);
    QCOMPARE_LT(minutesFrom(zurichDusk, zurichSunset.addSecs(40 * 60)), 6.0);
    const QGeoCoordinate london(51.5, -0.13);
    const QDate midwinter(2026, 12, 21);
    QCOMPARE_LT(minutesFrom(GeoZoneSchedule::daylightEventTime(QStringLiteral("SR"), midwinter, london), _utc(midwinter, QTime(8, 4))), 3.0);
    QCOMPARE_LT(minutesFrom(GeoZoneSchedule::daylightEventTime(QStringLiteral("SS"), midwinter, london), _utc(midwinter, QTime(15, 54))), 3.0);
    QCOMPARE(minutesFrom(QDateTime(), _utc(midwinter, QTime(8, 4))), qInf());
    QVERIFY(!GeoZoneSchedule::daylightEventTime(QStringLiteral("XX"), midwinter, london).isValid());

    // The published codes are decoded in one place, whatever their case and the spaces around them
    using DaylightEvent = GeoZoneSchedule::DaylightEvent;
    QCOMPARE(GeoZoneSchedule::daylightEvent(QStringLiteral("BMCT")), DaylightEvent::MorningTwilight);
    QCOMPARE(GeoZoneSchedule::daylightEvent(QStringLiteral(" sr ")), DaylightEvent::Sunrise);
    QCOMPARE(GeoZoneSchedule::daylightEvent(QStringLiteral("Ss")), DaylightEvent::Sunset);
    QCOMPARE(GeoZoneSchedule::daylightEvent(QStringLiteral("EECT")), DaylightEvent::EveningTwilight);
    QCOMPARE(GeoZoneSchedule::daylightEvent(QStringLiteral("MOONRISE")), DaylightEvent::Unknown);
    QCOMPARE(GeoZoneSchedule::daylightEvent(QStringLiteral(" ")), DaylightEvent::Unknown);
    QCOMPARE(GeoZoneSchedule::daylightEvent(QString()), DaylightEvent::None);
    QCOMPARE(GeoZoneSchedule::daylightEventTime(DaylightEvent::Sunset, midwinter, london), GeoZoneSchedule::daylightEventTime(QStringLiteral("SS"), midwinter, london));
    QVERIFY(!GeoZoneSchedule::daylightEventTime(DaylightEvent::None, midwinter, london).isValid());

    // North of the arctic circle the sun doesn't set at midsummer and doesn't rise at midwinter
    const QGeoCoordinate tromso(69.65, 18.96);
    QVERIFY(!GeoZoneSchedule::daylightEventTime(QStringLiteral("SR"), midsummer, tromso).isValid());
    GeoZoneParser::Result result;
    QString errorString;
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "D", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["ANY"], "startEvent": "SR", "endEvent": "SS" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [18.96, 69.65], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone arctic(result.zones[0]);
    QVERIFY(arctic.isActiveAt(_utc(midsummer, QTime(23, 0))));
    QVERIFY(!arctic.isActiveAt(_utc(midwinter, QTime(11, 0))));
    QVERIFY(!arctic.isActiveDuring(_utc(midwinter, QTime(0, 0)), _utc(midwinter, QTime(23, 0))));

    // Night periods cover the whole polar night and none of the polar day
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "N", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["ANY"], "startEvent": "SS", "endEvent": "SR" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [18.96, 69.65], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone arcticNight(result.zones[0]);
    QVERIFY(arcticNight.isActiveAt(_utc(midwinter, QTime(11, 0))));
    QVERIFY(!arcticNight.isActiveAt(_utc(midsummer, QTime(23, 0))));

    // In Finland the midsummer sunrise is before midnight UTC
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "F", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["ANY"], "startEvent": "SR", "endEvent": "SS" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [25, 65], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone finland(result.zones[0]);
    const QDateTime finlandSunrise = GeoZoneSchedule::daylightEventTime(QStringLiteral("SR"), midsummer, QGeoCoordinate(65, 25));
    QVERIFY(finlandSunrise.isValid());
    QCOMPARE_LT(finlandSunrise, _utc(midsummer, QTime(0, 0)));
    QVERIFY(finland.isActiveAt(_utc(midsummer.addDays(-1), QTime(23, 45))));
    QVERIFY(finland.isActiveDuring(_utc(midsummer.addDays(-1), QTime(23, 40)), _utc(midsummer.addDays(-1), QTime(23, 50))));
    QVERIFY(!finland.isActiveAt(_utc(midsummer.addDays(-1), QTime(22, 30))));

    // Mixed time and event: 08:00 local time to sunset
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "M", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["ANY"], "startTime": "08:00+02:00", "endEvent": "SS" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [8.54, 47.37], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone mixed(result.zones[0]);
    QVERIFY(!mixed.isActiveAt(_utc(midsummer, QTime(5, 30))));
    QVERIFY(mixed.isActiveAt(_utc(midsummer, QTime(6, 30))));
    QVERIFY(mixed.isActiveAt(_utc(midsummer, QTime(19, 0))));
    QVERIFY(!mixed.isActiveAt(_utc(midsummer, QTime(20, 0))));
    QCOMPARE(GeoZoneSchedule::text(mixed.data().applicability), QStringLiteral("  Every day 08:00-sunset UTC+02:00"));
}

void GeoZoneGeometryTest::_testIsActiveDuring()
{
    const GeoZoneParser::Result ed269 = _parseResource(QStringLiteral("ed269_test.json"));
    QCOMPARE(ed269.zones.count(), 3);

    const GeoZone permanent(ed269.zones[0]);
    QVERIFY(permanent.isActiveDuring(_utc(QDate(2035, 1, 1), QTime(0, 0)), _utc(QDate(2035, 1, 1), QTime(1, 0))));

    // Mondays and Tuesdays 05:00-18:00 UTC between 2026-03-29 and 2026-10-25
    const GeoZone scheduled(ed269.zones[2]);
    const QDate monday(2026, 6, 1);
    QVERIFY(!scheduled.isActiveDuring(_utc(monday, QTime(1, 0)), _utc(monday, QTime(4, 59))));
    QVERIFY(scheduled.isActiveDuring(_utc(monday, QTime(4, 0)), _utc(monday, QTime(5, 30))));
    QVERIFY(scheduled.isActiveDuring(_utc(monday, QTime(17, 30)), _utc(monday, QTime(20, 0))));
    QVERIFY(!scheduled.isActiveDuring(_utc(monday.addDays(1), QTime(18, 1)), _utc(monday.addDays(5), QTime(23, 0))));
    QVERIFY(scheduled.isActiveDuring(_utc(monday.addDays(2), QTime(0, 0)), _utc(monday.addDays(30), QTime(0, 0))));
    QVERIFY(!scheduled.isActiveDuring(_utc(monday, QTime(20, 0)), _utc(monday, QTime(10, 0))));
    // A window starting before the validity begins only overlaps the scheduled days inside it
    QVERIFY(!scheduled.isActiveAt(_utc(QDate(2026, 3, 23), QTime(10, 0))));
    QVERIFY(!scheduled.isActiveDuring(_utc(QDate(2026, 3, 23), QTime(0, 0)), _utc(QDate(2026, 3, 29), QTime(23, 0))));
    QVERIFY(scheduled.isActiveDuring(_utc(QDate(2026, 3, 25), QTime(0, 0)), _utc(QDate(2026, 3, 30), QTime(6, 0))));
    QVERIFY(!scheduled.isActiveDuring(_utc(QDate(2026, 10, 26), QTime(0, 0)), _utc(QDate(2026, 12, 1), QTime(0, 0))));

    // Friday 22:00 to Saturday 02:00 UTC, and Monday 01:00-03:00 UTC+2 which is Sunday 23:00 to Monday 01:00 UTC
    GeoZoneParser::Result result;
    QString errorString;
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "N", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["FRI"], "startTime": "22:00Z", "endTime": "02:00Z" },
                                                               { "day": ["MON"], "startTime": "01:00+02:00", "endTime": "01:00Z" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [8, 47], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone night(result.zones[0]);
    const QDate friday(2026, 6, 5);
    QVERIFY(!night.isActiveDuring(_utc(friday, QTime(19, 0)), _utc(friday, QTime(21, 59))));
    QVERIFY(night.isActiveDuring(_utc(friday, QTime(21, 0)), _utc(friday, QTime(22, 30))));
    QVERIFY(night.isActiveDuring(_utc(friday.addDays(1), QTime(1, 0)), _utc(friday.addDays(1), QTime(3, 0))));
    QVERIFY(!night.isActiveDuring(_utc(friday.addDays(1), QTime(2, 1)), _utc(friday.addDays(2), QTime(22, 59))));
    QVERIFY(night.isActiveDuring(_utc(friday.addDays(2), QTime(22, 30)), _utc(friday.addDays(2), QTime(23, 10))));
    QVERIFY(!night.isActiveDuring(_utc(friday.addDays(3), QTime(1, 1)), _utc(friday.addDays(6), QTime(21, 0))));

    // Active during the whole interval, as the fences from geozones need: within one period, not across its start or
    // end, nor across the days between two periods, while periods following each other within a minute join
    QVERIFY(permanent.isActiveThroughout(_utc(QDate(2035, 1, 1), QTime(0, 0)), _utc(QDate(2035, 3, 1), QTime(0, 0))));
    QVERIFY(scheduled.isActiveThroughout(_utc(monday, QTime(9, 0)), _utc(monday, QTime(11, 0))));
    QVERIFY(scheduled.isActiveThroughout(_utc(monday, QTime(9, 0)), QDateTime()));
    QVERIFY(!scheduled.isActiveThroughout(_utc(monday, QTime(4, 0)), _utc(monday, QTime(6, 0))));
    QVERIFY(!scheduled.isActiveThroughout(_utc(monday, QTime(17, 0)), _utc(monday, QTime(18, 30))));
    QVERIFY(!scheduled.isActiveThroughout(_utc(monday, QTime(17, 0)), _utc(monday.addDays(1), QTime(6, 0))));
    QVERIFY(!scheduled.isActiveThroughout(_utc(monday, QTime(20, 0)), _utc(monday, QTime(10, 0))));
    QVERIFY(night.isActiveThroughout(_utc(friday, QTime(22, 30)), _utc(friday.addDays(1), QTime(1, 30))));
    QVERIFY(!night.isActiveThroughout(_utc(friday, QTime(21, 30)), _utc(friday.addDays(1), QTime(1, 30))));
    QVERIFY2(GeoZoneParser::parse(R"({ "features": [ { "identifier": "J", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "startDateTime": "2026-06-01T00:00:00Z", "endDateTime": "2026-06-01T11:59:30Z" },
                           { "permanent": "NO", "startDateTime": "2026-06-01T12:00:00Z", "endDateTime": "2026-06-02T00:00:00Z",
                             "schedule": [ { "day": ["ANY"], "startTime": "00:00Z", "endTime": "23:59Z" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [8, 47], "radius": 100 } } ] } ] })", result, errorString), qPrintable(errorString));
    const GeoZone joined(result.zones[0]);
    QVERIFY(joined.isActiveThroughout(_utc(monday, QTime(11, 0)), _utc(monday, QTime(23, 59))));
    QVERIFY(!joined.isActiveThroughout(_utc(monday, QTime(11, 0)), _utc(monday.addDays(1), QTime(0, 30))));

    // The catalog filters zones by the activity window
    ScopedEnvironment environment;
    environment.setNow(_utc(monday, QTime(12, 0)));
    GeoZoneSource source(QStringLiteral("ed269_test.json"), QString());
    source.setResult(ed269, environment.now(), environment.now());
    GeoZoneCatalog catalog;
    catalog.rebuild({ &source });
    const GeoZonePolicy all({ GeoZone::Prohibited, GeoZone::ReqAuthorisation, GeoZone::Conditional, GeoZone::NoRestriction, GeoZone::USpace, GeoZone::Unknown });
    QCOMPARE(catalog.zonesInArea(QGeoRectangle(), all).count(), 3);
    QCOMPARE(catalog.zonesInArea(QGeoRectangle(), all.activeDuring(_utc(monday.addDays(2), QTime(10, 0)))).count(), 2);
    QCOMPARE(catalog.zonesInArea(QGeoRectangle(), all.activeDuring(_utc(monday.addDays(2), QTime(10, 0)), _utc(monday.addDays(7), QTime(10, 0)))).count(), 3);
}

void GeoZoneGeometryTest::_testScheduleTimeZones_data()
{
    QTest::addColumn<QString>("country");
    QTest::addColumn<QPointF>("center");         ///< Of the zone, longitude and latitude
    QTest::addColumn<QString>("startTime");
    QTest::addColumn<QString>("endTime");
    QTest::addColumn<QDateTime>("time");
    QTest::addColumn<QDateTime>("end");          ///< Of the interval from the time, invalid to check the time only
    QTest::addColumn<bool>("active");           ///< In the time zone of the period, or in UTC as well when it was assumed
    QTest::addColumn<QByteArray>("timeZone");    ///< Of the daily period, empty without
    QTest::addColumn<bool>("issue");             ///< The times are taken as UTC since the time zone isn't known

    // Daylight saving time in Europe begins on 2026-03-29 and ends on 2026-10-25 at 01:00 UTC
    const QPointF zurich(8.54, 47.37);
    const QDate winter(2026, 3, 27);
    const QDate summer(2026, 3, 30);
    const QDate autumn(2026, 10, 26);
    const QDateTime none;
    // Daily 08:00-18:00 local time in Zurich, 07:00-17:00 UTC in winter and 06:00-16:00 UTC in summer. Since the time
    // zone is assumed for times without offset, the zone applies from 08:00 to 18:00 UTC too.
    QTest::newRow("local winter before") << "CHE" << zurich << "08:00" << "18:00" << _utc(winter, QTime(6, 30)) << none << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local winter start") << "CHE" << zurich << "08:00" << "18:00" << _utc(winter, QTime(7, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local winter end") << "CHE" << zurich << "08:00" << "18:00" << _utc(winter, QTime(16, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local winter after, in utc") << "CHE" << zurich << "08:00" << "18:00" << _utc(winter, QTime(17, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local winter after both") << "CHE" << zurich << "08:00" << "18:00" << _utc(winter, QTime(18, 30)) << none << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local switch day") << "CHE" << zurich << "08:00" << "18:00" << _utc(QDate(2026, 3, 29), QTime(6, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local summer before") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(5, 30)) << none << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local summer start, only local") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(6, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local summer end") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(15, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local summer after, only utc") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(16, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local summer utc end") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(17, 50)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local summer after both") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(18, 30)) << none << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local october summer") << "CHE" << zurich << "08:00" << "18:00" << _utc(QDate(2026, 10, 24), QTime(6, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local october winter before") << "CHE" << zurich << "08:00" << "18:00" << _utc(autumn, QTime(6, 30)) << none << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local october winter start") << "CHE" << zurich << "08:00" << "18:00" << _utc(autumn, QTime(7, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local october winter end") << "CHE" << zurich << "08:00" << "18:00" << _utc(autumn, QTime(16, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local october winter after, in utc") << "CHE" << zurich << "08:00" << "18:00" << _utc(autumn, QTime(17, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local october winter after both") << "CHE" << zurich << "08:00" << "18:00" << _utc(autumn, QTime(18, 30)) << none << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local during summer") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(5, 0)) << _utc(summer, QTime(6, 10)) << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local not during summer") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(4, 0)) << _utc(summer, QTime(5, 50)) << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local during summer, only utc") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(16, 10)) << _utc(summer, QTime(16, 50)) << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local not during summer evening") << "CHE" << zurich << "08:00" << "18:00" << _utc(summer, QTime(18, 10)) << _utc(summer, QTime(18, 50)) << false << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local alpha-2") << "ch" << zurich << "08:00" << "18:00" << _utc(summer, QTime(6, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    // Overnight 22:00-06:00 into the switch day, which ends at 04:00 UTC in Zurich, and at 06:00 UTC in the Azores
    // where it starts at 23:00 UTC
    QTest::newRow("local overnight") << "CHE" << zurich << "22:00" << "06:00" << _utc(QDate(2026, 3, 29), QTime(3, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local overnight after, in utc") << "CHE" << zurich << "22:00" << "06:00" << _utc(QDate(2026, 3, 29), QTime(4, 30)) << none << true << QByteArray("Europe/Zurich") << false;
    QTest::newRow("local overnight azores") << "PRT" << QPointF(-25.7, 37.7) << "22:00" << "06:00" << _utc(QDate(2026, 3, 29), QTime(5, 30)) << none << true
                                            << QByteArray("Atlantic/Azores") << false;
    QTest::newRow("local overnight azores after") << "PRT" << QPointF(-25.7, 37.7) << "22:00" << "06:00" << _utc(QDate(2026, 3, 29), QTime(6, 30)) << none
                                                  << false << QByteArray("Atlantic/Azores") << false;
    // The Canary Islands are an hour behind the mainland of Spain
    QTest::newRow("local madrid") << "ESP" << QPointF(-3.7, 40.4) << "08:00" << "18:00" << _utc(summer, QTime(6, 30)) << none << true << QByteArray("Europe/Madrid") << false;
    QTest::newRow("local canary") << "ESP" << QPointF(-15.4, 28.1) << "08:00" << "18:00" << _utc(summer, QTime(6, 30)) << none << false << QByteArray("Atlantic/Canary") << false;
    QTest::newRow("local canary start") << "ESP" << QPointF(-15.4, 28.1) << "08:00" << "18:00" << _utc(summer, QTime(7, 30)) << none << true << QByteArray("Atlantic/Canary") << false;
    // UTC and fixed offsets don't change
    QTest::newRow("utc winter") << "CHE" << zurich << "08:00Z" << "18:00Z" << _utc(winter, QTime(7, 30)) << none << false << QByteArray() << false;
    QTest::newRow("utc summer") << "CHE" << zurich << "08:00Z" << "18:00Z" << _utc(summer, QTime(8, 30)) << none << true << QByteArray() << false;
    QTest::newRow("utc summer end") << "CHE" << zurich << "08:00Z" << "18:00Z" << _utc(summer, QTime(17, 30)) << none << true << QByteArray() << false;
    QTest::newRow("utc summer local start") << "CHE" << zurich << "08:00Z" << "18:00Z" << _utc(summer, QTime(6, 30)) << none << false << QByteArray() << false;
    QTest::newRow("offset summer") << "CHE" << zurich << "08:00+01:00" << "18:00+01:00" << _utc(summer, QTime(6, 30)) << none << false << QByteArray() << false;
    QTest::newRow("offset summer start") << "CHE" << zurich << "08:00+01:00" << "18:00+01:00" << _utc(summer, QTime(7, 30)) << none << true << QByteArray() << false;
    QTest::newRow("offset summer after") << "CHE" << zurich << "08:00+01:00" << "18:00+01:00" << _utc(summer, QTime(17, 30)) << none << false << QByteArray() << false;
    QTest::newRow("offset and local") << "CHE" << zurich << "08:00" << "18:00+01:00" << _utc(summer, QTime(6, 30)) << none << false << QByteArray() << false;
    // Without the time zone of the country, local times are taken as UTC
    QTest::newRow("unknown country") << "XXX" << zurich << "08:00" << "18:00" << _utc(summer, QTime(7, 30)) << none << false << QByteArray() << true;
    QTest::newRow("unknown country start") << "XXX" << zurich << "08:00" << "18:00" << _utc(summer, QTime(8, 30)) << none << true << QByteArray() << true;
    QTest::newRow("unknown country local start") << "XXX" << zurich << "08:00" << "18:00" << _utc(summer, QTime(6, 30)) << none << false << QByteArray() << true;
    QTest::newRow("several time zones") << "USA" << QPointF(-77, 39) << "08:00" << "18:00" << _utc(summer, QTime(8, 30)) << none << true << QByteArray() << true;
    QTest::newRow("no country") << "" << zurich << "08:00" << "18:00" << _utc(summer, QTime(7, 30)) << none << false << QByteArray() << true;
}

void GeoZoneGeometryTest::_testScheduleTimeZones()
{
    QFETCH(QString, country);
    QFETCH(QPointF, center);
    QFETCH(QString, startTime);
    QFETCH(QString, endTime);
    QFETCH(QDateTime, time);
    QFETCH(QDateTime, end);
    QFETCH(bool, active);
    QFETCH(QByteArray, timeZone);
    QFETCH(bool, issue);

    const QString document = QStringLiteral(R"({ "features": [ { "identifier": "T", "country": "%1", "restriction": "PROHIBITED",
        "applicability": [ { "permanent": "NO", "schedule": [ { "day": ["ANY"], "startTime": "%2", "endTime": "%3" } ] } ],
        "geometry": [ { "horizontalProjection": { "type": "Circle", "center": [%4, %5], "radius": 100 } } ] } ] })")
                                 .arg(country, startTime, endTime).arg(center.x()).arg(center.y());
    GeoZoneParser::Result result;
    QString errorString;
    QVERIFY2(GeoZoneParser::parse(document.toUtf8(), result, errorString), qPrintable(errorString));
    const GeoZone::DailyPeriod &period = result.zones[0].applicability[0].schedule[0];
    QCOMPARE(period.timeZone.isValid() ? period.timeZone.id() : QByteArray(), timeZone);
    QCOMPARE(period.timeZoneAssumed, !timeZone.isEmpty());
    QCOMPARE(result.zones[0].issues.count(), issue ? 1 : 0);

    const GeoZone zone(result.zones[0]);
    QCOMPARE(end.isValid() ? zone.isActiveDuring(time, end) : zone.isActiveAt(time), active);
    if (!timeZone.isEmpty()) {
        QVERIFY2(GeoZoneSchedule::text(zone.data().applicability).endsWith(QStringLiteral("%1 (time zone assumed)").arg(QString::fromLatin1(timeZone))), qPrintable(GeoZoneSchedule::text(zone.data().applicability)));
    }

    // Restored from the parse cache like when parsed
    QByteArray bytes;
    {
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream << period;
    }
    QDataStream stream(bytes);
    GeoZone::DailyPeriod restored;
    stream >> restored;
    QCOMPARE(restored.timeZone, period.timeZone);
    QCOMPARE(restored.timeZoneAssumed, period.timeZoneAssumed);
    QCOMPARE(restored.startTime, period.startTime);
}

void GeoZoneGeometryTest::_testDailyWindowEnds_data()
{
    QTest::addColumn<QString>("day");
    QTest::addColumn<QString>("startTime");
    QTest::addColumn<QString>("endTime");
    QTest::addColumn<QDateTime>("time");
    QTest::addColumn<bool>("active");
    QTest::addColumn<QByteArray>("timeZone");    ///< Of the times instead of UTC, empty without

    const QDate monday(2026, 6, 1);
    const QDate tuesday = monday.addDays(1);
    const auto at = [](const QDate &date, int hour, int minute, int second = 0, int msec = 0) {
        return QDateTime(date, QTime(hour, minute, second, msec), QTimeZone::UTC);
    };
    // However the end of the day is published, the zone applies up to midnight, when the next day's period starts
    QTest::newRow("24:00 last second") << "ANY" << "00:00Z" << "24:00Z" << at(monday, 23, 59, 59, 500) << true << QByteArray();
    QTest::newRow("24:00 last millisecond") << "ANY" << "00:00Z" << "24:00Z" << at(monday, 23, 59, 59, 999) << true << QByteArray();
    QTest::newRow("24:00 midnight") << "ANY" << "00:00Z" << "24:00Z" << at(tuesday, 0, 0) << true << QByteArray();
    QTest::newRow("23:59:59 last second") << "ANY" << "00:00Z" << "23:59:59Z" << at(monday, 23, 59, 59, 500) << true << QByteArray();
    QTest::newRow("23:59:59.99 last second") << "ANY" << "00:00:00.00Z" << "23:59:59.99Z" << at(monday, 23, 59, 59, 995) << true << QByteArray();
    QTest::newRow("23:59 last minute") << "ANY" << "00:00Z" << "23:59Z" << at(monday, 23, 59, 30) << true << QByteArray();
    QTest::newRow("23:59 last millisecond") << "ANY" << "00:00Z" << "23:59Z" << at(monday, 23, 59, 59, 999) << true << QByteArray();
    // Only on its day
    QTest::newRow("24:00 monday") << "MON" << "00:00Z" << "24:00Z" << at(monday, 23, 59, 59, 999) << true << QByteArray();
    QTest::newRow("24:00 tuesday") << "MON" << "00:00Z" << "24:00Z" << at(tuesday, 0, 0) << false << QByteArray();
    QTest::newRow("24:00 sunday") << "MON" << "00:00Z" << "24:00Z" << at(monday.addDays(-1), 23, 59, 59, 999) << false << QByteArray();
    QTest::newRow("24:00 offset") << "SUN" << "00:00+01:00" << "24:00+01:00" << at(QDate(2026, 3, 29), 22, 59, 59, 500) << true << QByteArray();
    QTest::newRow("24:00 offset after") << "SUN" << "00:00+01:00" << "24:00+01:00" << at(QDate(2026, 3, 29), 23, 0) << false << QByteArray();
    // The Sunday daylight saving time begins on is an hour shorter in Zurich, from 23:00 to 22:00 UTC
    const QByteArray zurich("Europe/Zurich");
    QTest::newRow("24:00 short day start") << "SUN" << "00:00Z" << "24:00Z" << at(QDate(2026, 3, 28), 23, 0) << true << zurich;
    QTest::newRow("24:00 short day last second") << "SUN" << "00:00Z" << "24:00Z" << at(QDate(2026, 3, 29), 21, 59, 59, 500) << true << zurich;
    QTest::newRow("24:00 short day after") << "SUN" << "00:00Z" << "24:00Z" << at(QDate(2026, 3, 29), 22, 0) << false << zurich;
    QTest::newRow("00:00-00:00 short day last second") << "SUN" << "00:00Z" << "00:00Z" << at(QDate(2026, 3, 29), 21, 59, 59, 500) << true << zurich;

    // Equal start and end times are a whole day, from midnight or from another time
    QTest::newRow("00:00-00:00 noon") << "ANY" << "00:00Z" << "00:00Z" << at(monday, 12, 0) << true << QByteArray();
    QTest::newRow("00:00-00:00 last second") << "ANY" << "00:00Z" << "00:00Z" << at(monday, 23, 59, 59, 500) << true << QByteArray();
    QTest::newRow("00:00-00:00 monday") << "MON" << "00:00Z" << "00:00Z" << at(monday, 18, 0) << true << QByteArray();
    QTest::newRow("00:00-00:00 tuesday") << "MON" << "00:00Z" << "00:00Z" << at(tuesday, 0, 0, 1) << false << QByteArray();
    QTest::newRow("08:00-08:00 before") << "ANY" << "08:00Z" << "08:00Z" << at(monday, 7, 0) << true << QByteArray();
    QTest::newRow("08:00-08:00 monday") << "MON" << "08:00Z" << "08:00Z" << at(tuesday, 7, 0) << true << QByteArray();
    QTest::newRow("08:00-08:00 monday before") << "MON" << "08:00Z" << "08:00Z" << at(monday, 7, 0) << false << QByteArray();
    QTest::newRow("08:00-08:00 tuesday") << "MON" << "08:00Z" << "08:00Z" << at(tuesday, 8, 0, 1) << false << QByteArray();
    QTest::newRow("no start-00:00") << "ANY" << "" << "00:00Z" << at(monday, 12, 0) << true << QByteArray();

    // Other end times stand for their second: a period starting at the next one follows without a gap
    QTest::newRow("end second") << "ANY" << "08:00Z" << "11:59:59Z" << at(monday, 11, 59, 59, 900) << true << QByteArray();
    QTest::newRow("after end second") << "ANY" << "08:00Z" << "11:59:59Z" << at(monday, 12, 0) << false << QByteArray();
    QTest::newRow("end minute") << "ANY" << "08:00Z" << "17:00Z" << at(monday, 17, 0, 0, 500) << true << QByteArray();
    QTest::newRow("after end minute") << "ANY" << "08:00Z" << "17:00Z" << at(monday, 17, 0, 1) << false << QByteArray();
    QTest::newRow("before start") << "ANY" << "08:00Z" << "17:00Z" << at(monday, 7, 59, 59, 999) << false << QByteArray();
    // Ends before the start still wrap past midnight, to the end of the next day in its last minute
    QTest::newRow("wrap") << "MON" << "22:00Z" << "02:00Z" << at(tuesday, 2, 0, 0, 500) << true << QByteArray();
    QTest::newRow("after wrap") << "MON" << "22:00Z" << "02:00Z" << at(tuesday, 2, 0, 1) << false << QByteArray();
    QTest::newRow("wrap in last minute") << "MON" << "23:59:30Z" << "23:59:00Z" << at(tuesday, 12, 0) << true << QByteArray();
    QTest::newRow("wrap in last minute before") << "MON" << "23:59:30Z" << "23:59:00Z" << at(monday, 23, 59, 29) << false << QByteArray();
}

void GeoZoneGeometryTest::_testDailyWindowEnds()
{
    QFETCH(QString, day);
    QFETCH(QString, startTime);
    QFETCH(QString, endTime);
    QFETCH(QDateTime, time);
    QFETCH(bool, active);
    QFETCH(QByteArray, timeZone);

    QJsonObject daily{ { "day", QJsonArray{ day } }, { "endTime", endTime } };
    if (!startTime.isEmpty()) {
        daily.insert(QStringLiteral("startTime"), startTime);
    }
    QJsonObject feature = _circleFeature(QStringLiteral("T"), QStringLiteral("PROHIBITED"), QGeoCoordinate(47.37, 8.54), 100);
    feature.insert(QStringLiteral("applicability"), QJsonArray{ QJsonObject{ { "permanent", "NO" }, { "schedule", QJsonArray{ daily } } } });
    GeoZoneParser::Result result;
    QString errorString;
    QVERIFY2(GeoZoneParser::parse(QJsonDocument(QJsonObject{ { "features", QJsonArray{ feature } } }).toJson(), result, errorString), qPrintable(errorString));
    QCOMPARE(result.zones.count(), 1);
    QCOMPARE(result.zones[0].applicability.count(), 1);
    QCOMPARE(result.zones[0].applicability[0].schedule.count(), 1);
    if (!timeZone.isEmpty()) {
        const QTimeZone publishedTimeZone(timeZone);
        QVERIFY(publishedTimeZone.isValid());
        result.zones[0].applicability[0].schedule[0].timeZone = publishedTimeZone;
    }

    const GeoZone zone(result.zones.constFirst());
    QCOMPARE(zone.isActiveAt(time), active);
    // The checks of an interval and of a time agree
    QCOMPARE(zone.isActiveDuring(time, time), active);
    QCOMPARE(zone.isActiveThroughout(time, time), active);
}

void GeoZoneGeometryTest::_testScheduleCacheValidation_data()
{
    QTest::addColumn<QList<int>>("days");
    QTest::addColumn<QByteArray>("timeZone");
    QTest::addColumn<bool>("valid");

    QTest::newRow("any day") << QList<int>{} << QByteArray() << true;
    QTest::newRow("week") << QList<int>{ Qt::Monday, Qt::Sunday } << QByteArray() << true;
    QTest::newRow("time zone") << QList<int>{ Qt::Friday } << QByteArray("Europe/Zurich") << true;
    // A day which no date has would make the period never apply
    QTest::newRow("day 0") << QList<int>{ 0 } << QByteArray() << false;
    QTest::newRow("day 8") << QList<int>{ Qt::Monday, 8 } << QByteArray() << false;
    QTest::newRow("negative day") << QList<int>{ -3 } << QByteArray() << false;
    // Without its time zone the local times of a period would be read as UTC
    QTest::newRow("unknown time zone") << QList<int>{ Qt::Monday } << QByteArray("Nowhere/Atlantis") << false;
    QTest::newRow("damaged time zone") << QList<int>{} << QByteArray("\x01\xff") << false;
}

void GeoZoneGeometryTest::_testScheduleCacheValidation()
{
    QFETCH(QList<int>, days);
    QFETCH(QByteArray, timeZone);
    QFETCH(bool, valid);

    // As GeoZoneSchedule writes a daily period
    QByteArray bytes;
    {
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream << static_cast<quint32>(days.count());
        for (const int day : std::as_const(days)) {
            stream << static_cast<qint32>(day);
        }
        stream << QTime(8, 0) << QTime(18, 0) << qint32{ 0 } << QString() << QString() << timeZone << false;
    }
    {
        QDataStream stream(bytes);
        GeoZone::DailyPeriod period;
        stream >> period;
        QCOMPARE(stream.status(), valid ? QDataStream::Ok : QDataStream::ReadCorruptData);
        if (valid) {
            QCOMPARE(period.days, days);
            QCOMPARE(period.timeZone.isValid() ? period.timeZone.id() : QByteArray(), timeZone);
            QCOMPARE(period.endTime, QTime(18, 0));
        }
    }

    // The zone with the period fails too, so that the parse cache is discarded and the file parsed again
    GeoZone::DailyPeriod written;
    written.days = { Qt::Monday };
    written.startTime = QTime(8, 0);
    written.endTime = QTime(18, 0);
    GeoZone::Data data;
    data.identifier = QStringLiteral("Z");
    data.applicability.append(GeoZone::TimePeriod{ false, QDateTime(), QDateTime(), { written } });
    QByteArray zoneBytes;
    {
        QDataStream stream(&zoneBytes, QIODevice::WriteOnly);
        stream << data;
    }
    QByteArray periodBytes;
    {
        QDataStream stream(&periodBytes, QIODevice::WriteOnly);
        stream << written;
    }
    const qsizetype offset = zoneBytes.indexOf(periodBytes);
    QVERIFY(offset > 0);
    zoneBytes.replace(offset, periodBytes.size(), bytes);
    QDataStream stream(zoneBytes);
    GeoZone::Data restored;
    stream >> restored;
    QCOMPARE(stream.status(), valid ? QDataStream::Ok : QDataStream::ReadCorruptData);
    QCOMPARE(restored.applicability.count(), valid ? 1 : 0);
}

void GeoZoneGeometryTest::_testOutwardSimplification()
{
    // @return Why the simplified ring doesn't enclose the original one within the tolerance, empty when it does. The
    //         caller asserts it, since an assertion in a lambda only returns from the lambda.
    const auto enclosureFault = [](const QList<QGeoCoordinate> &original, const QList<QGeoCoordinate> &simplified, double tolerance) {
        if (original.isEmpty() || simplified.isEmpty()) {
            return QStringLiteral("empty ring");
        }
        const GeoZoneGeometry::LocalProjection projection(original.first());
        const QList<QPointF> originalPoints = projection.toLocal(original);
        const QList<QPointF> simplifiedPoints = projection.toLocal(simplified);
        if (!GeoZoneGeometry::isSimple(simplifiedPoints)) {
            return QStringLiteral("the simplified ring crosses itself");
        }
        for (qsizetype i = 0; i < originalPoints.count(); i++) {
            if (!GeoZoneGeometry::ringContains(simplifiedPoints, originalPoints[i])) {
                return QStringLiteral("vertex %1 is outside the simplified ring").arg(i);
            }
            if (GeoZoneGeometry::segmentIntersectsRing(originalPoints[i], originalPoints[(i + 1) % originalPoints.count()], simplifiedPoints)) {
                return QStringLiteral("the edge from vertex %1 crosses the simplified ring").arg(i);
            }
        }
        // Expanded by no more than twice the tolerance
        for (qsizetype i = 0; i < simplifiedPoints.count(); i++) {
            const double distance = GeoZoneGeometry::distanceToRing(simplifiedPoints[i], originalPoints);
            if (distance > ((2 * tolerance) + 1)) {
                return QStringLiteral("simplified vertex %1 is %2 m from the original ring").arg(i).arg(distance);
            }
        }
        return QString();
    };

    // Circle published as a polygon
    const QList<QGeoCoordinate> circle = _circleRing(QGeoCoordinate(47, 8), 500, 64);
    const QList<QGeoCoordinate> simplifiedCircle = GeoZoneGeometry::simplifyOutward(circle, 25);
    QVERIFY(simplifiedCircle.count() < 20);
    QCOMPARE(enclosureFault(circle, simplifiedCircle, 25), QString());

    // Concave star with a jagged boundary
    QList<QGeoCoordinate> star;
    for (int i = 0; i < 200; i++) {
        const double radius = ((i % 2) ? 400 : 395) + ((i % 40) < 20 ? 300 : 0);
        star.append(QGeoCoordinate(47, 8).atDistanceAndAzimuth(radius, i * 360.0 / 200));
    }
    const QList<QGeoCoordinate> simplifiedStar = GeoZoneGeometry::simplifyOutward(star, 10);
    QVERIFY(simplifiedStar.count() < star.count() / 2);
    QCOMPARE(enclosureFault(star, simplifiedStar, 10), QString());

    // U shape with a notch narrower than the tolerance and sharp corners
    const QGeoCoordinate origin(47, 8);
    QList<QGeoCoordinate> notch;
    const QList<QPointF> notchPoints = { { 0, 0 }, { 1000, 0 }, { 1000, 1000 }, { 510, 1000 }, { 510, 100 }, { 500, 100 }, { 500, 1000 }, { 0, 1000 } };
    const GeoZoneGeometry::LocalProjection projection(origin);
    for (const QPointF &point : notchPoints) {
        // Densify the edges so there is something to simplify
        notch.append(projection.toGeo(point));
    }
    QList<QGeoCoordinate> denseNotch;
    for (qsizetype i = 0; i < notch.count(); i++) {
        const QPointF a = projection.toLocal(notch[i]);
        const QPointF b = projection.toLocal(notch[(i + 1) % notch.count()]);
        for (int step = 0; step < 10; step++) {
            denseNotch.append(projection.toGeo(a + ((b - a) * (step / 10.0)) + QPointF((step % 2) * 2, 0)));
        }
    }
    const QList<QGeoCoordinate> simplifiedNotch = GeoZoneGeometry::simplifyOutward(denseNotch, 25);
    QVERIFY(simplifiedNotch.count() < denseNotch.count());
    QCOMPARE(enclosureFault(denseNotch, simplifiedNotch, 25), QString());
    // The check finds a ring which doesn't enclose the original one
    QVERIFY(!enclosureFault(circle, _circleRing(QGeoCoordinate(47, 8), 400, 16), 25).isEmpty());

    // Nothing to do
    QCOMPARE(GeoZoneGeometry::simplifyOutward(circle, 0), circle);
    const QList<QGeoCoordinate> triangle = { QGeoCoordinate(47, 8), QGeoCoordinate(47.01, 8), QGeoCoordinate(47, 8.01) };
    QCOMPARE(GeoZoneGeometry::simplifyOutward(triangle, 25), triangle);
}

void GeoZoneGeometryTest::_testSpatialIndex()
{
    // Random circles from a few meters to a hundred kilometers, and a box crossing many cells
    ZoneOwner zoneParent;
    QList<GeoZone*> zones;
    quint32 seed = 12345;
    const auto random = [&seed]() {
        seed = (seed * 1103515245u) + 12345u;
        return static_cast<double>((seed >> 8) & 0xFFFF) / 0xFFFF;
    };
    for (int i = 0; i < 3000; i++) {
        GeoZone::Volume volume;
        volume.isCircle = true;
        volume.center = QGeoCoordinate(45 + (random() * 5), 5 + (random() * 8));
        volume.radius = (i % 500 == 0) ? 100000 : (10 + (random() * 3000));
        GeoZone::Data data;
        data.identifier = QString::number(i);
        data.restriction = (i % 2) ? GeoZone::Prohibited : GeoZone::Conditional;
        data.volumes.append(volume);
        zones.append(zoneParent.add(data));
    }

    GeoZoneIndex index;
    index.build(zones);
    for (int i = 0; i < 200; i++) {
        const double south = 44 + (random() * 7);
        const double west = 4 + (random() * 10);
        const double size = (i % 20 == 0) ? 10 : (random() * 0.5);
        const QGeoRectangle area(QGeoCoordinate(south + size, west), QGeoCoordinate(south, west + size));

        QList<int> expected;
        for (int j = 0; j < zones.count(); j++) {
            const QGeoRectangle box = zones[j]->boundingBox();
            if ((box.topLeft().longitude() <= area.bottomRight().longitude()) && (area.topLeft().longitude() <= box.bottomRight().longitude()) &&
                (box.bottomRight().latitude() <= area.topLeft().latitude()) && (area.bottomRight().latitude() <= box.topLeft().latitude())) {
                expected.append(j);
            }
        }
        QCOMPARE(index.query(area), expected);
    }

    // A point query matches the zones containing it in their bounding box
    const QGeoCoordinate point = zones[1]->data().volumes[0].center;
    QVERIFY(index.query(point.latitude(), point.longitude(), point.latitude(), point.longitude()).contains(1));
    QVERIFY(index.query(QGeoRectangle()).isEmpty());
}

void GeoZoneGeometryTest::_testExclusionShapes()
{
    const GeoZoneParser::Result ed269 = _parseResource(QStringLiteral("ed269_test.json"));
    const GeoZoneParser::Result ed318 = _parseResource(QStringLiteral("ed318_test.json"));
    QCOMPARE(ed269.zones.count(), 3);
    QCOMPARE(ed318.zones.count(), 3);

    // Both volumes share the footprint, and the counter-clockwise ring is reversed to clockwise
    const GeoZone prohibited(ed269.zones[0]);
    const QList<QList<QGeoCoordinate>> polygons = prohibited.exclusionPolygons();
    QCOMPARE(polygons.count(), 1);
    QList<QGeoCoordinate> expected = GeoZone::toCoordinates(ed269.zones[0].volumes[0].rings[0]);
    std::reverse(expected.begin(), expected.end());
    QCOMPARE(polygons[0], expected);
    QVERIFY(prohibited.exclusionCircles().isEmpty());

    const GeoZone circle(ed269.zones[1]);
    QVERIFY(circle.exclusionPolygons().isEmpty());
    QCOMPARE(circle.exclusionCircles().count(), 1);
    QCOMPARE(circle.exclusionCircles()[0].radius(), 1000 * 0.3048);

    // Holes are dropped so the whole outer boundary is excluded
    const GeoZone multiPolygon(ed318.zones[1]);
    const QList<QList<QGeoCoordinate>> multiPolygons = multiPolygon.exclusionPolygons();
    QCOMPARE(multiPolygons.count(), 2);
    QCOMPARE(multiPolygons[0].count(), 4);
    QCOMPARE(multiPolygons[1].count(), 3);

    // Simplifications are cached by tolerance rounded to a tenth of a meter, for the last few tolerances
    QList<QGeoCoordinate> round;
    for (int i = 0; i < 100; i++) {
        round.append(QGeoCoordinate(47, 8).atDistanceAndAzimuth(1000, i * 3.6));
    }
    GeoZone::Data roundData;
    roundData.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing(round) } });
    const GeoZone roundZone(roundData);
    const QList<QList<QGeoCoordinate>> simplified = roundZone.exclusionPolygons(20.04);
    QVERIFY(simplified.constFirst().count() < 100);
    QVERIFY(roundZone.exclusionPolygons(19.98).isSharedWith(simplified));
    for (qsizetype i = 1; i <= GeoZone::simplifiedCacheSize; i++) {
        (void) roundZone.exclusionPolygons(20.0 + (10.0 * static_cast<double>(i)));
    }
    const QList<QList<QGeoCoordinate>> again = roundZone.exclusionPolygons(20.0);
    QVERIFY(!again.isSharedWith(simplified));
    QCOMPARE(again, simplified);
}

void GeoZoneGeometryTest::_testFenceCapacity()
{
    using namespace GeoZoneFences;

    // Items and ArduPilot storage of polygons, circles and the return point
    Usage usage;
    usage.addPolygon(4);
    usage.addCircle();
    usage.addReturnPoint();
    QCOMPARE(usage, (Usage{ 6, 34 + 13 + 9, 4 }));

    // PX4 stores 64 items from v1.15 and 63 before. Without the version the smaller is assumed, as an estimate.
    const auto polygonOf = [](int vertexCount) {
        Usage polygon;
        polygon.addPolygon(vertexCount);
        return polygon;
    };
    QVERIFY(Capacity::px4(1, 15).fits(polygonOf(64)));
    QVERIFY(!Capacity::px4(1, 15).fits(polygonOf(64) + usage));
    QVERIFY(!Capacity::px4(1, 15).estimated);
    QCOMPARE(Capacity::px4(2, 0).maxItems, Capacity::px4MaxItems);
    QCOMPARE(Capacity::px4(1, 14).maxItems, 63);
    QVERIFY(!Capacity::px4(1, 14).estimated);
    QVERIFY(!Capacity::px4(1, 14).fits(polygonOf(64)));
    QCOMPARE(Capacity::px4().maxItems, 63);
    QVERIFY(Capacity::px4().estimated);
    QVERIFY(Capacity::px4(1, -1).estimated);

    // ArduPilot doesn't report its fence storage: what flight controllers with 8 KB of storage have is assumed, 304 bytes
    // for copters, whose item limit leaves out the 4 byte header. The polygon bytes fill the storage before the items.
    const Capacity copter = Capacity::arduPilot(true);
    QCOMPARE(copter.storageBytes, 304);
    QCOMPARE(copter.maxItems, 37);
    QVERIFY(copter.estimated);
    QVERIFY(copter.fits(polygonOf(37)));
    QVERIFY(!copter.fits(polygonOf(38)));
    QCOMPARE(Capacity::arduPilot(false).storageBytes, 416);
    QCOMPARE(Capacity::arduPilot(false).maxItems, 51);
    // Fences stored on the SD card hold more, but no polygon of more than 255 vertices
    const Capacity sdCard = Capacity::arduPilot(true, 4);
    QVERIFY(!sdCard.estimated);
    QCOMPARE(sdCard.storageBytes, 4096);
    QCOMPARE(sdCard.maxItems, 511);
    QVERIFY(sdCard.fits(polygonOf(255)));
    QVERIFY(!sdCard.fits(polygonOf(256)));
    // ... at most what ArduPilot addresses, whatever the parameter says
    QCOMPARE(Capacity::arduPilot(true, 64).storageBytes, Capacity::arduPilotMaxBytes);
    QCOMPARE(Capacity::arduPilot(true, (std::numeric_limits<int>::max)()).storageBytes, Capacity::arduPilotMaxBytes);
    QVERIFY(Capacity::arduPilot(true, -3).estimated);
    // Without a vehicle the fence fits both, without circles
    QVERIFY(!Capacity::conservative().circles);
    QVERIFY(Capacity::conservative().estimated);
    QVERIFY(Capacity::conservative().fits(polygonOf(37)));
    QVERIFY(!Capacity::conservative().fits(polygonOf(38)));
    QVERIFY(Capacity::unsupported().fits(Usage()));
    QVERIFY(!Capacity::unsupported().fits(usage));

    // A vehicle rejecting a fence for lack of room stores less than assumed: the next smaller storage known which
    // doesn't hold the fence, as an estimate
    Capacity reduced = Capacity::px4(1, 15).reducedBelow(polygonOf(64));
    QCOMPARE(reduced.maxItems, 63);
    QVERIFY(reduced.estimated && reduced.reduced);
    reduced = reduced.reducedBelow(polygonOf(40));
    QCOMPARE(reduced.maxItems, Capacity::px4ConstrainedMaxItems);
    reduced = reduced.reducedBelow(polygonOf(12));
    QCOMPARE(reduced.maxItems, 11);
    QCOMPARE(reduced.reducedBelow(polygonOf(1)).maxItems, 1);
    // ... for ArduPilot the fence storage of the next smaller flight controllers: 160 bytes after a fence of 30 points
    // which the 304 bytes assumed for a copter should hold
    reduced = copter.reducedBelow(polygonOf(30));
    QCOMPARE(reduced.storageBytes, 160);
    QCOMPARE(reduced.maxItems, 19);
    QVERIFY(reduced.estimated && reduced.reduced);
    QVERIFY(!reduced.fits(polygonOf(30)));
    reduced = reduced.reducedBelow(polygonOf(4));
    QCOMPARE(reduced.storageBytes, Capacity::arduPilotPolygonBytes + (4 * Capacity::arduPilotVertexBytes) + Capacity::arduPilotFixedBytes - 1);
    QVERIFY(!reduced.fits(polygonOf(4)));
    // ... also when the fence was to be on the SD card, like without the card: what the largest flight controllers
    // store, then the next smaller ones
    reduced = sdCard.reducedBelow(polygonOf(200));
    QCOMPARE(reduced.storageBytes, 672);
    QVERIFY(reduced.estimated);
    reduced = reduced.reducedBelow(polygonOf(60));
    QCOMPARE(reduced.storageBytes, 416);
    QCOMPARE(reduced.reducedBelow(polygonOf(40)).storageBytes, 304);

    // Circles become polygons enclosing them for vehicles without fence circles, fewer vertices when simplified
    ZoneOwner owner;
    GeoZone::Volume circleVolume;
    circleVolume.isCircle = true;
    circleVolume.center = QGeoCoordinate(47, 8);
    circleVolume.radius = 500;
    GeoZone::Data circleData;
    circleData.restriction = GeoZone::Prohibited;
    circleData.volumes = { circleVolume };
    const GeoZone *const circle = owner.add(circleData);
    const ZoneFences asCircle = zoneFences(circle);
    QCOMPARE(asCircle.circles.count(), 1);
    QVERIFY(asCircle.polygons.isEmpty());
    const ZoneFences asPolygon = zoneFences(circle, 0, true);
    QVERIFY(asPolygon.circles.isEmpty());
    QCOMPARE(asPolygon.polygons.count(), 1);
    const ZoneFences simplifiedPolygon = zoneFences(circle, 50, true);
    QVERIFY(simplifiedPolygon.polygons.first().count() < asPolygon.polygons.first().count());
    QVERIFY(simplifiedPolygon.polygons.first().count() >= minCircleVertices);
    for (const ZoneFences &fences : { asPolygon, simplifiedPolygon }) {
        QVERIFY(fencesCover(fences, circle));
        for (const QGeoCoordinate &vertex : fences.polygons.first()) {
            QVERIFY(vertex.distanceTo(circleVolume.center) > circleVolume.radius);
        }
        // Edges stay outside the circle
        const GeoZoneGeometry::LocalProjection projection(circleVolume.center);
        QVERIFY(GeoZoneGeometry::distanceToRing(QPointF(0, 0), projection.toLocal(fences.polygons.first())) >= circleVolume.radius);
    }
    QVERIFY(GeoZoneGeometry::signedArea(asPolygon.polygons.first()) < 0);

    // Simplified fences of a jagged polygon never cut into it, whatever the tolerance
    QList<QGeoCoordinate> star;
    for (int i = 0; i < 120; i++) {
        const double radius = ((i % 2) ? 400 : 380) + ((i % 30) < 15 ? 250 : 0);
        star.append(QGeoCoordinate(47, 8).atDistanceAndAzimuth(radius, i * 360.0 / 120));
    }
    GeoZone::Volume starVolume;
    starVolume.rings.append(GeoZone::toRing(star));
    GeoZone::Data starData;
    starData.restriction = GeoZone::Prohibited;
    starData.volumes = { starVolume };
    const GeoZone *const starZone = owner.add(starData);
    qsizetype previousCount = star.count() + 1;
    for (const double tolerance : { 0.0, 10.0, 25.0, 50.0, 100.0 }) {
        const ZoneFences fences = zoneFences(starZone, tolerance);
        QCOMPARE(fences.polygons.count(), 1);
        QVERIFY(fences.polygons.first().count() <= previousCount);
        previousCount = fences.polygons.first().count();
        QVERIFY(fencesCover(fences, starZone));
        const GeoZoneGeometry::LocalProjection projection(star.first());
        const QList<QPointF> ring = projection.toLocal(fences.polygons.first());
        for (const QGeoCoordinate &vertex : star) {
            const QPointF point = projection.toLocal(vertex);
            QVERIFY(GeoZoneGeometry::ringContains(ring, point) || (GeoZoneGeometry::distanceToRing(point, ring) <= boundaryTolerance));
        }
    }
    QVERIFY(previousCount < star.count() / 4);
}

void GeoZoneGeometryTest::_testFenceCoversOverlaps()
{
    using namespace GeoZoneFences;

    ZoneOwner owner;
    const QGeoCoordinate origin(47, 8);
    const auto polygonZone = [&owner, &origin](const QList<QPointF> &points) {
        QList<QGeoCoordinate> ring;
        for (const QPointF &point : points) {
            ring.append(_offsetFrom(origin, point.y(), point.x()));
        }
        GeoZone::Volume volume;
        volume.rings.append(GeoZone::toRing(ring));
        GeoZone::Data data;
        data.restriction = GeoZone::Prohibited;
        data.volumes = { volume };
        return static_cast<const GeoZone*>(owner.add(data));
    };

    // A boundary going around its middle twice: a square of 400 m, then one of 200 m inside it. The zone includes the
    // middle, which the even-odd rule of the autopilots leaves out of a fence with that boundary.
    const GeoZone *const twice = polygonZone({ { -200, -200 }, { 200, -200 }, { 200, 200 }, { -200, 200 }, { -100, -100 }, { 100, -100 }, { 100, 100 }, { -100, 100 } });
    QVERIFY(twice->contains(origin));
    const ZoneFences twiceFences = zoneFences(twice);
    QCOMPARE(twiceFences.polygons.count(), 1);
    const GeoZoneGeometry::LocalProjection projection(origin);
    QVERIFY(!GeoZoneGeometry::ringContains(projection.toLocal(twiceFences.polygons.constFirst()), QPointF(0, 0), Qt::OddEvenFill));
    // So the fence made of the zone's own boundary doesn't cover it
    QVERIFY(!fencesCover(twiceFences, twice));
    // Nor a zone around the middle whose boundary stays in the part enclosed once, through the crossing of the fence
    const GeoZone *const around = polygonZone({ { 150, -150 }, { 150, 150 }, { -150, 150 }, { -400.0 / 3, 0 }, { -150, -150 } });
    QVERIFY(around->contains(origin));
    QVERIFY(!fencesCover(twiceFences, around));
    // While it covers a zone in the part enclosed once
    QVERIFY(fencesCover(twiceFences, polygonZone({ { 120, -30 }, { 180, -30 }, { 180, 30 }, { 120, 30 } })));
    // A fence enclosing all of it once covers the zone
    const GeoZone *const square = polygonZone({ { -210, -210 }, { 210, -210 }, { 210, 210 }, { -210, 210 } });
    QVERIFY(fencesCover(zoneFences(square), twice));

    // A boundary crossing itself like a figure eight encloses each part once, so its fence covers it
    const GeoZone *const eight = polygonZone({ { -100, -100 }, { 100, 100 }, { 100, -100 }, { -100, 100 } });
    QVERIFY(eight->contains(_offsetFrom(origin, 0, 50)));
    QVERIFY(fencesCover(zoneFences(eight), eight));
}

void GeoZoneGeometryTest::_testFenceSelection()
{
    using namespace GeoZoneFences;

    ZoneOwner owner;
    const QGeoCoordinate origin(47, 8);
    const auto polygonZone = [&owner, &origin](const QString &name, GeoZone::Restriction restriction, double east, double north, int vertexCount, double radius = 200) {
        GeoZone::Volume volume;
        volume.rings.append(GeoZone::toRing(_circleRing(origin.atDistanceAndAzimuth(north, 0).atDistanceAndAzimuth(east, 90), radius, vertexCount)));
        GeoZone::Data data;
        data.name = name;
        data.restriction = restriction;
        data.volumes = { volume };
        return owner.add(data);
    };

    // A flight path heading east from the origin
    const QList<QList<QGeoCoordinate>> flight = { { origin, origin.atDistanceAndAzimuth(10000, 90) } };
    const GeoZone *const enteredRound = polygonZone(QStringLiteral("Prohibited entered"), GeoZone::Prohibited, 3000, 0, 40);
    const GeoZone *const nearProhibited = polygonZone(QStringLiteral("Prohibited near"), GeoZone::Prohibited, 5000, 600, 8);
    const GeoZone *const farProhibited = polygonZone(QStringLiteral("Prohibited far"), GeoZone::Prohibited, 5000, 5000, 4);
    const GeoZone *const fartherProhibited = polygonZone(QStringLiteral("Prohibited farther"), GeoZone::Prohibited, 5000, 8000, 4);
    const GeoZone *const enteredRestricted = polygonZone(QStringLiteral("Authorisation entered"), GeoZone::ReqAuthorisation, 7000, 0, 4);
    const GeoZone *const nearConditional = polygonZone(QStringLiteral("Conditional near"), GeoZone::Conditional, 1000, -500, 12);
    const GeoZone *const smallConditional = polygonZone(QStringLiteral("Conditional small"), GeoZone::Conditional, 1000, -5000, 4);
    const GeoZone *const uSpace = polygonZone(QStringLiteral("U-space"), GeoZone::USpace, 0, 0, 4, 2000);
    const GeoZone *const overflown = polygonZone(QStringLiteral("Overflown"), GeoZone::Prohibited, 9000, 0, 4);
    const GeoZone *const duplicate = polygonZone(QStringLiteral("Prohibited far copy"), GeoZone::Prohibited, 5000, 5000, 4);

    // The evaluated paths enter some zones and only pass above one
    GeoZonePathEvaluator::Result evaluation;
    for (const GeoZone *zone : { enteredRound, enteredRestricted, uSpace }) {
        GeoZonePathEvaluator::ZoneResult result;
        result.zone = zone;
        result.crossings.append(GeoZonePathEvaluator::Crossing());
        result.stretches.append(GeoZonePathEvaluator::Stretch());
        evaluation.zones.append(result);
    }
    GeoZonePathEvaluator::ZoneResult overflownResult;
    overflownResult.zone = overflown;
    overflownResult.stretches.append(GeoZonePathEvaluator::Stretch());
    evaluation.zones.append(overflownResult);

    const QList<const GeoZone*> zones = { uSpace, smallConditional, farProhibited, overflown, nearConditional, enteredRestricted, fartherProhibited, nearProhibited, enteredRound, duplicate };
    const QList<Candidate> candidateList = candidates(zones, evaluation, flight);
    QCOMPARE(candidateList.count(), zones.count());
    // A candidate without zone for a zone which has none: each zone is checked to have one before they are read
    const auto candidateOf = [&candidateList](const GeoZone *zone) {
        const auto candidate = std::find_if(candidateList.cbegin(), candidateList.cend(), [zone](const Candidate &entry) { return entry.zone == zone; });
        return (candidate != candidateList.cend()) ? *candidate : Candidate();
    };
    for (const GeoZone *zone : zones) {
        QCOMPARE(candidateOf(zone).zone, zone);
    }
    QCOMPARE(candidateOf(enteredRound).proximity, Proximity::Entered);
    QCOMPARE(candidateOf(overflown).proximity, Proximity::Overflown);
    QVERIFY(candidateOf(overflown).excluded);
    QCOMPARE(candidateOf(nearProhibited).proximity, Proximity::Near);
    QVERIFY(qAbs(candidateOf(nearProhibited).distance - 400) < 5);
    QCOMPARE(candidateOf(farProhibited).proximity, Proximity::Far);
    QVERIFY(candidateOf(fartherProhibited).distance > candidateOf(farProhibited).distance);
    // Without a flight all zones are far
    const QList<Candidate> withoutFlight = candidates({ nearProhibited }, GeoZonePathEvaluator::Result(), {});
    QCOMPARE(withoutFlight.count(), 1);
    QCOMPARE(withoutFlight.constFirst().proximity, Proximity::Far);

    // Prohibited zones first, entered, near, then by distance, then other restricted zones, then the others
    const auto names = [](const auto &list, auto zoneOf) {
        QStringList result;
        for (const auto &entry : list) {
            result.append(zoneOf(entry)->name());
        }
        return result;
    };
    const auto candidateZone = [](const Candidate &candidate) { return candidate.zone; };
    // The candidates as selections go through them
    const auto sortedByPriority = [](const QList<Candidate> &unsorted) {
        QList<Candidate> sorted;
        for (const Prepared::Entry &entry : prepare(unsorted).entries) {
            sorted.append(entry.candidate);
        }
        return sorted;
    };
    const QStringList priority = { QStringLiteral("Prohibited entered"), QStringLiteral("Overflown"), QStringLiteral("Prohibited near"),
                                   QStringLiteral("Prohibited far"), QStringLiteral("Prohibited far copy"), QStringLiteral("Prohibited farther"),
                                   QStringLiteral("Authorisation entered"), QStringLiteral("Conditional near"), QStringLiteral("Conditional small"),
                                   QStringLiteral("U-space") };
    QCOMPARE(names(sortedByPriority(candidateList), candidateZone), priority);

    // PX4 stores 64 points: the zones fit in priority order, a smaller one after a zone without room still fits
    const auto choiceZone = [](const Choice &choice) { return choice.candidate.zone; };
    const Capacity px4 = Capacity::px4(Capacity::px4FullItemsMajor, Capacity::px4FullItemsMinor);
    Selection selection = select(candidateList, px4);
    QCOMPARE(names(selection.choices, choiceZone), QStringList({ QStringLiteral("Prohibited entered"), QStringLiteral("Prohibited near"), QStringLiteral("Prohibited far"),
                                                                 QStringLiteral("Prohibited farther"), QStringLiteral("Authorisation entered"), QStringLiteral("Conditional small"),
                                                                 QStringLiteral("Overflown"), QStringLiteral("Prohibited far copy"), QStringLiteral("Conditional near"),
                                                                 QStringLiteral("U-space") }));
    QCOMPARE(selection.usage.items, 64);
    QCOMPARE(selection.selectedZones().count(), 6);
    // A choice without zone for a zone which has none: each selection is checked to have a choice for every zone
    // before they are read
    const auto choiceOf = [&selection](const GeoZone *zone) {
        const auto choice = std::find_if(selection.choices.cbegin(), selection.choices.cend(), [zone](const Choice &entry) { return entry.candidate.zone == zone; });
        return (choice != selection.choices.cend()) ? *choice : Choice();
    };
    const QSet<const GeoZone*> allZones(zones.cbegin(), zones.cend());
    const auto choiceZones = [&selection]() {
        QSet<const GeoZone*> result;
        for (const Choice &choice : std::as_const(selection.choices)) {
            result.insert(choice.candidate.zone);
        }
        return result;
    };
    QCOMPARE(choiceZones(), allZones);
    QCOMPARE(choiceOf(overflown).status, Status::Excluded);
    QCOMPARE(choiceOf(duplicate).status, Status::Duplicate);
    QCOMPARE(choiceOf(duplicate).duplicateOf, farProhibited);
    QVERIFY(choiceOf(duplicate).duplicateSelected);
    QVERIFY(!choiceOf(duplicate).includable());
    QVERIFY(choiceOf(nearConditional).includable());
    QCOMPARE(choiceOf(nearConditional).status, Status::NoRoom);
    QCOMPARE(choiceOf(nearConditional).usage.items, 12);
    for (const Choice &choice : selection.choices) {
        QCOMPARE(statusText(choice).isEmpty(), choice.status == Status::Selected);
        QCOMPARE(choice.fences.isEmpty(), choice.status != Status::Selected);
    }
    QVERIFY(statusText(choiceOf(duplicate)).contains(QStringLiteral("Prohibited far, covered by its fence")));
    // The zones not fenced are those left out, except the copy whose area the fence of the zone it copies excludes
    QVERIFY(choiceOf(duplicate).fenced());
    QVERIFY(choiceOf(farProhibited).fenced());
    QCOMPARE(names(selection.notFenced(), choiceZone), QStringList({ QStringLiteral("Overflown"), QStringLiteral("Conditional near"), QStringLiteral("U-space") }));

    // Leaving out a zone leaves out the zones with its area, which follow it instead of taking its place
    QList<Candidate> withoutFar = candidateList;
    for (Candidate &candidate : withoutFar) {
        candidate.excluded = candidate.excluded || (candidate.zone == farProhibited);
    }
    selection = select(withoutFar, px4);
    QCOMPARE(choiceZones(), allZones);
    QCOMPARE(choiceOf(farProhibited).status, Status::Excluded);
    QCOMPARE(choiceOf(duplicate).status, Status::Duplicate);
    QVERIFY(!choiceOf(duplicate).duplicateSelected);
    QVERIFY(statusText(choiceOf(duplicate)).contains(QStringLiteral("which is left out")));
    QVERIFY(!choiceOf(duplicate).fenced());
    QVERIFY(names(selection.notFenced(), choiceZone).contains(QStringLiteral("Prohibited far copy")));

    // Kept fences take room, and fences which don't fit even alone are too large
    Usage kept;
    kept.addPolygon(30);
    selection = select(candidateList, px4, kept);
    QCOMPARE(choiceZones(), allZones);
    QCOMPARE(choiceOf(enteredRound).status, Status::TooLarge);
    QCOMPARE(choiceOf(nearProhibited).status, Status::Selected);
    QCOMPARE(selection.reserved, kept);

    // Simplifying makes room: the round zone first in priority gets the least simplified fence which fits
    Candidate leftOut = candidateOf(uSpace);
    leftOut.excluded = true;
    QList<Candidate> userChoice = candidateList;
    userChoice.erase(std::remove_if(userChoice.begin(), userChoice.end(), [uSpace](const Candidate &candidate) { return candidate.zone == uSpace; }), userChoice.end());
    userChoice.append(leftOut);
    selection = select(userChoice, px4, kept, { 0, 10, 25, 50 });
    QCOMPARE(choiceZones(), allZones);
    QCOMPARE(choiceOf(uSpace).status, Status::Excluded);
    QCOMPARE(statusText(choiceOf(uSpace)), QStringLiteral("Left out by you"));
    QCOMPARE(choiceOf(enteredRound).status, Status::Selected);
    QVERIFY(choiceOf(enteredRound).simplifyTolerance > 0);
    QVERIFY(choiceOf(enteredRound).usage.items < 40);
    QCOMPARE(choiceOf(enteredRound).fences, zoneFences(enteredRound, choiceOf(enteredRound).simplifyTolerance));
    QVERIFY(fencesCover(choiceOf(enteredRound).fences, enteredRound));
    QVERIFY(px4.fits(selection.usage));
    Usage total = kept;
    for (const Choice &choice : selection.choices) {
        if (choice.status == Status::Selected) {
            total += choice.usage;
        }
    }
    QCOMPARE(total, selection.usage);
    // With room to spare nothing is simplified
    selection = select(userChoice, Capacity::arduPilot(true, 8), Usage(), { 0, 10, 25, 50 });
    QCOMPARE(choiceZones(), allZones);
    QCOMPARE(choiceOf(enteredRound).simplifyTolerance, 0.0);
    QCOMPARE(choiceOf(nearConditional).status, Status::Selected);

    // Vehicles without exclusion fences store none
    selection = select(candidateList, Capacity::unsupported());
    QCOMPARE(choiceZones(), allZones);
    QCOMPARE(choiceOf(enteredRound).status, Status::Unsupported);
    QCOMPARE(selection.usage, Usage());

    // Zones active only part of the flight aren't fenced, whatever the user chooses, and come after the zones with
    // their area, which are fenced in their place
    QList<Candidate> partTime = candidateList;
    for (Candidate &candidate : partTime) {
        candidate.partTime = (candidate.zone == enteredRound) || (candidate.zone == farProhibited);
    }
    selection = select(partTime, Capacity::arduPilot(true, 8));
    QCOMPARE(choiceZones(), allZones);
    QCOMPARE(choiceOf(enteredRound).status, Status::PartTime);
    QVERIFY(!choiceOf(enteredRound).includable());
    QVERIFY(!choiceOf(enteredRound).fenced());
    QCOMPARE(statusText(choiceOf(enteredRound)), QStringLiteral("Active only part of the flight, QGroundControl warns instead"));
    QCOMPARE(choiceOf(duplicate).status, Status::Selected);
    QCOMPARE(choiceOf(farProhibited).status, Status::Duplicate);
    QVERIFY(choiceOf(farProhibited).fenced());
    QCOMPARE(names(sortedByPriority(partTime), candidateZone).mid(priority.count() - 2), QStringList({ QStringLiteral("Prohibited entered"), QStringLiteral("Prohibited far") }));
    for (Candidate &candidate : partTime) {
        candidate.excluded = false;
    }
    QCOMPARE(select(partTime, Capacity::arduPilot(true, 8)).selectedZones().count(), zones.count() - 2);
}

void GeoZoneGeometryTest::_testFencePrediction()
{
    using namespace GeoZoneFencePrediction;

    const QGeoCoordinate origin(47, 8);
    const auto local = [&origin](double east, double north) {
        return origin.atDistanceAndAzimuth(north, 0).atDistanceAndAzimuth(east, 90);
    };
    // Square with the half size around a point, east and north of the origin
    const auto square = [&local](double east, double north, double half) {
        return QList<QGeoCoordinate>{ local(east - half, north + half), local(east + half, north + half), local(east + half, north - half), local(east - half, north - half) };
    };
    const Velocity east{ 0, 10, 0, true };

    // An exclusion polygon whose west edge is 450 m east: reached in 45 s, at the margin 0.2 s sooner
    Fence fence;
    fence.polygons.append({ square(500, 0, 50), false });
    std::optional<Breach> breach = predict(fence, origin, 50, east, 60);
    QVERIFY(breach);
    QCOMPARE(breach->boundary, Boundary::Polygon);
    QVERIFY(!breach->inclusion);
    QCOMPARE(breach->index, 0);
    QVERIFY2(_near(breach->time, 45, 0.1), qPrintable(QString::number(breach->time)));
    QVERIFY(_near(breach->distance, 450, 1));
    QVERIFY(_near(origin.distanceTo(breach->coordinate), 450, 1));
    QCOMPARE(breach->altitude, 50.0);
    QVERIFY(!predict(fence, origin, 50, east, 30));
    QVERIFY(!predict(fence, origin, 50, Velocity{ 0, -10, 0, true }, 60));
    QVERIFY(!predict(fence, origin, 50, Velocity(), 60));
    fence.horizontalMargin = 2;
    breach = predict(fence, origin, 50, east, 60);
    QVERIFY(breach);
    QVERIFY(_near(breach->time, 44.8, 0.05));
    // Within the margin already, the polygon itself is reached
    breach = predict(fence, local(449, 0), 50, east, 60);
    QVERIFY(breach);
    QVERIFY(_near(breach->time, 0.1, 0.02));
    // Inside it, the vehicle breaches it already
    QVERIFY(breached(fence, local(500, 0), 50));
    QVERIFY(!predict(fence, local(500, 0), 50, east, 60));
    // Climbing at 10 m/s too, the distance is along the velocity
    breach = predict(fence, origin, 50, Velocity{ 0, 10, 10, true }, 60);
    QVERIFY(breach);
    QVERIFY(_near(breach->distance, 44.8 * std::sqrt(200.0), 2));

    // Inclusion polygons: leaving one of them, or the last of them for their union
    fence = Fence();
    fence.polygons.append({ square(0, 0, 1000), true });
    fence.polygons.append({ square(1250, 0, 1750), true });
    QVERIFY(!breached(fence, origin, qQNaN()));
    breach = predict(fence, origin, qQNaN(), east, 400);
    QVERIFY(breach && breach->inclusion && (breach->index == 0));
    QVERIFY(_near(breach->time, 100, 0.2));
    fence.inclusionUnion = true;
    breach = predict(fence, origin, qQNaN(), east, 400);
    QVERIFY(breach && (breach->index == 1));
    QVERIFY(_near(breach->time, 300, 0.5));
    // Outside one of them is a breach of their intersection only
    QVERIFY(!breached(fence, local(2000, 0), qQNaN()));
    fence.inclusionUnion = false;
    QVERIFY(breached(fence, local(2000, 0), qQNaN()));

    // Circles: entering an exclusion one, leaving an inclusion one
    fence = Fence();
    fence.circles.append({ QGeoCircle(local(0, 300), 100), false });
    breach = predict(fence, origin, qQNaN(), Velocity{ 5, 0, 0, true }, 60);
    QVERIFY(breach && (breach->boundary == Boundary::Circle) && !breach->inclusion);
    QVERIFY(_near(breach->time, 40, 0.2));
    fence.circles = { { QGeoCircle(origin, 200), true } };
    fence.horizontalMargin = 10;
    breach = predict(fence, origin, qQNaN(), Velocity{ 10, 0, 0, true }, 60);
    QVERIFY(breach && breach->inclusion);
    QVERIFY(_near(breach->time, 19, 0.1));

    // The circle around home, and the altitude limits above home with the margin
    fence = Fence();
    fence.home = local(-50, 0);
    fence.maxDistance = 150;
    breach = predict(fence, origin, 30, east, 60);
    QVERIFY(breach && (breach->boundary == Boundary::MaxDistance));
    QVERIFY(_near(breach->time, 10, 0.1));
    fence = Fence();
    fence.maxAltitude = 100;
    fence.minAltitude = 20;
    fence.verticalMargin = 2;
    breach = predict(fence, origin, 50, Velocity{ 0, 0, 2, true }, 60);
    QVERIFY(breach && (breach->boundary == Boundary::MaxAltitude));
    QVERIFY(_near(breach->time, 24, 0.01));
    QVERIFY(_near(breach->altitude, 98, 0.01));
    QVERIFY(breach->coordinate.distanceTo(origin) < 0.01);
    breach = predict(fence, origin, 50, Velocity{ 0, 0, -5, true }, 60);
    QVERIFY(breach && (breach->boundary == Boundary::MinAltitude));
    QVERIFY(_near(breach->time, 5.6, 0.01));
    // Unknown altitudes aren't predicted, those beyond the limits breach them
    QVERIFY(!predict(fence, origin, qQNaN(), Velocity{ 0, 0, 2, true }, 60));
    QVERIFY(breached(fence, origin, 101));
    QVERIFY(fence.polygons.isEmpty() && !fence.isEmpty() && Fence().isEmpty());
}

void GeoZoneGeometryTest::_testContainsAndPaths()
{
    GeoZone::Volume polygonVolume;
    // 1 km square with a 200 m hole in the middle
    const QGeoCoordinate center(47, 8);
    polygonVolume.rings.append(GeoZone::toRing({ center.atDistanceAndAzimuth(707.1, 45), center.atDistanceAndAzimuth(707.1, 135),
                                                 center.atDistanceAndAzimuth(707.1, 225), center.atDistanceAndAzimuth(707.1, 315) }));
    polygonVolume.rings.append(GeoZone::toRing({ center.atDistanceAndAzimuth(141.4, 45), center.atDistanceAndAzimuth(141.4, 135),
                                                 center.atDistanceAndAzimuth(141.4, 225), center.atDistanceAndAzimuth(141.4, 315) }));
    GeoZone::Data polygonData;
    polygonData.volumes.append(polygonVolume);
    const GeoZone polygon(polygonData);

    QVERIFY(polygon.contains(center.atDistanceAndAzimuth(300, 0)));
    QVERIFY(!polygon.contains(center));
    QVERIFY(!polygon.contains(center.atDistanceAndAzimuth(600, 0)));
    QCOMPARE(polygon.distanceTo(center.atDistanceAndAzimuth(300, 0)), 0.0);
    QVERIFY(qAbs(polygon.distanceTo(center.atDistanceAndAzimuth(600, 0)) - 100) < 1);
    QVERIFY(qAbs(polygon.distanceTo(center) - 100) < 1);

    // Distances near the edge of a zone spanning two degrees of latitude are measured at the position's latitude
    GeoZone::Data tallData;
    tallData.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing({ QGeoCoordinate(59, 10), QGeoCoordinate(61, 10), QGeoCoordinate(61, 11), QGeoCoordinate(59, 11) }) } });
    const GeoZone tall(tallData);
    const QGeoCoordinate eastOfEdge = QGeoCoordinate(60.9, 11).atDistanceAndAzimuth(500, 90);
    QVERIFY2(qAbs(tall.distanceTo(eastOfEdge) - 500) < 2, qPrintable(QString::number(tall.distanceTo(eastOfEdge))));
    QVERIFY(tall.contains(QGeoCoordinate(60.9, 11).atDistanceAndAzimuth(10, 270)));

    // Paths through the zone, inside the hole only, and passing by
    QVERIFY(polygon.intersectsPath({ center.atDistanceAndAzimuth(2000, 270), center.atDistanceAndAzimuth(2000, 90) }));
    // Invalid positions are skipped
    QVERIFY(polygon.intersectsPath({ QGeoCoordinate(), center.atDistanceAndAzimuth(2000, 270), center.atDistanceAndAzimuth(2000, 90) }));
    QVERIFY(polygon.intersectsPath({ center.atDistanceAndAzimuth(300, 0) }));
    QVERIFY(!polygon.intersectsPath({ center.atDistanceAndAzimuth(50, 270), center.atDistanceAndAzimuth(50, 90) }));
    QVERIFY(!polygon.intersectsPath({ center.atDistanceAndAzimuth(1000, 0).atDistanceAndAzimuth(2000, 270), center.atDistanceAndAzimuth(1000, 0).atDistanceAndAzimuth(2000, 90) }));

    // Entries at the outer boundary, at the hole's boundary when starting in the hole, and at the start when inside
    const auto entryDistance = [](const GeoZone &zone, const QList<QGeoCoordinate> &path) {
        QList<GeoZone::Position> positions;
        for (const QGeoCoordinate &coordinate : path) {
            positions.append(GeoZone::Position{ coordinate });
        }
        const std::optional<GeoZone::PathEntry> entry = zone.pathEntry(positions);
        return entry ? path[entry->segment].distanceTo(entry->position.coordinate) : qQNaN();
    };
    QVERIFY(qAbs(entryDistance(polygon, { center.atDistanceAndAzimuth(2000, 270), center.atDistanceAndAzimuth(2000, 90) }) - 1500) < 1);
    QVERIFY(qAbs(entryDistance(polygon, { center.atDistanceAndAzimuth(3000, 270), center.atDistanceAndAzimuth(2000, 270), center.atDistanceAndAzimuth(2000, 90) }) - 1500) < 1);
    QVERIFY(qAbs(entryDistance(polygon, { center, center.atDistanceAndAzimuth(2000, 90) }) - 100) < 1);
    QCOMPARE(entryDistance(polygon, { center.atDistanceAndAzimuth(300, 0), center.atDistanceAndAzimuth(2000, 90) }), 0.0);

    GeoZone::Volume circleVolume;
    circleVolume.isCircle = true;
    circleVolume.center = center;
    circleVolume.radius = 500;
    GeoZone::Data circleData;
    circleData.volumes.append(circleVolume);
    const GeoZone circle(circleData);
    QVERIFY(qAbs(circle.distanceTo(center.atDistanceAndAzimuth(600, 30)) - 100) < 1);
    QVERIFY(circle.intersectsPath({ center.atDistanceAndAzimuth(1000, 270).atDistanceAndAzimuth(400, 0), center.atDistanceAndAzimuth(1000, 90).atDistanceAndAzimuth(400, 0) }));
    QVERIFY(!circle.intersectsPath({ center.atDistanceAndAzimuth(1000, 270).atDistanceAndAzimuth(600, 0), center.atDistanceAndAzimuth(1000, 90).atDistanceAndAzimuth(600, 0) }));
    QVERIFY(qAbs(entryDistance(circle, { center.atDistanceAndAzimuth(1000, 270), center.atDistanceAndAzimuth(1000, 90) }) - 500) < 1);

#ifndef GEOZONE_CORE_TEST
    // Connected segments form one path, long legs get points along the great circle
    const QGeoCoordinate a(47, 8);
    const QGeoCoordinate b = a.atDistanceAndAzimuth(500, 0);
    const QGeoCoordinate c = b.atDistanceAndAzimuth(500, 90);
    const QGeoCoordinate d = a.atDistanceAndAzimuth(5000, 180);
    const auto coordinates = [](const QList<GeoZone::Position> &path) {
        QList<QGeoCoordinate> result;
        for (const GeoZone::Position &position : path) {
            result.append(position.coordinate);
        }
        return result;
    };
    QList<QList<GeoZone::Position>> paths = GeoZoneMissionPath::fromSegments({ { a, b }, { b, c }, { QGeoCoordinate(), d }, { d, a } }).positionLists();
    QCOMPARE(paths.count(), 2);
    QCOMPARE(coordinates(paths[0]), QList<QGeoCoordinate>({ a, b, c }));
    QCOMPARE(paths[1].count(), 6);
    QCOMPARE(paths[1].first().coordinate, d);
    QCOMPARE(paths[1].last().coordinate, a);
    QVERIFY(qAbs(paths[1][1].coordinate.distanceTo(d) - 1000) < 1);

    // Positions at the terrain samples with interpolated altitudes, and a climb at a shared waypoint is kept.
    // The climb starts at the launch position, whose coordinate has an altitude.
    const QGeoCoordinate launch(a.latitude(), a.longitude(), 300);
    GeoZoneMissionPath::Segment climb{ launch, a, 400, 500 };
    GeoZoneMissionPath::Segment leg{ a, b, 500, 600, { 300, 350, 320 }, 300 };
    paths = GeoZoneMissionPath::fromSegments({ climb, leg }).positionLists();
    QCOMPARE(paths.count(), 1);
    QCOMPARE(paths[0].count(), 4);
    QCOMPARE(paths[0][0].altitudeAMSL, 400.0);
    // The climb has no terrain samples, it is at the terrain of the leg start
    QCOMPARE(paths[0][0].terrainAMSL, 300.0);
    QCOMPARE(paths[0][1].altitudeAMSL, 500.0);
    QCOMPARE(paths[0][1].terrainAMSL, 300.0);
    QCOMPARE(paths[0][2].altitudeAMSL, 560.0);
    QCOMPARE(paths[0][2].terrainAMSL, 350.0);
    QVERIFY(qAbs(paths[0][2].coordinate.distanceTo(a) - 300) < 1);
    QCOMPARE(paths[0][3].coordinate, b);
    QCOMPARE(paths[0][3].terrainAMSL, 320.0);
    // The profile samples between terrain samples
    QVERIFY(qAbs(leg.terrainAt(150) - 325) < 1e-9);
    const GeoZone::Position halfway = leg.positionAt(a.distanceTo(b) / 2);
    QVERIFY(qAbs(halfway.altitudeAMSL - 550) < 1e-9);
    QVERIFY(qAbs(halfway.coordinate.distanceTo(a) - (a.distanceTo(b) / 2)) < 0.01);

    // Paths remember the mission item of their first segment
    GeoZoneMissionPath::Segment first{ a, b };
    first.itemIndex = 1;
    GeoZoneMissionPath::Segment second{ b, c };
    second.itemIndex = 2;
    GeoZoneMissionPath::Segment third{ d, a };
    third.itemIndex = 4;
    const QList<GeoZoneMissionPath::Path> itemPaths = GeoZoneMissionPath::pathsFromSegments({ first, second, third });
    QCOMPARE(itemPaths.count(), 2);
    QCOMPARE(itemPaths[0].itemIndex, 1);
    QCOMPARE(itemPaths[1].itemIndex, 4);

    // A PX4 takeoff at the launch position: a vertical segment whose terrain samples have no spacing
    paths = GeoZoneMissionPath::fromSegments({ { launch, a, 500, 500, { 310, 310 }, 0 }, leg }).positionLists();
    QCOMPARE(paths.count(), 1);
    QCOMPARE(paths[0].first().terrainAMSL, 310.0);
    QVERIFY(std::none_of(paths[0].cbegin(), paths[0].cend(), [](const GeoZone::Position &position) { return qIsNaN(position.terrainAMSL); }));
#endif
}

void GeoZoneGeometryTest::_testInvalidCoordinates()
{
    // An unknown position is in no zone and near none, for circles like for polygons: the three queries agree
    const QGeoCoordinate center(47, 8);
    GeoZone::Volume circleVolume;
    circleVolume.isCircle = true;
    circleVolume.center = center;
    circleVolume.radius = 500;
    GeoZone::Data circleData;
    circleData.volumes.append(circleVolume);
    const GeoZone circle(circleData);
    GeoZone::Data polygonData;
    polygonData.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing(_circleRing(center, 500, 8)) } });
    const GeoZone polygon(polygonData);
    GeoZone::Data bothData;
    bothData.volumes = { polygonData.volumes.constFirst(), circleVolume };
    const GeoZone both(bothData);

    for (const QGeoCoordinate &invalid : { QGeoCoordinate(), QGeoCoordinate(qQNaN(), 8), QGeoCoordinate(91, 8), QGeoCoordinate(47, 181) }) {
        QVERIFY(!invalid.isValid());
        for (const GeoZone *zone : { &circle, &polygon, &both }) {
            QVERIFY(!zone->contains(invalid));
            QVERIFY(!zone->contains(GeoZone::Position{ invalid, 100, 0 }));
            for (qsizetype i = 0; i < zone->data().volumes.count(); i++) {
                QVERIFY(!zone->volumeContains(i, invalid));
            }
            QCOMPARE(zone->distanceTo(invalid), qInf());
            QCOMPARE(zone->distanceTo(GeoZone::Position{ invalid, 100, 0 }, 50, 1000), qInf());
            QVERIFY(!zone->pathEntry({ GeoZone::Position{ invalid } }));
            QVERIFY(zone->horizontalIntervals(0, invalid, center).isEmpty());
        }
    }
    // Valid positions as before
    for (const GeoZone *zone : { &circle, &polygon, &both }) {
        QVERIFY(zone->contains(center));
        QVERIFY(zone->volumeContains(0, center));
        QCOMPARE(zone->distanceTo(center), 0.0);
        QVERIFY(_near(zone->distanceTo(center.atDistanceAndAzimuth(600, 0)), 100, 1));
    }
}

void GeoZoneGeometryTest::_testZoneKeys()
{
    // Three zones of a source with the same identifier, name and restriction, like the areas of a restriction
    // published as features of their own, 1 km apart, and a zone of its own
    const QGeoCoordinate center(47, 8);
    const QJsonArray features = { _circleFeature(QStringLiteral("TWIN"), QStringLiteral("PROHIBITED"), center, 300),
                                  _circleFeature(QStringLiteral("TWIN"), QStringLiteral("PROHIBITED"), center.atDistanceAndAzimuth(1000, 90), 300),
                                  _circleFeature(QStringLiteral("TWIN"), QStringLiteral("PROHIBITED"), center.atDistanceAndAzimuth(1000, 0), 300),
                                  _circleFeature(QStringLiteral("OTHER"), QStringLiteral("PROHIBITED"), center.atDistanceAndAzimuth(5000, 180), 300) };
    QJsonArray reversedFeatures;
    for (qsizetype i = features.count() - 1; i >= 0; i--) {
        reversedFeatures.append(features[i]);
    }
    const auto load = [](GeoZoneSource &source, const QJsonArray &sourceFeatures) {
        GeoZoneParser::Result result;
        QString errorString;
        if (!GeoZoneParser::parse(QJsonDocument(QJsonObject{ { "features", sourceFeatures } }).toJson(), result, errorString)) {
            return false;
        }
        const QDateTime now = GeoZoneEnvironment::currentDateTimeUtc();
        source.setResult(result, now, now);
        return true;
    };
    // The keys of the zones by their content
    const auto keysByContent = [](const GeoZoneSource &source) {
        QHash<QByteArray, QString> keys;
        for (const GeoZone *zone : source.zones()) {
            keys.insert(zone->data().contentHash, zone->key());
        }
        return keys;
    };

    GeoZoneSource source(QStringLiteral("twins.json"), QString());
    QVERIFY(load(source, features));
    QCOMPARE(source.zoneCount(), 4);
    const QHash<QByteArray, QString> keys = keysByContent(source);
    QCOMPARE(keys.count(), 4);
    QCOMPARE(QSet<QString>(keys.cbegin(), keys.cend()).count(), 4);

    // Keys without twins are as they were, and so is that of the first twin by content hash; the others follow it
    // with their ordinal
    const QString twinKey = QStringLiteral("twins.json\x1fTWIN\x1f\x1f") + QString::number(static_cast<int>(GeoZone::Prohibited));
    QList<QByteArray> twinHashes;
    for (const GeoZone *zone : source.zones()) {
        if (zone->identifier() == QStringLiteral("TWIN")) {
            twinHashes.append(zone->data().contentHash);
        } else {
            QCOMPARE(zone->key(), QStringLiteral("twins.json\x1fOTHER\x1f\x1f") + QString::number(static_cast<int>(GeoZone::Prohibited)));
        }
    }
    QCOMPARE(twinHashes.count(), 3);
    std::sort(twinHashes.begin(), twinHashes.end());
    QCOMPARE(keys.value(twinHashes[0]), twinKey);
    QCOMPARE(keys.value(twinHashes[1]), twinKey + QStringLiteral("\x1f") + QStringLiteral("2"));
    QCOMPARE(keys.value(twinHashes[2]), twinKey + QStringLiteral("\x1f") + QStringLiteral("3"));

    // Whatever the order the source lists them in, and over a reload
    GeoZoneSource reversed(QStringLiteral("twins.json"), QString());
    QVERIFY(load(reversed, reversedFeatures));
    QCOMPARE(keysByContent(reversed), keys);
    QVERIFY(load(source, reversedFeatures));
    QCOMPARE(keysByContent(source), keys);
    QVERIFY(source.changedZoneKeys().isEmpty());
    GeoZone::disambiguateKeys(source.zones());
    QCOMPARE(keysByContent(source), keys);

    // Lookups by key, like those of the fences made from zones and of the zones a plan was saved with, find each twin
    QHash<QString, const GeoZone*> zonesByKey;
    for (const GeoZone *zone : source.zones()) {
        zonesByKey.insert(zone->key(), zone);
    }
    QCOMPARE(zonesByKey.count(), 4);
    for (const GeoZone *zone : source.zones()) {
        QCOMPARE(zonesByKey.value(zone->key()), zone);
    }
    const GeoZoneFences::Prepared prepared = GeoZoneFences::prepare(GeoZoneFences::candidates(QList<const GeoZone*>(source.zones().cbegin(), source.zones().cend()),
                                                                                           GeoZonePathEvaluator::Result(), {}));
    QHash<QString, qsizetype> fenceIndexes;
    for (qsizetype i = 0; i < prepared.entries.count(); i++) {
        fenceIndexes.insert(prepared.entries[i].candidate.zone->key(), i);
    }
    QCOMPARE(fenceIndexes.count(), 4);

    // The alert states of the twins stay apart: a vehicle in the first twin and near the two others is alerted of
    // each once, not again at the next position
    GeoZoneCatalog catalog;
    catalog.rebuild({ &source });
    const GeoZonePolicy policy({ GeoZone::Prohibited });
    const GeoZoneAlertTracker::Limits limits{ 1000, 100, 0, 0 };
    GeoZoneAlertTracker tracker;
    GeoZoneAlertTracker::Update update = tracker.update(catalog, policy, GeoZone::Position{ center, 50 }, GeoZoneAlertTracker::Velocity(), limits);
    QCOMPARE(update.nearby.count(), 3);
    QCOMPARE(update.alerts.count(), 3);
    QCOMPARE(std::count_if(update.alerts.cbegin(), update.alerts.cend(), [](const GeoZoneAlertTracker::Alert &alert) { return alert.inside; }), 1);
    QSet<QString> alerted;
    for (const GeoZoneAlertTracker::Alert &alert : std::as_const(update.alerts)) {
        QVERIFY(alert.zone);
        alerted.insert(alert.zone->key());
    }
    QCOMPARE(alerted.count(), 3);
    update = tracker.update(catalog, policy, GeoZone::Position{ center.atDistanceAndAzimuth(1, 0), 50 }, GeoZoneAlertTracker::Velocity(), limits);
    QCOMPARE(update.nearby.count(), 3);
    QVERIFY(update.alerts.isEmpty());
    // Forgetting one twin alerts of it again, not of the others
    const GeoZone *const inside = catalog.zonesAt(center).value(0);
    QVERIFY(inside);
    tracker.forget({ inside->key() });
    update = tracker.update(catalog, policy, GeoZone::Position{ center, 50 }, GeoZoneAlertTracker::Velocity(), limits);
    QCOMPARE(update.alerts.count(), 1);
    QCOMPARE(update.alerts.constFirst().zone, inside);

#ifndef GEOZONE_CORE_TEST
    // Approving a twin for a vehicle doesn't approve the others
    GeoZoneAlertArbiter arbiter;
    arbiter.approveZone(1, inside->key());
    for (const GeoZone *zone : source.zones()) {
        QCOMPARE(arbiter.zoneApproved(1, zone->key()), zone == inside);
    }
    QCOMPARE(arbiter.approvalCount(), 1);
#endif
}

void GeoZoneGeometryTest::_testSourceTexts()
{
    // A national file and an extract of it publish the same zone, which the catalog keeps once, from the first
    GeoZone::Volume volume;
    volume.isCircle = true;
    volume.center = QGeoCoordinate(47, 8);
    volume.radius = 500;
    GeoZone::Data data;
    data.identifier = QStringLiteral("SAME");
    data.country = QStringLiteral("CHE");
    data.restriction = GeoZone::Prohibited;
    data.contentHash = QByteArrayLiteral("zone");
    data.volumes.append(volume);
    GeoZoneParser::Result nationalResult;
    nationalResult.format = GeoZoneParser::Format::ED269;
    nationalResult.title = QStringLiteral("National");
    nationalResult.issued = _utc(QDate(2026, 8, 13), QTime(0, 0));
    nationalResult.contentHash = QByteArrayLiteral("content");
    nationalResult.zones = { data };
    GeoZoneParser::Result extractResult = nationalResult;
    extractResult.title = QStringLiteral("Extract");

    const QDateTime loaded = _utc(QDate(2026, 8, 14), QTime(9, 0));
    GeoZoneSource national(QStringLiteral("national.json"), QString());
    GeoZoneSource extract(QStringLiteral("extract.json"), QString());
    national.setResult(nationalResult, loaded, loaded);
    extract.setResult(extractResult, loaded, loaded);
    GeoZoneCatalog catalog;
    catalog.rebuild({ &national, &extract });
    QCOMPARE(catalog.zones().count(), 1);
    const GeoZone *const zone = catalog.zones().constFirst();
    const GeoZoneDetails details = GeoZoneInfo(zone).details();
    QCOMPARE(zone->sourceText(), QStringLiteral("National (issued 2026-08-13)"));
    QCOMPARE(details.sourcesText(), QStringLiteral("National (issued 2026-08-13)\nExtract (issued 2026-08-13)"));

    // A download confirms the zones of the extract with a newer issue date: the zone kept for them names it too,
    // although the catalog isn't rebuilt for unchanged zones
    extractResult.issued = _utc(QDate(2026, 8, 20), QTime(0, 0));
    extract.markCurrent(extractResult, loaded.addDays(7), loaded.addDays(7));
    QCOMPARE(extract.zoneCount(), 1);
    QCOMPARE(extract.zones().constFirst()->sourceText(), QStringLiteral("Extract (issued 2026-08-20)"));
    const QList<GeoZone::OtherSource> others = zone->otherSources();
    QCOMPARE(others.count(), 1);
    QCOMPARE(others.constFirst().key, QStringLiteral("extract.json"));
    QCOMPARE(others.constFirst().text(), QStringLiteral("Extract (issued 2026-08-20)"));
    QCOMPARE(details.sourcesText(), QStringLiteral("National (issued 2026-08-13)\nExtract (issued 2026-08-20)"));
    nationalResult.issued = _utc(QDate(2026, 8, 21), QTime(0, 0));
    national.markCurrent(nationalResult, loaded.addDays(7), loaded.addDays(7));
    QCOMPARE(details.sourceText(), QStringLiteral("National (issued 2026-08-21) \u00b7 2 source(s)"));
    QCOMPARE(details.sourcesText(), QStringLiteral("National (issued 2026-08-21)\nExtract (issued 2026-08-20)"));

    // The zones of an earlier load, which values in QML may still share, keep the text of their data
    const QSharedPointer<GeoZone> earlier = extract.sharedZones().value(0);
    QVERIFY(earlier);
    extractResult.issued = _utc(QDate(2026, 9, 1), QTime(0, 0));
    extractResult.contentHash = QByteArrayLiteral("changed content");
    extractResult.zones[0].restriction = GeoZone::Conditional;
    extractResult.zones[0].contentHash = QByteArrayLiteral("changed zone");
    extract.setResult(extractResult, loaded.addDays(20), loaded.addDays(20));
    QCOMPARE(extract.zoneCount(), 1);
    QCOMPARE(extract.zones().constFirst()->sourceText(), QStringLiteral("Extract (issued 2026-09-01)"));
    QCOMPARE(earlier->sourceText(), QStringLiteral("Extract (issued 2026-08-20)"));
    // A zone without a source has no text, or its own
    GeoZone alone(data);
    QVERIFY(alone.sourceText().isEmpty());
    alone.setSourceText(QStringLiteral("Operator"));
    QCOMPARE(alone.sourceText(), QStringLiteral("Operator"));

    // Workers read the text of published zones while a download confirms their source current on this thread
    std::atomic<bool> stop = false;
    QList<QFuture<bool>> readers;
    for (int thread = 0; thread < 4; thread++) {
        readers.append(QtConcurrent::run([zone, &details, &stop]() {
            bool ok = true;
            while (!stop.load()) {
                ok = ok && zone->sourceText().startsWith(QStringLiteral("National (issued 2026-08-2"));
                ok = ok && details.sourcesText().startsWith(QStringLiteral("National (issued 2026-08-2"));
            }
            return ok;
        }));
    }
    for (int i = 0; i < 2000; i++) {
        nationalResult.issued = _utc(QDate(2026, 8, 21 + (i % 2)), QTime(0, 0));
        national.markCurrent(nationalResult, loaded.addDays(7), loaded.addDays(7));
    }
    stop = true;
    // All readers are done before the first assertion can return, since they use the zone of this test
    QList<bool> results;
    for (QFuture<bool> &reader : readers) {
        results.append(reader.result());
    }
    QCOMPARE(results, QList<bool>(readers.count(), true));
    QCOMPARE(zone->sourceText(), QStringLiteral("National (issued 2026-08-22)"));
}

void GeoZoneGeometryTest::_testRingContainment()
{
    // A figure-8 whose edges cross at its center, and a pentagram whose boundary winds twice around its center
    const QList<QPointF> figure8 = { { 0, 0 }, { 100, 100 }, { 100, 0 }, { 0, 100 } };
    QVERIFY(GeoZoneGeometry::ringContains(figure8, QPointF(50, 50)));
    QVERIFY(GeoZoneGeometry::ringContains(figure8, QPointF(10, 50)));
    QVERIFY(GeoZoneGeometry::ringContains(figure8, QPointF(90, 50)));
    QVERIFY(!GeoZoneGeometry::ringContains(figure8, QPointF(50, 10)));
    QList<QPointF> pentagram;
    for (int i = 0; i < 5; i++) {
        const double angle = qDegreesToRadians(90.0 + (i * 144.0));
        pentagram.append(QPointF(100 * std::cos(angle), 100 * std::sin(angle)));
    }
    QVERIFY(GeoZoneGeometry::ringContains(pentagram, QPointF(0, 0)));
    QVERIFY(GeoZoneGeometry::polygonContains({ pentagram }, QPointF(0, 0)));
    QVERIFY(!GeoZoneGeometry::ringContains(pentagram, QPointF(0, 0), Qt::OddEvenFill));
    QVERIFY(GeoZoneGeometry::ringContains(pentagram, QPointF(0, 90), Qt::OddEvenFill));
    QVERIFY(!GeoZoneGeometry::ringContains(pentagram, QPointF(0, -90)));
    // A segment across the center is inside from the top tip to the inner vertex at the bottom, also in between
    const auto coveredLength = [](const QList<GeoZoneGeometry::Interval> &intervals, double length) {
        double covered = 0;
        for (const GeoZoneGeometry::Interval &interval : intervals) {
            covered += interval.second - interval.first;
        }
        return covered * length;
    };
    const double innerRadius = 100 * std::cos(qDegreesToRadians(72.0)) / std::cos(qDegreesToRadians(36.0));
    QVERIFY(qAbs(coveredLength(GeoZoneGeometry::segmentPolygonIntervals(QPointF(0, 150), QPointF(0, -150), { pentagram }), 300) - (100 + innerRadius)) < 0.01);

    // Boundaries are inside for points as for segments: vertices, edges, and the edges of holes
    const QList<QPointF> square = { { 0, 0 }, { 100, 0 }, { 100, 100 }, { 0, 100 } };
    const QList<QPointF> hole = { { 40, 40 }, { 40, 60 }, { 60, 60 }, { 60, 40 } };
    for (const QPointF &point : { QPointF(0, 0), QPointF(100, 100), QPointF(50, 0), QPointF(100, 50), QPointF(50, 100), QPointF(0, 50) }) {
        QVERIFY(GeoZoneGeometry::ringContains(square, point));
        QVERIFY(GeoZoneGeometry::polygonContains({ square, hole }, point));
        QCOMPARE(GeoZoneGeometry::segmentPolygonIntervals(point, point, { square }), QList<GeoZoneGeometry::Interval>({ { 0, 1 } }));
    }
    QVERIFY(!GeoZoneGeometry::ringContains(square, QPointF(100.001, 50)));
    QVERIFY(GeoZoneGeometry::polygonContains({ square, hole }, QPointF(40, 50)));
    QVERIFY(GeoZoneGeometry::polygonContains({ square, hole }, QPointF(60, 60)));
    QVERIFY(!GeoZoneGeometry::polygonContains({ square, hole }, QPointF(50, 50)));
    // Along an edge, which is inside
    QVERIFY(qAbs(coveredLength(GeoZoneGeometry::segmentPolygonIntervals(QPointF(100, -50), QPointF(100, 150), { square }), 200) - 100) < 1e-6);

    // Zones read from rings crossing themselves cover what they enclose
    GeoZone::Data data;
    const QGeoCoordinate center(47, 8);
    QList<QGeoCoordinate> star;
    for (int i = 0; i < 5; i++) {
        star.append(center.atDistanceAndAzimuth(1000, i * 144.0));
    }
    data.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing(star) } });
    const GeoZone zone(data);
    QVERIFY(zone.contains(center));
    QVERIFY(zone.intersectsPath({ center.atDistanceAndAzimuth(50, 270), center.atDistanceAndAzimuth(50, 90) }));
    QVERIFY(zone.contains(star[1]));
}

void GeoZoneGeometryTest::_testAltitudeLimits()
{
    const QGeoCoordinate center(47, 8);
    const auto position = [](const QGeoCoordinate &coordinate, double altitudeAMSL, double terrainAMSL) {
        return GeoZone::Position{ coordinate, altitudeAMSL, terrainAMSL };
    };

    // Ground to 120 m above ground, and 1000 ft above mean sea level and higher, see _testVerticalOverlap
    GeoZone::Volume low;
    low.isCircle = true;
    low.center = center;
    low.radius = 500;
    low.lowerLimit = 0;
    low.upperLimit = 120;
    low.setReferences(QStringLiteral("AGL"), QStringLiteral("AGL"));
    GeoZone::Volume high = low;
    high.feet = true;
    high.lowerLimit = 1000;
    high.upperLimit = 99999;
    high.setReferences(QStringLiteral("AMSL"), QStringLiteral("AMSL"));

    // Heights above the WGS84 ellipsoid are about 48 m higher than above mean sea level in Zurich
    QVERIFY(qAbs(GeoZoneGeometry::geoidHeight(QGeoCoordinate(47.37, 8.54)) - 47.3) < 2);
    QVERIFY(qAbs(GeoZoneGeometry::geoidHeight(QGeoCoordinate(42.39, -71.15)) + 28.6) < 2);
    QVERIFY(qAbs(GeoZoneGeometry::geoidHeight(QGeoCoordinate(5, 78)) + 104.7) < 2);
    QVERIFY(qIsNaN(GeoZoneGeometry::geoidHeight(QGeoCoordinate())));

    // Published codes are case insensitive and have aliases, the ground is shown as GND either way
    GeoZone::Volume surface = low;
    surface.setReferences(QStringLiteral(" sfc"), QStringLiteral("msl "));
    QCOMPARE(surface.lowerReference, GeoZone::VerticalReference::Ground);
    QCOMPARE(surface.upperReference, GeoZone::VerticalReference::MeanSeaLevel);
    surface.setReferences(QStringLiteral("STD"), QStringLiteral("WGS84"));
    QCOMPARE(surface.lowerReference, GeoZone::VerticalReference::FlightLevel);
    QCOMPARE(surface.upperReference, GeoZone::VerticalReference::Ellipsoid);
    surface.setReferences(QStringLiteral(" sfc"), QStringLiteral("msl "));
    GeoZone::Data surfaceData;
    surfaceData.volumes.append(surface);
    QVERIFY(GeoZoneText::verticalLimits(surfaceData).startsWith(QStringLiteral("GND - ")));
    QCOMPARE(GeoZone::verticalReferenceFromString(QStringLiteral("FL")), GeoZone::VerticalReference::Unknown);

    GeoZone::Data data;
    data.volumes.append(low);
    const GeoZone zone(data);
    QVERIFY(zone.contains(position(center, 450, 400)));
    QVERIFY(!zone.contains(position(center, 600, 400)));
    QCOMPARE(zone.distanceTo(position(center.atDistanceAndAzimuth(600, 0), 450, 400)), zone.distanceTo(center.atDistanceAndAzimuth(600, 0)));
    QVERIFY(qIsInf(zone.distanceTo(position(center, 600, 400))));
    QCOMPARE(zone.distanceTo(position(center, 600, 400), 100), 0.0);

    // Paths above the ceiling pass, paths descending into the zone enter it
    const QGeoCoordinate west = center.atDistanceAndAzimuth(1000, 270);
    const QGeoCoordinate east = center.atDistanceAndAzimuth(1000, 90);
    QVERIFY(!zone.intersectsPath(QList<GeoZone::Position>{ position(west, 600, 400), position(east, 600, 400) }));
    QVERIFY(zone.intersectsPath(QList<GeoZone::Position>{ position(west, 600, 400), position(east, 450, 400) }));
    QVERIFY(zone.intersectsPath(QList<GeoZone::Position>{ position(west, 600, qQNaN()), position(east, 600, qQNaN()) }));
    // Altitudes are interpolated: descending through the ceiling over the zone enters it there, descending below the
    // ceiling only past the zone doesn't
    const std::optional<GeoZone::PathEntry> entry = zone.pathEntry({ position(west, 600, 400), position(east, 450, 400) });
    QVERIFY(entry.has_value());
    QVERIFY(qAbs(entry->position.altitudeAMSL - 520) < 0.01);
    QCOMPARE(entry->position.terrainAMSL, 400.0);
    QVERIFY(qAbs(west.distanceTo(entry->position.coordinate) - (2000 * 80.0 / 150)) < 1);
    QVERIFY(!zone.intersectsPath(QList<GeoZone::Position>{ position(west, 600, 400), position(center.atDistanceAndAzimuth(3000, 90), 400, 400) }));
    // Climbing in place enters at the floor
    GeoZone::Data highData;
    highData.volumes.append(high);
    const std::optional<GeoZone::PathEntry> climb = GeoZone(highData).pathEntry({ position(center, 200, 150), position(center, 400, 150) });
    QVERIFY(climb.has_value());
    QVERIFY(qAbs(climb->position.altitudeAMSL - 304.8) < 0.01);
}

void GeoZoneGeometryTest::_testVerticalOverlap_data()
{
    QTest::addColumn<double>("lowerLimit");
    QTest::addColumn<double>("upperLimit");
    QTest::addColumn<QString>("lowerReference");
    QTest::addColumn<QString>("upperReference");
    QTest::addColumn<bool>("feet");
    QTest::addColumn<QGeoCoordinate>("coordinate");
    QTest::addColumn<double>("fromAltitude");
    QTest::addColumn<double>("toAltitude");
    QTest::addColumn<double>("terrain");
    QTest::addColumn<double>("margin");
    QTest::addColumn<bool>("overlap");

    const QGeoCoordinate center(47, 8);
    const double nan = qQNaN();
    // Ground to 120 m above ground. Slightly below the ground is still inside a zone from the ground, and unknown
    // terrain or altitudes can't be excluded.
    QTest::newRow("AGL inside") << 0.0 << 120.0 << "AGL" << "AGL" << false << center << 450.0 << 450.0 << 400.0 << 0.0 << true;
    QTest::newRow("AGL above") << 0.0 << 120.0 << "AGL" << "AGL" << false << center << 600.0 << 600.0 << 400.0 << 0.0 << false;
    QTest::newRow("AGL below ground") << 0.0 << 120.0 << "AGL" << "AGL" << false << center << 399.9 << 399.9 << 400.0 << 0.0 << true;
    QTest::newRow("AGL within margin") << 0.0 << 120.0 << "AGL" << "AGL" << false << center << 600.0 << 600.0 << 400.0 << 100.0 << true;
    QTest::newRow("AGL climb through") << 0.0 << 120.0 << "AGL" << "AGL" << false << center << 450.0 << 700.0 << 400.0 << 0.0 << true;
    QTest::newRow("AGL unknown terrain") << 0.0 << 120.0 << "AGL" << "AGL" << false << center << 600.0 << 600.0 << nan << 0.0 << true;
    QTest::newRow("AGL unknown altitude") << 0.0 << 120.0 << "AGL" << "AGL" << false << center << nan << nan << nan << 0.0 << true;
    // 1000 ft above mean sea level and higher, published in feet: 304.8 m
    QTest::newRow("ft AMSL below") << 1000.0 << 99999.0 << "AMSL" << "AMSL" << true << center << 300.0 << 300.0 << 250.0 << 0.0 << false;
    QTest::newRow("ft AMSL above floor") << 1000.0 << 99999.0 << "AMSL" << "AMSL" << true << center << 310.0 << 310.0 << 250.0 << 0.0 << true;
    QTest::newRow("ft AMSL high") << 1000.0 << 99999.0 << "AMSL" << "AMSL" << true << center << 9000.0 << 9000.0 << 250.0 << 0.0 << true;
    // Heights above the WGS84 ellipsoid are about 48 m higher than above mean sea level in Zurich
    const QGeoCoordinate zurich(47.37, 8.54);
    QTest::newRow("WGS84 above floor") << 500.0 << 1000.0 << "WGS84" << "WGS84" << false << zurich << 460.0 << 460.0 << 400.0 << 0.0 << true;
    QTest::newRow("WGS84 below floor") << 500.0 << 1000.0 << "WGS84" << "WGS84" << false << zurich << 440.0 << 440.0 << 400.0 << 0.0 << false;
    // Flight levels are converted with the QNH, standard here, and floors are lowered by 4 %: 1000 ft is 304.8 m,
    // compared from 292.6 m. Unknown codes like FL can't be compared.
    QTest::newRow("STD below floor") << 1000.0 << 99999.0 << "STD" << "AMSL" << true << center << 290.0 << 290.0 << 0.0 << 0.0 << false;
    QTest::newRow("STD floor margin") << 1000.0 << 99999.0 << "STD" << "AMSL" << true << center << 295.0 << 295.0 << 0.0 << 0.0 << true;
    QTest::newRow("FL unknown") << 95.0 << 195.0 << "FL" << "FL" << false << center << 0.0 << 0.0 << 0.0 << 0.0 << true;
    // Aliases of the codes, ground to 120 m above mean sea level
    QTest::newRow("SFC MSL inside") << 0.0 << 120.0 << " sfc" << "msl " << false << center << 110.0 << 110.0 << 400.0 << 0.0 << true;
    QTest::newRow("SFC MSL above") << 0.0 << 120.0 << " sfc" << "msl " << false << center << 130.0 << 130.0 << 0.0 << 0.0 << false;
}

void GeoZoneGeometryTest::_testVerticalOverlap()
{
    QFETCH(double, lowerLimit);
    QFETCH(double, upperLimit);
    QFETCH(QString, lowerReference);
    QFETCH(QString, upperReference);
    QFETCH(bool, feet);
    QFETCH(QGeoCoordinate, coordinate);
    QFETCH(double, fromAltitude);
    QFETCH(double, toAltitude);
    QFETCH(double, terrain);
    QFETCH(double, margin);
    QFETCH(bool, overlap);

    GeoZone::Volume volume;
    volume.isCircle = true;
    volume.center = coordinate;
    volume.radius = 500;
    volume.feet = feet;
    volume.lowerLimit = lowerLimit;
    volume.upperLimit = upperLimit;
    volume.setReferences(lowerReference, upperReference);
    QCOMPARE(GeoZoneVertical::overlap(volume, GeoZone::Position{ coordinate, fromAltitude, terrain }, GeoZone::Position{ coordinate, toAltitude, terrain }, margin),
             overlap);
}

void GeoZoneGeometryTest::_testFlightLevels_data()
{
    QTest::addColumn<double>("qnh");
    QTest::addColumn<double>("floorAMSL");
    QTest::addColumn<double>("ceilingAMSL");
    QTest::addColumn<QString>("text");

    // FL 95 to FL 195 in the standard atmosphere, whose sea level pressure is the QNH: 8.36 m lower per hPa below the
    // standard pressure and 8.27 m higher per hPa above it
    QTest::newRow("QNH 1013.25") << 1013.25 << 2895.60 << 5943.60 << QStringLiteral("FL 95 ≈ 2896 m AMSL - FL 195 ≈ 5944 m AMSL (QNH 1013.25 hPa)");
    QTest::newRow("QNH 1003") << 1003.0 << 2809.93 << 5857.93 << QStringLiteral("FL 95 ≈ 2810 m AMSL - FL 195 ≈ 5858 m AMSL (QNH 1003 hPa)");
    QTest::newRow("QNH 1030") << 1030.0 << 3034.11 << 6082.11 << QStringLiteral("FL 95 ≈ 3034 m AMSL - FL 195 ≈ 6082 m AMSL (QNH 1030 hPa)");
}

void GeoZoneGeometryTest::_testFlightLevels()
{
    QFETCH(double, qnh);
    QFETCH(double, floorAMSL);
    QFETCH(double, ceilingAMSL);
    QFETCH(QString, text);

    ScopedEnvironment environment;
    environment.setQnh(qnh);
    const auto meters = _setVerticalUnits(VerticalUnits::Meters);
    QCOMPARE(GeoZoneEnvironment::qnhHPa(), qnh);
    QVERIFY(qAbs(GeoZoneVertical::pressureAltitudeToAMSL(9500 * 0.3048, qnh) - floorAMSL) < 0.01);

    const QGeoCoordinate center(47, 8);
    GeoZone::Volume volume;
    volume.isCircle = true;
    volume.center = center;
    volume.radius = 500;
    volume.feet = true;
    volume.lowerLimit = 9500;
    volume.upperLimit = 19500;
    volume.setReferences(QStringLiteral("STD"), QStringLiteral("STD"));
    QVERIFY(volume.approximateLimits());

    // Checks lower the floor and raise the ceiling by the margin for air colder than standard
    const auto at = [&center](double altitude) { return GeoZone::Position{ center, altitude }; };
    const double floor = floorAMSL * (1 - GeoZoneVertical::flightLevelMargin);
    const double ceiling = ceilingAMSL * (1 + GeoZoneVertical::flightLevelMargin);
    QVERIFY(qAbs(GeoZoneVertical::limitAMSL(volume, GeoZoneVertical::Limit::Lower, at(qQNaN())) - floor) < 0.01);
    QVERIFY(qAbs(GeoZoneVertical::limitAMSL(volume, GeoZoneVertical::Limit::Upper, at(qQNaN())) - ceiling) < 0.01);
    QCOMPARE(GeoZoneVertical::position(volume, at(floor - 1)), GeoZone::VerticalPosition::Below);
    QCOMPARE(GeoZoneVertical::position(volume, at(floor + 1)), GeoZone::VerticalPosition::Inside);
    QCOMPARE(GeoZoneVertical::position(volume, at(ceiling + 1)), GeoZone::VerticalPosition::Above);
    const std::optional<std::pair<double, double>> interval = GeoZoneVertical::interval(volume, at(floor - 100), at(floor + 100));
    QVERIFY(interval && (qAbs(interval->first - 0.5) < 1e-4) && (interval->second == 1));

    GeoZone::Data data;
    data.volumes.append(volume);
    const GeoZone zone(data);
    QVERIFY(zone.approximateLimits());
    QCOMPARE(GeoZoneText::verticalLimits(zone.data()), text);

    // Implausible values from the application are replaced by the standard pressure
    environment.setQnh(0);
    QCOMPARE(GeoZoneEnvironment::qnhHPa(), GeoZoneEnvironment::kStandardPressureHPa);
    environment.setQnh(qQNaN());
    QCOMPARE(GeoZoneEnvironment::qnhHPa(), GeoZoneEnvironment::kStandardPressureHPa);
}

void GeoZoneGeometryTest::_testAreaIntersection()
{
    const QGeoCoordinate center(47, 8);
    const auto square = [](const QGeoCoordinate &squareCenter, double halfSide) {
        return QList<QGeoCoordinate>{ squareCenter.atDistanceAndAzimuth(halfSide * M_SQRT2, 45), squareCenter.atDistanceAndAzimuth(halfSide * M_SQRT2, 135),
                                      squareCenter.atDistanceAndAzimuth(halfSide * M_SQRT2, 225), squareCenter.atDistanceAndAzimuth(halfSide * M_SQRT2, 315) };
    };
    const auto area = [](const QList<QGeoCoordinate> &polygon, double lowest, double highest, double maxTerrain = qQNaN(), double minTerrain = qQNaN()) {
        return GeoZone::Area{ polygon, GeoZone::Position{ polygon.first(), lowest, maxTerrain }, GeoZone::Position{ polygon.first(), highest, minTerrain } };
    };
    const auto circleZone = [](const QGeoCoordinate &zoneCenter, double radius) {
        GeoZone::Volume volume;
        volume.isCircle = true;
        volume.center = zoneCenter;
        volume.radius = radius;
        GeoZone::Data data;
        data.volumes.append(volume);
        return data;
    };
    const QList<QGeoCoordinate> survey = square(center, 500);

    // A small zone between the flight lines of a survey
    QVERIFY(GeoZone(circleZone(center, 20)).intersectsArea(area(survey, 100, 200)));
    QVERIFY(GeoZone(circleZone(center.atDistanceAndAzimuth(540, 90), 50)).intersectsArea(area(survey, 100, 200)));
    QVERIFY(!GeoZone(circleZone(center.atDistanceAndAzimuth(600, 90), 50)).intersectsArea(area(survey, 100, 200)));

    // Polygon zones inside the area, around it, and with the area in a hole
    GeoZone::Data small;
    small.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing(square(center.atDistanceAndAzimuth(200, 0), 10)) } });
    QVERIFY(GeoZone(small).intersectsArea(area(survey, 100, 200)));
    GeoZone::Data large;
    large.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing(square(center, 2000)) } });
    QVERIFY(GeoZone(large).intersectsArea(area(survey, 100, 200)));
    large.volumes[0].rings.append(GeoZone::toRing(square(center, 1000)));
    QVERIFY(!GeoZone(large).intersectsArea(area(survey, 100, 200)));
    QVERIFY(!GeoZone(small).intersectsArea(area(square(center.atDistanceAndAzimuth(3000, 0), 500), 100, 200)));

    // A polygon without an outer boundary, as a damaged parse cache can restore, overlaps nothing: the other volumes
    // of the zone are still found, and its holes are no boundary to measure a distance to
    GeoZone::Data damaged;
    damaged.volumes.append(GeoZone::Volume{ false, { GeoZone::Ring(), GeoZone::toRing(square(center, 100)) } });
    damaged.volumes.append(GeoZone::Volume{ false, { GeoZone::Ring() } });
    damaged.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing(square(center.atDistanceAndAzimuth(2000, 90), 100)) } });
    {
        const GeoZone zone(damaged);
        // Over the hole of the first volume and north of the third
        const QList<QGeoCoordinate> triangle = { _offsetFrom(center, -500, 0), _offsetFrom(center, 500, 0), _offsetFrom(center, 500, 2500) };
        QVERIFY(zone.box().intersects(GeoZoneBox::fromPath(triangle)));
        QVERIFY(!zone.intersectsArea(area(triangle, 100, 200)));
        QVERIFY(zone.intersectsArea(area(square(center.atDistanceAndAzimuth(1800, 90), 500), 100, 200)));
        QVERIFY(!zone.contains(center));
        QVERIFY(!zone.intersectsPath({ center.atDistanceAndAzimuth(1000, 270), center.atDistanceAndAzimuth(1000, 90) }));
        QVERIFY(_near(zone.distanceTo(center), 1900, 2));
    }
    damaged.volumes.removeLast();
    {
        const GeoZone zone(damaged);
        QVERIFY(!zone.box().isValid());
        QVERIFY(!zone.intersectsArea(area(survey, 100, 200)));
        QCOMPARE(zone.distanceTo(center), qInf());
        QVERIFY(zone.exclusionPolygons().isEmpty());
    }

    // Vertical limits: 150 m above ground and higher, the area flown 80 to 150 m above the ground
    GeoZone::Data elevated = circleZone(center, 100);
    elevated.volumes[0].lowerLimit = 150;
    elevated.volumes[0].lowerReference = GeoZone::VerticalReference::Ground;
    QVERIFY(GeoZone(elevated).intersectsArea(area(survey, 400, 450, 320, 300)));
    elevated.volumes[0].lowerLimit = 160;
    QVERIFY(!GeoZone(elevated).intersectsArea(area(survey, 400, 450, 320, 300)));
    // Unknown terrain can't exclude the zone
    QVERIFY(GeoZone(elevated).intersectsArea(area(survey, 400, 450)));
}

void GeoZoneGeometryTest::_testSharedGeometryHelpers()
{
    using namespace GeoZoneGeometry;

    // The distance to a segment and its square, beside it, beyond its ends and for a segment without length
    const QPointF a(0, 0);
    const QPointF b(10, 0);
    for (const QPointF &point : { QPointF(5, 3), QPointF(-4, 3), QPointF(13, -4), QPointF(2, 0), QPointF(0, 0) }) {
        const double distance = distanceToSegment(point, a, b);
        QCOMPARE(distanceToSegmentSquared(point, a, b), distance * distance);
    }
    QCOMPARE(distanceToSegment(QPointF(5, 3), a, b), 3.0);
    QCOMPARE(distanceToSegment(QPointF(-4, 3), a, b), 5.0);
    QCOMPARE(distanceToSegment(QPointF(13, -4), a, b), 5.0);
    QCOMPARE(distanceToSegmentSquared(QPointF(3, 4), a, a), 25.0);

    // An edge folding back over the previous one, unlike one going on straight or turning
    QVERIFY(foldsBack(QPointF(0, 0), QPointF(2, 0), QPointF(1, 0)));
    QVERIFY(foldsBack(QPointF(0, 0), QPointF(2, 0), QPointF(-1, 0)));
    QVERIFY(!foldsBack(QPointF(0, 0), QPointF(1, 0), QPointF(2, 0)));
    QVERIFY(!foldsBack(QPointF(0, 0), QPointF(2, 0), QPointF(1, 1)));
    QVERIFY(!isSimple({ QPointF(0, 0), QPointF(2, 0), QPointF(1, 0), QPointF(1, 2) }));

    // The chain simplifier keeps the vertices farther than the tolerance from the chords, the same with distances
    // and with squared ones, also for a chain wrapping around the end of the ring
    const QList<QPointF> ring = { { 0, 0 }, { 2, 0.4 }, { 4, 3 }, { 6, 0.4 }, { 8, 0 }, { 8, 8 }, { 4, 8.3 }, { 0, 8 } };
    const auto kept = [&ring](qsizetype first, qsizetype last, double tolerance, bool keepFarthest, bool squared) {
        QList<bool> keep(ring.count(), false);
        if (squared) {
            simplifyChain(ring, first, last, tolerance * tolerance, keep, keepFarthest, distanceToSegmentSquared);
        } else {
            simplifyChain(ring, first, last, tolerance, keep, keepFarthest);
        }
        QList<int> indexes;
        for (int i = 0; i < keep.count(); i++) {
            if (keep[i]) {
                indexes.append(i);
            }
        }
        return indexes;
    };
    for (const bool squared : { false, true }) {
        // Vertex 2 is 3 off the chord from 0 to 4, vertices 1 and 3 are 0.88 off the chords to it
        QCOMPARE(kept(0, 4, 1, false, squared), QList<int>({ 2 }));
        QCOMPARE(kept(0, 4, 0.3, false, squared), QList<int>({ 1, 2, 3 }));
        QCOMPARE(kept(0, 4, 5, false, squared), QList<int>());
        QCOMPARE(kept(0, 4, 5, true, squared), QList<int>({ 2 }));
        // From vertex 5 around to vertex 0, where vertex 6 is 0.3 off the chord from 5 to 7
        QCOMPARE(kept(5, 8, 0.2, false, squared), QList<int>({ 6, 7 }));
        QCOMPARE(kept(5, 8, 1, false, squared), QList<int>({ 7 }));
        QCOMPARE(kept(4, 8, 5, false, squared), QList<int>({ 6 }));
    }
}

void GeoZoneGeometryTest::_testShapeSimplification()
{
    // Dense 5 km circle with a 40 m hole
    const QGeoCoordinate center(47.0, 8.0);
    const QList<QGeoCoordinate> ring = _circleRing(center, 5000, 10000);
    const GeoZoneShape shape(nullptr, { GeoZone::toRing(ring), GeoZone::toRing(_circleRing(center, 20, 8)) });

    const QList<QList<QPointF>> full = shape.mercatorRings(GeoZoneShape::fullDetailZoomLevel);
    QCOMPARE(full.count(), 2);
    QCOMPARE(full.first().count(), ring.count());

    const int zoomLevel = 10;
    const QList<QList<QPointF>> simplifiedRings = shape.mercatorRings(zoomLevel);
    QCOMPARE(simplifiedRings.count(), 1); // The hole is under a pixel at this zoom level
    const QList<QPointF> simplified = simplifiedRings.first();
    QVERIFY(simplified.count() >= 3);
    QVERIFY(simplified.count() < 100);
    QCOMPARE(shape.mercatorRings(16).count(), 2);

    // Shapes under a pixel become a triangle spanning them instead of keeping every vertex
    const QList<QGeoCoordinate> smallRing = _circleRing(center, 50, 200);
    const GeoZoneShape smallShape(nullptr, { GeoZone::toRing(smallRing) });
    QList<QGeoCoordinate> triangle;
    const QList<QList<QPointF>> smallRings = smallShape.mercatorRings(5);
    for (const QPointF &point : smallRings.first()) {
        triangle.append(GeoZoneShape::fromMercator(point));
    }
    QCOMPARE(triangle.count(), 3);
    const QList<double> sides = { triangle[0].distanceTo(triangle[1]), triangle[1].distanceTo(triangle[2]), triangle[2].distanceTo(triangle[0]) };
    QVERIFY(*std::max_element(sides.cbegin(), sides.cend()) > 95); // Spans the 100 m diameter
    QVERIFY(*std::min_element(sides.cbegin(), sides.cend()) > 65);
    QCOMPARE(smallShape.mercatorRings(GeoZoneShape::fullDetailZoomLevel).first().count(), smallRing.count());

    // Simplified vertices are original vertices and every original vertex stays within half a pixel of the outline
    const double tolerance = 0.5 / GeoZoneShape::mercatorPixels(zoomLevel);
    for (const QPointF &vertex : simplified) {
        QVERIFY(full.first().contains(vertex));
    }
    for (const QPointF &vertex : full.first()) {
        QVERIFY(_distanceToRing(vertex, simplified) <= tolerance * 1.0001);
    }

    // A 1 km circle is 2000 m / 104.26 m per pixel wide at zoom level 10 and 47 degrees latitude
    const GeoZoneShape circle(nullptr, center, 1000);
    const double widthPixels = circle.mercatorBounds().width() * GeoZoneShape::mercatorPixels(zoomLevel);
    QVERIFY2(qAbs(widthPixels - 19.18) < 0.2, qPrintable(QString::number(widthPixels)));
    QCOMPARE(circle.mercatorBounds().height(), circle.mercatorBounds().width());
}

#ifndef GEOZONE_CORE_TEST
void GeoZoneGeometryTest::_testMapLayerTriangulation()
{
    const auto area = [](const QList<QPointF> &triangles) {
        double total = 0;
        for (qsizetype i = 0; (i + 2) < triangles.count(); i += 3) {
            const QPointF a = triangles[i + 1] - triangles[i];
            const QPointF b = triangles[i + 2] - triangles[i];
            total += std::abs((a.x() * b.y()) - (a.y() * b.x())) / 2;
        }
        return total;
    };

    // A square with a square hole fills the area between them
    const QList<QPointF> outer = { { 0.5, 0.5 }, { 0.5001, 0.5 }, { 0.5001, 0.5001 }, { 0.5, 0.5001 } };
    const QList<QPointF> hole = { { 0.50004, 0.50004 }, { 0.50006, 0.50004 }, { 0.50006, 0.50006 }, { 0.50004, 0.50006 } };
    const GeoZoneMapLayer::Triangulation square = GeoZoneMapLayer::triangulatePolygon({ outer, hole });
    QCOMPARE(square.rings.count(), 2);
    QVERIFY(qAbs(area(square.triangles) - (1e-8 - 4e-10)) < 1e-11);
    QVERIFY(qAbs(square.center.x() - 0.50005) < 1e-9);

    // A shape crossing the antimeridian stays in one piece
    const QList<QPointF> crossing = { { 0.9999, 0.5 }, { 0.0001, 0.5 }, { 0.0001, 0.5001 }, { 0.9999, 0.5001 } };
    const GeoZoneMapLayer::Triangulation wrapped = GeoZoneMapLayer::triangulatePolygon({ crossing });
    QVERIFY(qAbs(area(wrapped.triangles) - 2e-8) < 1e-11);
    QVERIFY(qAbs(wrapped.center.x() - 1.0) < 1e-9);

    // Circles follow the radius in meters
    const QGeoCoordinate center(47, 8);
    const GeoZoneMapLayer::Triangulation circle = GeoZoneMapLayer::triangulateCircle(center, 1000);
    const QPointF mercatorCenter = GeoZoneShape::toMercator(center);
    const double mercatorRadius = (GeoZoneShape::toMercator(center.atDistanceAndAzimuth(1000, 90)) - mercatorCenter).x();
    QVERIFY(qAbs((area(circle.triangles) / (M_PI * mercatorRadius * mercatorRadius)) - 1) < 0.01);
    QVERIFY(GeoZoneMapLayer::triangulateCircle(center, 0).triangles.isEmpty());
    // With the segments their size on the map needs: few for the small ones, of which a country seen whole has many
    QCOMPARE(circle.rings.constFirst().count(), GeoZoneMapLayer::maxCircleSegments);
    QCOMPARE(GeoZoneMapLayer::triangulateCircle(center, 1000, 8).triangles.count(), 24);
    QCOMPARE(GeoZoneMapLayer::circleSegments(0), GeoZoneMapLayer::minCircleSegments);
    QCOMPARE(GeoZoneMapLayer::circleSegments(0.4), GeoZoneMapLayer::minCircleSegments);
    QCOMPARE(GeoZoneMapLayer::circleSegments(2000), GeoZoneMapLayer::maxCircleSegments);
    int previousSegments = 0;
    for (const double radiusPixels : { 0.5, 1.0, 3.0, 10.0, 30.0, 100.0, 200.0 }) {
        const int segments = GeoZoneMapLayer::circleSegments(radiusPixels);
        QVERIFY2((segments >= previousSegments) && (segments >= GeoZoneMapLayer::minCircleSegments) && (segments < GeoZoneMapLayer::maxCircleSegments) &&
                 ((segments % 4) == 0), qPrintable(QStringLiteral("%1: %2").arg(radiusPixels).arg(segments)));
        // The sides stay within a quarter of a pixel of the circle
        QVERIFY2((radiusPixels * (1 - std::cos(M_PI / segments))) <= 0.25, qPrintable(QStringLiteral("%1: %2").arg(radiusPixels).arg(segments)));
        previousSegments = segments;
    }
    QVERIFY(previousSegments > (GeoZoneMapLayer::maxCircleSegments / 2));
    QVERIFY(GeoZoneMapLayer::triangulatePolygon({ { { 0.5, 0.5 }, { 0.6, 0.6 } } }).triangles.isEmpty());

    // Simplified rings can cross themselves, filled even-odd
    const QList<QPointF> bowtie = { { 0.5, 0.5 }, { 0.5001, 0.5001 }, { 0.5001, 0.5 }, { 0.5, 0.5001 } };
    const GeoZoneMapLayer::Triangulation crossed = GeoZoneMapLayer::triangulatePolygon({ bowtie });
    QVERIFY(qAbs(area(crossed.triangles) - 0.5e-8) < 1e-11);
    for (const QPointF &vertex : crossed.triangles) {
        QVERIFY((vertex.x() >= 0.5 - 1e-9) && (vertex.x() <= 0.5001 + 1e-9) && (vertex.y() >= 0.5 - 1e-9) && (vertex.y() <= 0.5001 + 1e-9));
    }

    // The map transform is found next to the antimeridian, where coordinates east of it can't be projected
    const QPointF itemCenter(800, 450);
    for (const QGeoCoordinate &mapCenter : { QGeoCoordinate(47, 179.999), QGeoCoordinate(47, 8), QGeoCoordinate(-85, 8) }) {
        const double pixels = GeoZoneShape::mercatorPixels(13);
        const auto toItem = [&mapCenter, &itemCenter, pixels](const QGeoCoordinate &coordinate) {
            if (!coordinate.isValid()) {
                return QPointF(qQNaN(), qQNaN());
            }
            QPointF offset = GeoZoneShape::toMercator(coordinate) - GeoZoneShape::toMercator(mapCenter);
            offset.rx() -= std::round(offset.x());
            return itemCenter + (offset * pixels);
        };
        QTransform transform;
        QVERIFY(GeoZoneMapLayer::mercatorTransform(mapCenter, 13, toItem, transform));
        const QPointF mapped = transform.map(GeoZoneShape::toMercator(mapCenter.atDistanceAndAzimuth(500, 225)));
        const QPointF expected = toItem(mapCenter.atDistanceAndAzimuth(500, 225));
        QVERIFY2((mapped - expected).manhattanLength() < 0.01, qPrintable(QStringLiteral("%1 %2").arg(mapped.x()).arg(expected.x())));
    }
    QTransform transform;
    QVERIFY(!GeoZoneMapLayer::mercatorTransform(QGeoCoordinate(), 13, [](const QGeoCoordinate &) { return QPointF(); }, transform));
}
void GeoZoneGeometryTest::_testMapLayerNodes()
{
    // Circles of 8 km around places west of the center, large enough on the map for all their segments, and too many
    // of them for the vertices of one scene graph node. East of them a zone requiring an authorisation, which is
    // drawn after them.
    const QGeoCoordinate center(47, 8);
    constexpr int circleCount = 400;
    QJsonArray features;
    for (int i = 0; i < circleCount; i++) {
        const QGeoCoordinate circleCenter = center.atDistanceAndAzimuth(5200, 270).atDistanceAndAzimuth((i % 20) * 40.0, 0).atDistanceAndAzimuth((i / 20) * 40.0, 90);
        features.append(_circleFeature(QStringLiteral("C%1").arg(i), QStringLiteral("CONDITIONAL"), circleCenter, 8000));
    }
    const QGeoCoordinate lastCenter = center.atDistanceAndAzimuth(9000, 90);
    features.append(_circleFeature(QStringLiteral("A"), QStringLiteral("REQ_AUTHORISATION"), lastCenter, 1000));
    const QTemporaryDir dir;
    QVERIFY(dir.isValid());
    GeoZoneManager manager(dir.filePath(QStringLiteral("storage")));
    QString errorString;
    QVERIFY2(manager.repository()->loadFile(_writeFeatures(dir, QStringLiteral("zones.json"), features), errorString), qPrintable(errorString));
    QCOMPARE(manager.zoneCount(), circleCount + 1);

    // A map without tiles, 26 m per pixel
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtLocation\nimport QtPositioning\n"
                      "Map {\n    width: 1000; height: 600\n    plugin: Plugin { name: \"itemsoverlay\" }\n"
                      "    center: QtPositioning.coordinate(47, 8)\n    zoomLevel: 12\n}\n", QUrl());
    const std::unique_ptr<QQuickItem> map(qobject_cast<QQuickItem*>(component.create()));
    QVERIFY2(map, qPrintable(component.errorString()));
    QQuickWindow window;
    window.setColor(Qt::black);
    window.resize(1000, 600);
    map->setParentItem(window.contentItem());

    GeoZoneMapModel model(&manager);
    GeoZoneMapLayer layer;
    layer.setParentItem(map.get());
    layer.setSize(map->size());
    const QColor conditional(Qt::yellow);
    const QColor authorisation(255, 128, 0);
    layer.setRestrictionColors({ QColor(Qt::red), authorisation, conditional, QColor(Qt::gray), QColor(Qt::blue), QColor(Qt::gray) });
    layer.setMap(map.get());
    layer.setModel(&model);
    model.setView(QGeoRectangle(center.atDistanceAndAzimuth(20000, 315), center.atDistanceAndAzimuth(20000, 135)), 12, false);
    QCOMPARE(model.shapes().count(), circleCount + 1);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_VERIFY(layer.vertexCount() > 0);
    (void) window.grabWindow();
    QTRY_VERIFY(!layer.nodeVertexCounts().isEmpty());
    // The renderer draws the nodes below a transform as they are until it changes, like when the map moves, and merged
    // from then on
    QVERIFY(map->setProperty("center", QVariant::fromValue(center.atDistanceAndAzimuth(500, 0))));
    (void) window.grabWindow();
    const QImage image = window.grabWindow();

    // The renderer draws the nodes of a material together and refers to their vertices with 16 bit indexes, starting
    // from 0 for a node which doesn't fit in what is left of them: no node may have more vertices than they can refer to
    constexpr int maxIndexedVertices = 0xfffe;
    QVERIFY2(layer.vertexCount() > (3 * maxIndexedVertices), qPrintable(QString::number(layer.vertexCount())));
    int nodeVertices = 0;
    for (const int count : layer.nodeVertexCounts()) {
        QVERIFY2((count > 0) && (count <= maxIndexedVertices), qPrintable(QString::number(count)));
        // Whole triangles
        QCOMPARE(count % 3, 0);
        nodeVertices += count;
    }
    QCOMPARE(nodeVertices, layer.vertexCount());

    // With the outlines only, the fills are left out: what stays are the two triangles of each outline segment
    const int filledVertexCount = layer.vertexCount();
    layer.setOutlinesOnly(true);
    QTRY_VERIFY(layer.vertexCount() < filledVertexCount);
    QVERIFY(layer.vertexCount() > 0);
    QCOMPARE(layer.vertexCount() % 6, 0);
    layer.setOutlinesOnly(false);
    QTRY_COMPARE(layer.vertexCount(), filledVertexCount);

    // Where the scene graph draws them, the zone drawn last is there, like the first ones
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        return;
    }
    const auto pixelAt = [&image, &map, &window](const QGeoCoordinate &coordinate) {
        QPointF point;
        (void) QMetaObject::invokeMethod(map.get(), "fromCoordinate", Q_RETURN_ARG(QPointF, point), Q_ARG(QGeoCoordinate, coordinate), Q_ARG(bool, false));
        return image.pixelColor((point * window.devicePixelRatio()).toPoint());
    };
    const QColor background = pixelAt(lastCenter.atDistanceAndAzimuth(5000, 0));
    QVERIFY2((background.red() == background.green()) && (background.red() == background.blue()), qPrintable(background.name()));
    const QColor first = pixelAt(center.atDistanceAndAzimuth(5000, 270));
    QVERIFY2((first.red() > 200) && (first.green() > 200) && (first.blue() < 50), qPrintable(first.name()));
    const QColor last = pixelAt(lastCenter);
    QVERIFY2((last != background) && (last.red() > (last.green() + 15)) && (last.green() > (last.blue() + 15)), qPrintable(last.name()));
    // Its outline, opaque
    QColor outline = background;
    for (int meters = 900; meters <= 1100; meters += 13) {
        const QColor pixel = pixelAt(lastCenter.atDistanceAndAzimuth(meters, 90));
        if (pixel.blue() < outline.blue()) {
            outline = pixel;
        }
    }
    QVERIFY2((outline.red() > 200) && (outline.green() > 90) && (outline.green() < 170) && (outline.blue() < 60), qPrintable(outline.name()));
}
#endif

void GeoZoneGeometryTest::_testAntimeridian()
{
    // A zone from 179.5 E to 179.5 W published with its longitudes jumping across the antimeridian
    ZoneOwner owner;
    GeoZone::Data crossingData;
    crossingData.identifier = QStringLiteral("CROSSING");
    crossingData.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing({ QGeoCoordinate(-17, 179.5), QGeoCoordinate(-16, 179.5),
                                                                            QGeoCoordinate(-16, -179.5), QGeoCoordinate(-17, -179.5) }) } });
    GeoZone *const crossing = owner.add(crossingData);
    QVERIFY(crossing->boundingBox().width() < 1.01);
    QVERIFY(crossing->contains(QGeoCoordinate(-16.5, 179.9)));
    QVERIFY(crossing->contains(QGeoCoordinate(-16.5, -179.9)));
    QVERIFY(crossing->contains(QGeoCoordinate(-16.5, 180)));
    QVERIFY(!crossing->contains(QGeoCoordinate(-16.5, 0)));
    QVERIFY(!crossing->contains(QGeoCoordinate(-16.5, 179)));
    const double expectedDistance = QGeoCoordinate(-16.5, -179).distanceTo(QGeoCoordinate(-16.5, -179.5));
    QVERIFY(qAbs(crossing->distanceTo(QGeoCoordinate(-16.5, -179)) - expectedDistance) < (expectedDistance * 0.005));
    const QList<QList<QGeoCoordinate>> exclusionPolygons = crossing->exclusionPolygons();
    QCOMPARE(exclusionPolygons.count(), 1);
    for (const QGeoCoordinate &coordinate : exclusionPolygons.first()) {
        QVERIFY(coordinate.isValid());
    }

    // A path crossing the antimeridian enters at the west edge of the zone
    const std::optional<GeoZone::PathEntry> entry = crossing->pathEntry({ { QGeoCoordinate(-16.5, 179) }, { QGeoCoordinate(-16.5, -179) } });
    QVERIFY(entry);
    QVERIFY(qAbs(entry->position.coordinate.longitude() - 179.5) < 1e-6);
    QVERIFY(!crossing->pathEntry({ { QGeoCoordinate(-16.5, 179) }, { QGeoCoordinate(-16.5, 0) } }));

    // The index finds zones on both sides of the antimeridian without matching the rest of the world
    GeoZone::Data circleData;
    circleData.identifier = QStringLiteral("CIRCLE");
    GeoZone::Volume circleVolume;
    circleVolume.isCircle = true;
    circleVolume.center = QGeoCoordinate(-16.5, 179.99);
    circleVolume.radius = 5000;
    circleData.volumes.append(circleVolume);
    GeoZone::Data farData;
    farData.identifier = QStringLiteral("FAR");
    farData.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing({ QGeoCoordinate(-17, -0.5), QGeoCoordinate(-16, -0.5), QGeoCoordinate(-16, 0.5) }) } });
    GeoZoneIndex index;
    index.build({ crossing, owner.add(circleData), owner.add(farData) });
    QCOMPARE(index.query(-16.5, -179.99, -16.5, -179.99), QList<int>({ 0, 1 }));
    QCOMPARE(index.query(-16.5, 179.99, -16.5, 179.99), QList<int>({ 0, 1 }));
    QCOMPARE(index.query(-16.5, 179.2, -16.5, 179.2), QList<int>());
    QCOMPARE(index.query(QGeoRectangle(QGeoCoordinate(-16, 179), QGeoCoordinate(-17, -179))), QList<int>({ 0, 1 }));
    QCOMPARE(index.query(-16.5, -0.1, -16.4, 0.1), QList<int>({ 2 }));
    const auto [west, east] = GeoZoneBox::longitudeSpan(179, -179);
    QCOMPARE(index.query(-16.5, west, -16.5, east), QList<int>({ 0, 1 }));

    // The map shape stays narrow and is found by views on either side of the antimeridian
    const GeoZoneShape shape(crossing, crossing->data().volumes[0].rings);
    QVERIFY(shape.mercatorBounds().width() < 0.01);
    const double y = GeoZoneShape::toMercator(QGeoCoordinate(-16.5, 0)).y();
    QVERIFY(shape.mercatorBounds().intersects({ 0.0, y - 0.001, 0.0005, y + 0.001 }));
    QVERIFY(shape.mercatorBounds().intersects({ 0.9995, y - 0.001, 1.0, y + 0.001 }));
    QVERIFY(!shape.mercatorBounds().intersects({ 0.5, y - 0.001, 0.6, y + 0.001 }));
}

void GeoZoneGeometryTest::_testBoxAcrossAntimeridian()
{
    // A west longitude larger than the east one crosses the antimeridian, the east one continues past 180 degrees
    const GeoZoneBox crossing(-17, 179.5, -16, -179.5);
    QVERIFY(crossing.isValid());
    QVERIFY(crossing.crossesAntimeridian());
    QCOMPARE(crossing.west(), 179.5);
    QCOMPARE(crossing.east(), 180.5);
    QCOMPARE(crossing.width(), 1.0);
    QCOMPARE(crossing.center().latitude(), -16.5);
    QCOMPARE(qAbs(crossing.center().longitude()), 180.0);
    QVERIFY(crossing.contains(QGeoCoordinate(-16.5, 179.9)));
    QVERIFY(crossing.contains(QGeoCoordinate(-16.5, -179.9)));
    QVERIFY(crossing.contains(QGeoCoordinate(-16.5, 180)));
    QVERIFY(crossing.contains(QGeoCoordinate(-16.5, -180)));
    QVERIFY(!crossing.contains(QGeoCoordinate(-16.5, 179)));
    QVERIFY(!crossing.contains(QGeoCoordinate(-16.5, 0)));
    QVERIFY(!crossing.contains(QGeoCoordinate(-15.5, 179.9)));
    QVERIFY(!GeoZoneBox().contains(QGeoCoordinate(0, 0)));

    // Boxes on either side, single points and meridian segments intersect it, the rest of the world doesn't
    QVERIFY(crossing.intersects(GeoZoneBox(-16.6, 179, -16.4, 179.6)));
    QVERIFY(crossing.intersects(GeoZoneBox(-16.6, -179.6, -16.4, -179)));
    QVERIFY(crossing.intersects(GeoZoneBox(-16.5, -179.9, -16.5, -179.9)));
    QVERIFY(GeoZoneBox(-16.6, 179.9, -16.4, 179.9).intersects(crossing));
    QVERIFY(!crossing.intersects(GeoZoneBox(-16.6, -179, -16.4, 179)));
    QVERIFY(!crossing.intersects(GeoZoneBox(-15.9, 179, -15, -179)));
    QVERIFY(!crossing.intersects(GeoZoneBox()));
    QVERIFY(GeoZoneBox(-17, -100, -16, 300).intersects(GeoZoneBox(-16.5, 0, -16.5, 0)));

    // Converts both ways with QGeoRectangle, which crosses the antimeridian the same way
    const QGeoRectangle rectangle(QGeoCoordinate(-16, 179.5), QGeoCoordinate(-17, -179.5));
    QVERIFY(GeoZoneBox(rectangle) == crossing);
    QVERIFY(crossing.toRectangle() == rectangle);
    QVERIFY(!GeoZoneBox(QGeoRectangle()).isValid());
    QVERIFY(!crossing.toRectangle().contains(QGeoCoordinate(-16.5, 0)));

    // Paths and polygons follow their edges, which go the shorter way around
    const QList<QGeoCoordinate> polygon = { QGeoCoordinate(-17, 179.5), QGeoCoordinate(-16, 179.5), QGeoCoordinate(-16, -179.5), QGeoCoordinate(-17, -179.5) };
    QVERIFY(GeoZoneBox::fromPath(polygon) == crossing);
    const GeoZoneBox longEdges = GeoZoneBox::fromPath({ QGeoCoordinate(0, 0), QGeoCoordinate(0, 100), QGeoCoordinate(1, -100) });
    QCOMPARE(longEdges.west(), 0.0);
    QCOMPARE(longEdges.east(), 260.0);
    QVERIFY(longEdges.contains(QGeoCoordinate(0.5, 180)));
    QVERIFY(!longEdges.contains(QGeoCoordinate(0.5, -50)));
    const GeoZoneBox segment = GeoZoneBox::fromPath({ QGeoCoordinate(-16.5, -179.9), QGeoCoordinate(-16.5, 179.9) });
    QVERIFY(segment.crossesAntimeridian());
    QVERIFY(qAbs(segment.width() - 0.2) < 1e-9);
    QCOMPARE(segment.height(), 0.0);
    QVERIFY(segment.intersects(crossing));
    QVERIFY(!segment.intersects(GeoZoneBox(-17, -1, -16, 1)));
    QVERIFY(!GeoZoneBox::fromPath({ QGeoCoordinate() }).isValid());
    const auto [west, east] = GeoZoneBox::longitudeSpan(179.9, -179.9);
    QCOMPARE(west, 179.9);
    QCOMPARE(east, -179.9);
    QVERIFY(qAbs(segment.west() - 179.9) < 1e-9);
    QVERIFY(qAbs(segment.east() - 180.1) < 1e-9);

    // Uniting boxes on both sides of the antimeridian goes the shorter way too
    const GeoZoneBox united = GeoZoneBox(-17, 179, -16, 179.5).united(GeoZoneBox(-16.5, -179.5, -15, -179));
    QVERIFY(united.crossesAntimeridian());
    QVERIFY(qAbs(united.width() - 2) < 1e-9);
    QCOMPARE(united.south(), -17.0);
    QCOMPARE(united.north(), -15.0);
    QVERIFY(GeoZoneBox().united(crossing) == crossing);

    // Distances are measured the shorter way around, across the antimeridian
    const double degree = QGeoCoordinate(-16.5, 179).distanceTo(QGeoCoordinate(-16.5, 180));
    QCOMPARE(crossing.distanceTo(QGeoCoordinate(-16.5, 180)), 0.0);
    QVERIFY(qAbs(crossing.distanceTo(QGeoCoordinate(-16.5, -178.5)) - degree) < (degree * 0.01));
    QVERIFY(qAbs(crossing.distanceTo(QGeoCoordinate(-16.5, 178.5)) - degree) < (degree * 0.01));
    QVERIFY(qAbs(GeoZoneBox(-17, 179, -16, 179.5).distanceTo(QGeoCoordinate(-16.5, -179.5)) - degree) < (degree * 0.01));
    QVERIFY(qAbs(GeoZoneBox(-17, -179.5, -16, -179).distanceTo(QGeoCoordinate(-16.5, 179.5)) - degree) < (degree * 0.01));
    QVERIFY(qIsInf(GeoZoneBox().distanceTo(QGeoCoordinate(0, 0))));

    // A zone spanning more than 180 degrees of longitude is near positions past the antimeridian, more than 180
    // degrees from its west end, so that distances limited to its surroundings find it
    ZoneOwner owner;
    GeoZone::Data wideData;
    wideData.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing({ QGeoCoordinate(-1, 0), QGeoCoordinate(-1, 50), QGeoCoordinate(-1, 100),
                                                                        QGeoCoordinate(-1, 150), QGeoCoordinate(-1, -160), QGeoCoordinate(1, -160),
                                                                        QGeoCoordinate(1, 150), QGeoCoordinate(1, 100), QGeoCoordinate(1, 50),
                                                                        QGeoCoordinate(1, 0) }) } });
    const GeoZone *const wide = owner.add(wideData);
    QVERIFY(wide->box().crossesAntimeridian());
    QVERIFY(qAbs(wide->box().width() - 200) < 1e-9);
    QVERIFY(wide->contains(GeoZone::Position{ QGeoCoordinate(0, -170) }));
    QVERIFY(!wide->contains(GeoZone::Position{ QGeoCoordinate(0, -150) }));
    QCOMPARE(wide->distanceTo(GeoZone::Position{ QGeoCoordinate(0, -170) }, 0, 100), 0.0);
    const QGeoCoordinate nearEastEnd(0, -159.99);
    const double eastDistance = nearEastEnd.distanceTo(QGeoCoordinate(0, -160));
    QVERIFY(qAbs(wide->distanceTo(GeoZone::Position{ nearEastEnd }, 0, 5000) - eastDistance) < (eastDistance * 0.01));
}

void GeoZoneGeometryTest::_testGreatCircleEdges_data()
{
    QTest::addColumn<QList<QPointF>>("ring");
    QTest::addColumn<QList<bool>>("greatCircleEdges");
    QTest::addColumn<QList<int>>("minPoints");     ///< Added to each edge
    QTest::addColumn<QList<int>>("maxPoints");
    QTest::addColumn<int>("maxVertices");
    QTest::addColumn<bool>("withinTolerance");

    constexpr int maxVertices = 200000;
    // About 1 by 1 km, which is within 1 m of the great circles at any latitude below the pole limit
    QTest::newRow("short edges") << QList<QPointF>({ { 10, 60 }, { 10.02, 60 }, { 10.02, 60.01 }, { 10, 60.01 } }) << QList<bool>() << QList<int>{ 0, 0, 0, 0 } << QList<int>{ 0, 0, 0, 0 } << maxVertices << true;
    // 111 km east-west edges at 60N, whose great circles are 420 m north of them, meridians are great circles
    QTest::newRow("high latitude") << QList<QPointF>({ { 10, 60 }, { 12, 60 }, { 12, 61 }, { 10, 61 } }) << QList<bool>() << QList<int>{ 15, 0, 15, 0 } << QList<int>{ 63, 0, 63, 0 } << maxVertices << true;
    QTest::newRow("equator and meridian") << QList<QPointF>({ { 0, 0 }, { 20, 0 }, { 20, 10 } }) << QList<bool>() << QList<int>{ 0, 0, 1 } << QList<int>{ 0, 0, 1023 } << maxVertices << true;
    // The great circle crossing the equator is on both sides of the edge, which meet at its middle
    QTest::newRow("across the equator") << QList<QPointF>({ { 0, -10 }, { 10, 10 }, { 0, 10 } }) << QList<bool>() << QList<int>{ 2, 1, 0 } << QList<int>{ 1023, 1023, 0 } << maxVertices << true;
    QTest::newRow("across the antimeridian") << QList<QPointF>({ { 179, 70 }, { -179, 70 }, { -179, 71 }, { 179, 71 } }) << QList<bool>() << QList<int>{ 15, 0, 15, 0 } << QList<int>{ 63, 0, 63, 0 } << maxVertices << true;
    // Only the great circle edges of a ring with others straight in latitude and longitude, like the parallels of AIXM
    QTest::newRow("some edges") << QList<QPointF>({ { 10, 60 }, { 12, 60 }, { 12, 61 }, { 10, 61 } }) << QList<bool>{ false, false, true, false }
                                << QList<int>{ 0, 0, 15, 0 } << QList<int>{ 0, 0, 63, 0 } << maxVertices << true;
    // The point count is bounded by the vertex limit of the ring and the subdivision limit of each edge
    QTest::newRow("vertex limit") << QList<QPointF>({ { 0, 45 }, { 60, 45 }, { 60, 50 } }) << QList<bool>() << QList<int>{ 0, 0, 0 } << QList<int>{ 7, 7, 7 } << 10 << false;
    QTest::newRow("subdivision limit") << QList<QPointF>({ { -80, 60 }, { 80, 60 }, { 0, 10 } }) << QList<bool>() << QList<int>{ 1023, 1, 1 } << QList<int>{ 1023, 1023, 1023 } << maxVertices << false;
}

void GeoZoneGeometryTest::_testGreatCircleEdges()
{
    QFETCH(QList<QPointF>, ring);
    QFETCH(QList<bool>, greatCircleEdges);
    QFETCH(QList<int>, minPoints);
    QFETCH(QList<int>, maxPoints);
    QFETCH(int, maxVertices);
    QFETCH(bool, withinTolerance);

    const QList<QPointF> &original = ring;
    const QList<QPointF> densified = GeoZoneGeometry::densifyGreatCircles(original, maxVertices, greatCircleEdges);
    QVERIFY(densified.count() <= maxVertices);
    if (densified.count() == original.count()) {
        QVERIFY(densified.isSharedWith(original));
    }

    // The vertices are kept in order, with the added points between them
    QList<qsizetype> indexes;
    for (const QPointF &vertex : original) {
        indexes.append(densified.indexOf(vertex, indexes.isEmpty() ? 0 : (indexes.last() + 1)));
        QVERIFY(indexes.last() >= 0);
    }
    QCOMPARE(indexes.first(), 0);
    for (const QPointF &point : densified) {
        QVERIFY((point.x() >= -180) && (point.x() <= 180));
    }

    double north = -90;
    for (qsizetype i = 0; i < original.count(); i++) {
        const qsizetype end = (i + 1 < original.count()) ? indexes[i + 1] : densified.count();
        const qsizetype added = end - indexes[i] - 1;
        QVERIFY2((added >= minPoints[i]) && (added <= maxPoints[i]), qPrintable(QStringLiteral("edge %1: %2 points").arg(i).arg(added)));

        // The great circle, from the azimuth and distance between the vertices, is within the tolerance of the chain
        // of edges replacing the edge
        QList<QPointF> chain = densified.mid(indexes[i], added + 1);
        chain.append(original[(i + 1) % original.count()]);
        const QGeoCoordinate from = GeoZone::toCoordinate(original[i]);
        const QGeoCoordinate to = GeoZone::toCoordinate(original[(i + 1) % original.count()]);
        for (int k = 1; k < 64; k++) {
            const QGeoCoordinate onCircle = from.atDistanceAndAzimuth(from.distanceTo(to) * k / 64, from.azimuthTo(to));
            if (greatCircleEdges.value(i, true)) {
                north = (std::max)(north, onCircle.latitude());
            }
            const GeoZoneGeometry::LocalProjection projection(onCircle);
            double distance = qInf();
            for (qsizetype j = 0; (j + 1) < chain.count(); j++) {
                distance = (std::min)(distance, GeoZoneGeometry::distanceToSegment(QPointF(), projection.lonLatToLocal(chain[j]), projection.lonLatToLocal(chain[j + 1])));
            }
            if (withinTolerance && greatCircleEdges.value(i, true)) {
                QVERIFY2(distance <= (GeoZoneGeometry::kGreatCircleToleranceMeters * 1.05), qPrintable(QStringLiteral("edge %1 at %2/64: %3 m").arg(i).arg(k).arg(distance)));
            }
        }
    }

    // Bounding boxes include the bulge of the great circles towards the pole
    if (withinTolerance) {
        QVERIFY(GeoZoneBox::fromLonLatPath(densified).north() >= (north - (GeoZoneGeometry::kGreatCircleToleranceMeters / 111000)));
    }
}

void GeoZoneGeometryTest::_testGreatCirclePaths()
{
    // A leg along the 60th parallel over one degree of longitude, about 56 km, whose great circle passes about 105 m north
    // of the parallel halfway
    const QPointF west(0, 60);
    const QPointF east(1, 60);
    const QGeoCoordinate start = GeoZone::toCoordinate(west);
    const QGeoCoordinate end = GeoZone::toCoordinate(east);
    const QGeoCoordinate onGreatCircle = GeoZone::toCoordinate(GeoZoneGeometry::greatCircleInterpolate(west, east, 0.5));
    const QGeoCoordinate onParallel(60, 0.5);
    QVERIFY(qAbs(onGreatCircle.distanceTo(onParallel) - 105) < 5);

    bool exceeded = true;
    const QList<double> fractions = GeoZoneGeometry::greatCircleFractions(west, east, GeoZoneGeometry::kPathGreatCircleToleranceMeters, &exceeded);
    QVERIFY(!exceeded);
    QVERIFY(fractions.count() > 2);
    QCOMPARE(fractions.constFirst(), 0.0);
    QCOMPARE(fractions.constLast(), 1.0);
    QVERIFY(std::is_sorted(fractions.cbegin(), fractions.cend()));
    for (qsizetype i = 1; i < fractions.count(); i++) {
        QVERIFY(GeoZoneGeometry::greatCircleDeviation(GeoZoneGeometry::greatCircleInterpolate(west, east, fractions[i - 1]),
                                                      GeoZoneGeometry::greatCircleInterpolate(west, east, fractions[i])) <= GeoZoneGeometry::kPathGreatCircleToleranceMeters);
    }
    QCOMPARE(GeoZoneGeometry::greatCircleFractions(QPointF(8, 47), QPointF(8.01, 47)), QList<double>({ 0, 1 }));

    // Small zones on the great circle are entered, and those on the parallel only passed
    const auto circleZone = [](const QGeoCoordinate &center, double radius) {
        GeoZone::Volume volume;
        volume.isCircle = true;
        volume.center = center;
        volume.radius = radius;
        GeoZone::Data data;
        data.volumes.append(volume);
        return data;
    };
    const auto squareZone = [](const QGeoCoordinate &center, double halfSize) {
        GeoZone::Data data;
        data.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing({ center.atDistanceAndAzimuth(halfSize * M_SQRT2, 45), center.atDistanceAndAzimuth(halfSize * M_SQRT2, 135),
                                                                       center.atDistanceAndAzimuth(halfSize * M_SQRT2, 225), center.atDistanceAndAzimuth(halfSize * M_SQRT2, 315) }) } });
        return data;
    };
    const QList<GeoZone::Position> leg = { GeoZone::Position{ start, 100 }, GeoZone::Position{ end, 100 } };
    for (const GeoZone::Data &data : { circleZone(onGreatCircle, 30), squareZone(onGreatCircle, 30) }) {
        const GeoZone zone(data);
        const std::optional<GeoZone::PathEntry> entry = zone.pathEntry(leg);
        QVERIFY(entry.has_value());
        QCOMPARE(entry->segment, 0);
        QVERIFY(qAbs(entry->fraction - 0.4995) < 0.0005);
        QVERIFY(onGreatCircle.distanceTo(entry->position.coordinate) < 35);
        QCOMPARE(entry->position.altitudeAMSL, 100.0);
        const QList<GeoZoneGeometry::Interval> intervals = zone.horizontalIntervals(0, start, end);
        QCOMPARE(intervals.count(), 1);
        QVERIFY(qAbs(((intervals[0].first + intervals[0].second) / 2) - 0.5) < 0.0001);
    }
    for (const GeoZone::Data &data : { circleZone(onParallel, 30), squareZone(onParallel, 30) }) {
        const GeoZone zone(data);
        QVERIFY(!zone.intersectsPath(leg));
        QVERIFY(zone.horizontalIntervals(0, start, end).isEmpty());
    }
}

void GeoZoneGeometryTest::_testGreatCircleBounds_data()
{
    QTest::addColumn<QPointF>("from");   ///< Longitude and latitude
    QTest::addColumn<QPointF>("to");
    QTest::addColumn<bool>("bulges");    ///< Beyond the latitudes of its ends

    QTest::newRow("along a parallel") << QPointF(0, 60) << QPointF(1, 60) << true;
    QTest::newRow("a quarter around") << QPointF(0, 60) << QPointF(90, 60) << true;
    QTest::newRow("across the antimeridian") << QPointF(-100, 50) << QPointF(100, 50) << true;
    QTest::newRow("southern") << QPointF(170, -60) << QPointF(-170, -60) << true;
    QTest::newRow("over the pole") << QPointF(0, 80) << QPointF(180, 80) << true;
    QTest::newRow("uneven ends") << QPointF(0, 60) << QPointF(40, 58) << true;
    QTest::newRow("descending") << QPointF(0, 60) << QPointF(40, 50) << false;
    QTest::newRow("meridian") << QPointF(8, 47) << QPointF(8, 48) << false;
    QTest::newRow("equator") << QPointF(0, 0) << QPointF(40, 0) << false;
    QTest::newRow("climbing") << QPointF(10, 20) << QPointF(20, 45) << false;
    QTest::newRow("across the equator") << QPointF(10, -30) << QPointF(60, 50) << false;
    QTest::newRow("short") << QPointF(8, 47) << QPointF(8.001, 47.0005) << false;
    QTest::newRow("same point") << QPointF(5, 5) << QPointF(5, 5) << false;
    QTest::newRow("opposite points") << QPointF(0, 10) << QPointF(180, -10) << false;
}

void GeoZoneGeometryTest::_testGreatCircleBounds()
{
    QFETCH(QPointF, from);
    QFETCH(QPointF, to);
    QFETCH(bool, bulges);

    double south = qInf();
    double north = -qInf();
    constexpr int samples = 4000;
    for (int i = 0; i <= samples; i++) {
        const double latitude = GeoZoneGeometry::greatCircleInterpolate(from, to, static_cast<double>(i) / samples).y();
        south = (std::min)(south, latitude);
        north = (std::max)(north, latitude);
    }
    // The bounds hold every point of the great circle, and are as tight as the samples tell
    const std::pair<double, double> bounds = GeoZoneGeometry::greatCircleLatitudes(from, to);
    QCOMPARE_LE(bounds.first, south);
    QCOMPARE_GE(bounds.second, north);
    QCOMPARE_GE(bounds.first, south - 1e-4);
    QCOMPARE_LE(bounds.second, north + 1e-4);
    const double endsSouth = (std::min)(from.y(), to.y());
    const double endsNorth = (std::max)(from.y(), to.y());
    QCOMPARE(((endsSouth - bounds.first) > 1e-6) || ((bounds.second - endsNorth) > 1e-6), bulges);
    // The same both ways
    const std::pair<double, double> back = GeoZoneGeometry::greatCircleLatitudes(to, from);
    QVERIFY(qAbs(back.first - bounds.first) < 1e-9);
    QVERIFY(qAbs(back.second - bounds.second) < 1e-9);
}

void GeoZoneGeometryTest::_testPathEntryPieces()
{
    // The entry of a segment as the volumes tell it one by one, each cutting the great circle into pieces itself
    const auto reference = [](const GeoZone &zone, const GeoZone::Position &from, const GeoZone::Position &to) {
        double entry = qInf();
        const QList<GeoZone::Volume> &volumes = zone.data().volumes;
        for (qsizetype v = 0; v < volumes.count(); v++) {
            const auto vertical = GeoZoneVertical::interval(volumes[v], from, to);
            if (!vertical) {
                continue;
            }
            for (const GeoZoneGeometry::Interval &interval : zone.horizontalIntervals(v, from.coordinate, to.coordinate)) {
                if ((interval.second >= vertical->first) && (interval.first <= vertical->second)) {
                    entry = (std::min)(entry, (std::max)(interval.first, vertical->first));
                    break;
                }
            }
        }
        return entry;
    };
    const auto square = [](const QGeoCoordinate &center, double halfSize) {
        return GeoZone::toRing({ center.atDistanceAndAzimuth(halfSize * M_SQRT2, 45), center.atDistanceAndAzimuth(halfSize * M_SQRT2, 135),
                                 center.atDistanceAndAzimuth(halfSize * M_SQRT2, 225), center.atDistanceAndAzimuth(halfSize * M_SQRT2, 315) });
    };
    // Zones of a polygon from 500 m AMSL up, a circle up to 300 m, and a polygon at all altitudes, at a middle and a
    // high latitude and across the antimeridian
    const auto zoneAt = [&square](const QGeoCoordinate &center) {
        GeoZone::Volume high{ false, { square(center, 20000) } };
        high.lowerLimit = 500;
        high.lowerReference = GeoZone::VerticalReference::MeanSeaLevel;
        GeoZone::Volume low;
        low.isCircle = true;
        low.center = center.atDistanceAndAzimuth(30000, 90);
        low.radius = 15000;
        low.upperLimit = 300;
        low.upperReference = GeoZone::VerticalReference::MeanSeaLevel;
        const GeoZone::Volume all{ false, { square(center.atDistanceAndAzimuth(40000, 180), 5000) } };
        GeoZone::Data data;
        data.volumes = { high, low, all };
        return data;
    };
    quint32 seed = 2029;
    const auto random = [&seed]() {
        seed = (seed * 1103515245u) + 12345u;
        return static_cast<double>((seed >> 8) & 0xFFFF) / 0xFFFF;
    };
    int entered = 0;
    int subdivided = 0;
    for (const QGeoCoordinate &center : { QGeoCoordinate(47, 8), QGeoCoordinate(84, 20), QGeoCoordinate(-60, 179.9) }) {
        const GeoZone zone(zoneAt(center));
        for (int i = 0; i < 400; i++) {
            // Short legs around the zone and legs of hundreds of kilometers passing it, level, climbing and unknown
            const double reach = (i % 4 == 0) ? 600000 : ((i % 4 == 1) ? 150000 : 40000);
            const auto position = [&]() {
                GeoZone::Position result{ center.atDistanceAndAzimuth(random() * reach, random() * 360) };
                result.altitudeAMSL = (i % 7 == 0) ? qQNaN() : (random() * 1000);
                return result;
            };
            const GeoZone::Position from = position();
            const GeoZone::Position to = position();
            const double expected = reference(zone, from, to);
            const std::optional<GeoZone::PathEntry> entry = zone.pathEntry({ from, to });
            const QByteArray leg = QStringLiteral("%1,%2 to %3,%4").arg(from.coordinate.latitude(), 0, 'f', 6).arg(from.coordinate.longitude(), 0, 'f', 6)
                                       .arg(to.coordinate.latitude(), 0, 'f', 6).arg(to.coordinate.longitude(), 0, 'f', 6).toUtf8();
            QVERIFY2(entry.has_value() == std::isfinite(expected), leg.constData());
            if (entry) {
                QVERIFY2(entry->fraction == expected, leg.constData());
                entered++;
            }
            const QPointF a(from.coordinate.longitude(), from.coordinate.latitude());
            const QPointF b(to.coordinate.longitude(), to.coordinate.latitude());
            subdivided += (GeoZoneGeometry::greatCircleFractions(a, b).count() > 2) ? 1 : 0;
        }
    }
    // Both kinds of legs, entering and passing, were compared
    QCOMPARE_GT(entered, 100);
    QCOMPARE_LT(entered, 1100);
    QCOMPARE_GT(subdivided, 300);

    // A leg along the 60th parallel over ten degrees of longitude, whose great circle passes 10 km north of it halfway:
    // a zone there is entered although it is north of both ends, one on the parallel isn't
    const QPointF west(0, 60);
    const QPointF east(10, 60);
    const QGeoCoordinate halfway = GeoZone::toCoordinate(GeoZoneGeometry::greatCircleInterpolate(west, east, 0.5));
    QCOMPARE_GT(halfway.distanceTo(QGeoCoordinate(60, 5)), 10000.0);
    GeoZone::Data bulge;
    bulge.volumes.append(GeoZone::Volume{ false, { square(halfway, 500) } });
    const QList<GeoZone::Position> leg = { GeoZone::Position{ GeoZone::toCoordinate(west) }, GeoZone::Position{ GeoZone::toCoordinate(east) } };
    QVERIFY(GeoZone(bulge).intersectsPath(leg));
    GeoZone::Data parallel;
    parallel.volumes.append(GeoZone::Volume{ false, { square(QGeoCoordinate(60, 5), 500) } });
    QVERIFY(!GeoZone(parallel).intersectsPath(leg));
}

void GeoZoneGeometryTest::_testMercatorEdges()
{
    // Maps draw in mercator, where edges straight in latitude and longitude curve, so long ones get points following
    // them within 1 m. A diagonal edge from 60N to 61N is 190 m off its mercator chord in the middle, east-west edges
    // and meridians, which are straight in mercator too, stay as they are.
    const GeoZone::Ring ring = { { 10, 60 }, { 11, 61 }, { 10, 61 } };
    const QList<QPointF> mercator = GeoZoneShape::toMercator(ring);
    QCOMPARE(mercator.first(), GeoZoneShape::toMercator(ring[0]));
    const qsizetype second = mercator.indexOf(GeoZoneShape::toMercator(ring[1]));
    QVERIFY((second > 10) && (second < 40));
    QCOMPARE(mercator.count(), second + 2);
    for (int i = 1; i < 64; i++) {
        const QPointF lonLat = ring[0] + ((ring[1] - ring[0]) * (i / 64.0));
        const QPointF point = GeoZoneShape::toMercator(lonLat);
        double distance = qInf();
        for (qsizetype j = 0; j < second; j++) {
            distance = (std::min)(distance, GeoZoneGeometry::distanceToSegment(point, mercator[j], mercator[j + 1]));
        }
        // Normalized mercator units are the earth's circumference at the equator
        QVERIFY2((distance * 40075016.686 * std::cos(qDegreesToRadians(lonLat.y()))) <= 1.0, qPrintable(QString::number(i)));
    }

    // Short edges stay as they are
    const GeoZone::Ring small = { { 10, 60 }, { 10.01, 60 }, { 10.01, 60.005 } };
    QCOMPARE(GeoZoneShape::toMercator(small).count(), 3);
}

void GeoZoneGeometryTest::_testProjectionContinuity()
{
    // Paths continue from point to point across the antimeridian, even past 180 degrees from the origin
    const GeoZoneGeometry::LocalProjection projection(QGeoCoordinate(0, 0));
    const double metersPerDegree = projection.toLocal(QGeoCoordinate(0, 1)).x();
    const QList<QPointF> points = projection.toLocal(QList<QGeoCoordinate>{ QGeoCoordinate(0, 90), QGeoCoordinate(0, 170),
                                                                            QGeoCoordinate(0, -170), QGeoCoordinate(0, -100) });
    QCOMPARE(points.count(), 4);
    QVERIFY(qAbs(points[0].x() - (90 * metersPerDegree)) < 1e-3);
    QVERIFY(qAbs(points[2].x() - (190 * metersPerDegree)) < 1e-3);
    QVERIFY(qAbs(points[3].x() - (260 * metersPerDegree)) < 1e-3);
    QCOMPARE(projection.lonLatToLocal(QList<QPointF>{ QPointF(90, 0), QPointF(170, 0), QPointF(-170, 0), QPointF(-100, 0) }), points);
    QVERIFY(qAbs(projection.toGeo(points[3]).longitude() - (-100)) < 1e-9);

    // Single points stay within 180 degrees of the origin, or of the previous point
    QVERIFY(qAbs(projection.toLocal(QGeoCoordinate(0, -100)).x() - (-100 * metersPerDegree)) < 1e-3);
    QCOMPARE(projection.toLocal(QGeoCoordinate(0, -100), points[2]), points[3]);
    QCOMPARE(projection.toLocal(QGeoCoordinate(0, 10), points[3]), projection.toLocal(QGeoCoordinate(0, 10)) + QPointF(360 * metersPerDegree, 0));

    // A ring across the antimeridian projected around its first vertex, as simplification does, keeps its shape
    // although it extends more than 180 degrees east of the vertex
    const QList<QGeoCoordinate> ring = { QGeoCoordinate(-1, 0), QGeoCoordinate(-1, 90), QGeoCoordinate(-1, 170), QGeoCoordinate(-1, -130),
                                         QGeoCoordinate(1, -130), QGeoCoordinate(1, 170), QGeoCoordinate(1, 90), QGeoCoordinate(1, 0) };
    const GeoZoneGeometry::LocalProjection ringProjection(ring.first());
    const QList<QPointF> localRing = ringProjection.toLocal(ring);
    const double ringMetersPerDegree = ringProjection.toLocal(QGeoCoordinate(-1, 1)).x();
    QVERIFY(qAbs(GeoZoneGeometry::signedArea(localRing)) > (2 * 229 * ringMetersPerDegree * ringMetersPerDegree));
    QVERIFY(GeoZoneGeometry::ringContains(localRing, ringProjection.toLocal(QGeoCoordinate(0, 120))));
    QVERIFY(GeoZoneGeometry::ringContains(localRing, ringProjection.toLocal(QGeoCoordinate(0, -150), localRing[3])));
    QVERIFY(!GeoZoneGeometry::ringContains(localRing, ringProjection.toLocal(QGeoCoordinate(0, -100), localRing[3])));
}

void GeoZoneGeometryTest::_testConcurrentQueries()
{
    // Mission checks query zones on worker threads while the GUI thread uses the same zones and shapes
    ZoneOwner owner;
    GeoZone::Data data;
    data.volumes.append(GeoZone::Volume{ false, { GeoZone::toRing(_circleRing(QGeoCoordinate(47, 8), 2000, 400)) } });
    GeoZone *const zone = owner.add(data);
    const GeoZoneShape shape(zone, zone->data().volumes[0].rings);
    const QList<double> tolerances = { 5, 10, 20, 40, 80 };
    const QList<int> zoomLevels = { 8, 10, 12, 14, 16 };

    QList<QFuture<bool>> futures;
    for (int thread = 0; thread < 8; thread++) {
        futures.append(QtConcurrent::run([zone, &shape, &tolerances, &zoomLevels, thread]() {
            bool ok = true;
            for (int i = 0; i < 200; i++) {
                const double tolerance = tolerances[(thread + i) % tolerances.count()];
                ok = ok && !zone->exclusionPolygons(tolerance).isEmpty();
                ok = ok && !shape.mercatorRings(zoomLevels[(thread + i) % zoomLevels.count()]).isEmpty();
                ok = ok && zone->contains(QGeoCoordinate(47, 8)) && zone->active();
            }
            return ok;
        }));
    }
    const QDateTime now = _utc(QDate(2027, 1, 1), QTime(12, 0));
    for (int i = 0; i < 200; i++) {
        (void) zone->updateActive(now.addSecs(i));
    }
    // All workers are done before the first assertion can return, since they use the zone, the shape and the lists
    // of this test
    QList<bool> results;
    for (QFuture<bool> &future : futures) {
        results.append(future.result());
    }
    QCOMPARE(results, QList<bool>(futures.count(), true));
    // Each tolerance is simplified once and returned the same way afterwards
    QCOMPARE(zone->exclusionPolygons(10), zone->exclusionPolygons(10));
}

GEOZONE_TEST(GeoZoneGeometryTest)
