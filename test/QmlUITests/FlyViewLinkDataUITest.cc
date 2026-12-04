#include "FlyViewLinkDataUITest.h"

#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "SettingsManager.h"
#include "TaisyncInfo.h"

UT_REGISTER_TEST(FlyViewLinkDataUITest, TestLabel::Integration)

void FlyViewLinkDataUITest::_testLinkDataBox()
{
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    Fact* const showFact = appSettings->taisyncFlyViewShow();
    Fact* const saveFact = appSettings->taisyncFlyDataSave();
    const QVariant savedShow = showFact->rawValue();
    const QVariant savedSave = saveFact->rawValue();
    const auto restoreSettings = qScopeGuard([=] {
        showFact->setRawValue(savedShow);
        saveFact->setRawValue(savedSave);
        appSettings->setShowExtra(false);
        appSettings->setIsPilot(true);
    });
    showFact->setRawValue(false);
    saveFact->setRawValue(false);

    const QString boxName = QStringLiteral("taisyncLinkData_box");
    const QString hideButtonName = QStringLiteral("taisyncLinkData_hideButton");
    const QString showButtonName = QStringLiteral("taisyncLinkData_showButton");

    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }

    // Disabled in the settings: neither the box nor its button is shown, but the link data is received
    QQuickItem* const box = findItem(_rootItem, boxName);
    QVERIFY2(box, "Link data box not created");
    QVERIFY(verifyVisibility(boxName, false, QStringLiteral("show setting off")));
    QVERIFY(verifyVisibility(showButtonName, false, QStringLiteral("show setting off")));
    TaisyncInfo* const taisyncInfo = box->parentItem()->findChild<TaisyncInfo*>();
    QVERIFY2(taisyncInfo, "TaisyncInfo not created");
    QVERIFY(taisyncInfo->receiveParse(
        QByteArrayLiteral(R"({"rssi1_a":"62","rssi1_g":"60","snr_g":"20","mcs":"5","role":"1",)"
                          R"("freq_list":"2410","noiseFloor_a":"-95","noiseFloor_g":"-90"})")));
    QVERIFY(!appSettings->isPilot());

    showFact->setRawValue(true);
    QVERIFY(verifyVisibility(boxName, true, QStringLiteral("show setting on")));
    QVERIFY(
        verifyText(QStringLiteral("taisyncLinkData_label0"), QStringLiteral("airRSSI1"), QStringLiteral("first key")));
    QVERIFY(
        verifyText(QStringLiteral("taisyncLinkData_label1"), QStringLiteral("-62dBm"), QStringLiteral("first value")));
    QVERIFY(verifyText(QStringLiteral("taisyncLinkData_label27"), QStringLiteral("5"), QStringLiteral("mcs value")));
    QVERIFY2(!findItem(_rootItem, QStringLiteral("taisyncLinkData_label32")), "Noise floor shown without showExtra");

    // The noise floor values follow the 16 link values
    appSettings->setShowExtra(true);
    QVERIFY(taisyncInfo->receiveParse(
        QByteArrayLiteral(R"({"freq_list":"2410","noiseFloor_a":"-95","noiseFloor_g":"-90"})")));
    QVERIFY(
        verifyText(QStringLiteral("taisyncLinkData_label32"), QStringLiteral("[A] 2410"), QStringLiteral("noise key")));
    QVERIFY(
        verifyText(QStringLiteral("taisyncLinkData_label33"), QStringLiteral("-95"), QStringLiteral("noise value")));
    QVERIFY(
        verifyText(QStringLiteral("taisyncLinkData_label35"), QStringLiteral("-90"), QStringLiteral("noise value")));
    appSettings->setShowExtra(false);
    QVERIFY(verifyVisibility(QStringLiteral("taisyncLinkData_label32"), false, QStringLiteral("showExtra off")));

    // Collapse to the button and back
    QVERIFY(clickButton(hideButtonName));
    QVERIFY(verifyVisibility(boxName, false, QStringLiteral("collapsed")));
    QVERIFY(verifyVisibility(showButtonName, true, QStringLiteral("collapsed")));
    QVERIFY(clickButton(showButtonName));
    QVERIFY(verifyVisibility(boxName, true, QStringLiteral("expanded")));
    QVERIFY(verifyVisibility(showButtonName, false, QStringLiteral("expanded")));

    showFact->setRawValue(false);
    QVERIFY(verifyVisibility(boxName, false, QStringLiteral("show setting off again")));
}
