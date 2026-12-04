/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "GeoZoneModule.h"
#include "FactMetaData.h"
#include "GeoZone.h"
#include "GeoZoneAlertLevel.h"
#include "GeoZoneAuthorisations.h"
#include "GeoZoneAwareness.h"
#include "GeoZoneBriefingExport.h"
#include "GeoZoneConformance.h"
#include "GeoZoneEnvironment.h"
#include "GeoZoneFenceImporter.h"
#include "GeoZoneFenceTags.h"
#include "GeoZoneFenceUpload.h"
#include "GeoZoneFenceWarning.h"
#include "GeoZoneFlightRecorder.h"
#include "GeoZoneGuidedCheck.h"
#include "GeoZoneManager.h"
#include "GeoZoneMapLayer.h"
#include "GeoZoneMapModel.h"
#include "GeoZoneMissionCheck.h"
#include "GeoZoneMonitor.h"
#include "GeoZoneOperationalIntentExport.h"
#include "GeoZoneOperatorZones.h"
#include "GeoZonePermits.h"
#include "GeoZoneParser.h"
#include "GeoZonePlanning.h"
#include "GeoZonePreflightCheck.h"
#include "GeoZoneProfile.h"
#include "GeoZoneRoutePlanner.h"
#include "GeoZoneSearchModel.h"
#include "GeoZoneSettings.h"
#include "GeoZoneSource.h"
#include "QGCApplication.h"
#include "QGCNetworkHelper.h"
#include "QGCLoggingCategory.h"
#include "TerrainQuery.h"

#include <QtCore/QSortFilterProxyModel>
#include <QtQml/QQmlEngine>

#include <atomic>

namespace GeoZoneModule {

namespace {

constexpr const char *kUri = "QGroundControl.GeoZone";

// The geozone core logs to plain categories, listed here with those of QGroundControl
const QGCLoggingCategory qgcCategoryGeoZoneAuthorisationsLog(QString::fromLatin1(GeoZoneAuthorisationsLog().categoryName()));
const QGCLoggingCategory qgcCategoryGeoZoneParserLog(QString::fromLatin1(GeoZoneParserLog().categoryName()));
const QGCLoggingCategory qgcCategoryGeoZoneSourceLog(QString::fromLatin1(GeoZoneSourceLog().categoryName()));

void installEnvironment()
{
    // Read by checks on worker threads, so the setting is copied when it changes rather than read from them
    static std::atomic<double> qnhHPa = GeoZoneEnvironment::kStandardPressureHPa;
    Fact *const qnhFact = GeoZoneSettings::instance()->qnhHPa();
    qnhHPa = qnhFact->rawValue().toDouble();
    (void) QObject::connect(qnhFact, &Fact::rawValueChanged, qnhFact, [](const QVariant &value) { qnhHPa = value.toDouble(); });

    GeoZoneEnvironment::Hooks hooks;
    hooks.sourceSettings = []() {
        GeoZoneSettings *const settings = GeoZoneSettings::instance();
        GeoZoneEnvironment::SourceSettings sourceSettings;
        sourceSettings.feedRefreshHours = settings->feedRefreshHours()->rawValue().toInt();
        sourceSettings.liveFeedRefreshMinutes = settings->liveFeedRefreshMinutes()->rawValue().toInt();
        sourceSettings.staleDays = settings->staleDays()->rawValue().toInt();
        sourceSettings.outdatedInvalid = settings->outdatedInvalid()->rawValue().toBool();
        return sourceSettings;
    };
    hooks.verticalDistanceUnits = []() { return FactMetaData::appSettingsVerticalDistanceUnitsString(); };
    hooks.metersToVerticalDistanceUnits = [](double meters) { return FactMetaData::metersToAppSettingsVerticalDistanceUnits(meters).toDouble(); };
    hooks.terrainElevation = [](const QGeoCoordinate &coordinate) {
        QList<double> altitudes;
        bool error = false;
        if (!TerrainAtCoordinateQuery::getAltitudesForCoordinates({ coordinate }, altitudes, error) || error || altitudes.isEmpty()) {
            return qQNaN();
        }
        return altitudes.constFirst();
    };
    // The query loads the terrain tiles of the coordinates one after the other, then answers, or fails when one can't
    // be loaded
    hooks.loadTerrain = [](const QList<QGeoCoordinate> &coordinates, QObject *context, const std::function<void(bool loaded)> &done) {
        TerrainAtCoordinateQuery *const query = new TerrainAtCoordinateQuery(true /* autoDelete */, context);
        (void) QObject::connect(query, &TerrainAtCoordinateQuery::terrainDataReceived, context, [done](bool success, const QList<double> &) { done(success); });
        query->requestData(coordinates);
    };
    hooks.qnhHPa = []() { return qnhHPa.load(); };
    hooks.prepareDownload = [](QNetworkReply &reply) { QGCNetworkHelper::ignoreSslErrorsIfNeeded(&reply); };
    GeoZoneEnvironment::setHooks(hooks);
}

template<typename T>
QObject *singleton(T *instance)
{
    QQmlEngine::setObjectOwnership(instance, QQmlEngine::CppOwnership);
    return instance;
}

} // namespace

void registerQmlTypes()
{
    installEnvironment();

    (void) qmlRegisterUncreatableMetaObject(GeoZone::staticMetaObject, kUri, 1, 0, "GeoZone", "Enums only");
    (void) qmlRegisterUncreatableMetaObject(GeoZoneAlertLevel::staticMetaObject, kUri, 1, 0, "GeoZoneAlertLevel", "Enums only");
    (void) qmlRegisterSingletonType<GeoZoneManager>(kUri, 1, 0, "GeoZoneManager", [](QQmlEngine*, QJSEngine*) { return singleton(GeoZoneManager::instance()); });
    (void) qmlRegisterSingletonType<GeoZoneMonitor>(kUri, 1, 0, "GeoZoneMonitor", [](QQmlEngine*, QJSEngine*) { return singleton(GeoZoneMonitor::instance()); });
    (void) qmlRegisterSingletonType<GeoZoneConformance>(kUri, 1, 0, "GeoZoneConformance", [](QQmlEngine*, QJSEngine*) { return singleton(GeoZoneConformance::instance()); });
    (void) qmlRegisterSingletonType<GeoZoneFenceTags>(kUri, 1, 0, "GeoZoneFenceTags", [](QQmlEngine*, QJSEngine*) -> QObject* { return new GeoZoneFenceTags(); });
    (void) qmlRegisterUncreatableType<GeoZoneFenceTag>(kUri, 1, 0, "GeoZoneFenceTag", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneFenceUpload>(kUri, 1, 0, "GeoZoneFenceUpload", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneFenceChoiceModel>(kUri, 1, 0, "GeoZoneFenceChoiceModel", "Reference only");
    (void) qmlRegisterType<QSortFilterProxyModel>(kUri, 1, 0, "GeoZoneSortFilterModel");
    (void) qmlRegisterUncreatableType<GeoZoneGuidedCheck>(kUri, 1, 0, "GeoZoneGuidedCheck", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneAwareness>(kUri, 1, 0, "GeoZoneAwareness", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZonePermits>(kUri, 1, 0, "GeoZonePermits", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneVehicleMonitor>(kUri, 1, 0, "GeoZoneVehicleMonitor", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneFenceWarning>(kUri, 1, 0, "GeoZoneFenceWarning", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneAuthorisations>(kUri, 1, 0, "GeoZoneAuthorisations", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneOperatorZones>(kUri, 1, 0, "GeoZoneOperatorZones", "Reference only");
    (void) qmlRegisterUncreatableType<GeoZoneSettings>(kUri, 1, 0, "GeoZoneSettings", "Reference only");
    (void) qmlRegisterType<GeoZoneMapModel>(kUri, 1, 0, "GeoZoneMapModel");
    (void) qmlRegisterType<GeoZoneSearchModel>(kUri, 1, 0, "GeoZoneSearchModel");
    (void) qmlRegisterType<GeoZoneMapLayer>(kUri, 1, 0, "GeoZoneMapLayer");
    (void) qmlRegisterType<GeoZoneMissionCheck>(kUri, 1, 0, "GeoZoneMissionCheck");
    (void) qmlRegisterType<GeoZoneBriefingExport>(kUri, 1, 0, "GeoZoneBriefingExport");
    (void) qmlRegisterType<GeoZoneOperationalIntentExport>(kUri, 1, 0, "GeoZoneOperationalIntentExport");
    (void) qmlRegisterType<GeoZoneFenceImporter>(kUri, 1, 0, "GeoZoneFenceImporter");
    (void) qmlRegisterType<GeoZoneProfile>(kUri, 1, 0, "GeoZoneProfile");
    (void) qmlRegisterType<GeoZoneRoutePlanner>(kUri, 1, 0, "GeoZoneRoutePlanner");
    (void) qmlRegisterType<GeoZonePreflightCheck>(kUri, 1, 0, "GeoZonePreflightCheck");
}

void init()
{
    GeoZoneManager *const manager = GeoZoneManager::instance();
    QGCApplication *const app = qgcApp();
    (void) QObject::connect(manager, &GeoZoneManager::loadFailed, app, [app](const QString &, const QString &message) { app->showAppMessage(message); });
    (void) QObject::connect(manager, &GeoZoneManager::storageFailed, app, [app](const QString &message) { app->showAppMessage(message, QCoreApplication::translate("GeoZoneModule", "Geozones")); });
    (void) QObject::connect(manager, &GeoZoneManager::fileOperationFinished, app, [app](bool, const QString &message) { app->showAppMessage(message, QCoreApplication::translate("GeoZoneModule", "Geozones")); });
    (void) QObject::connect(manager->planning(), &GeoZonePlanning::planNotice, app, [app](const QString &message) { app->showAppMessage(message, QCoreApplication::translate("GeoZoneModule", "Geozones")); });
    // Known before the stored feeds are checked at startup
    manager->watchNetwork();
    manager->init();
    (void) GeoZoneMonitor::instance();
    (void) QObject::connect(GeoZoneFlightRecorder::instance(), &GeoZoneFlightRecorder::recordFailed, app, [app](const QString &message) {
        app->showAppMessage(message, QCoreApplication::translate("GeoZoneModule", "Geozones"));
    });
    (void) GeoZoneConformance::instance();
}

} // namespace GeoZoneModule
