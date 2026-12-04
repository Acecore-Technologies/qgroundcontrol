/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/
import QtQuick
import QtQuick.Layouts

import QGroundControl.Controls
import QGroundControl.GeoZone
import QGroundControl

/// Why geozones keep the active vehicle from being ready to fly: it is on the ground, disarmed, inside a restricted
/// zone, and the pilot hasn't confirmed the permission to fly there, see GeoZoneVehicleMonitor::notReadyWarning.
/// MainStatusIndicator.qml shows "Not Ready" while notReadyText isn't empty, like for the pre-arm checks of the vehicle,
/// and places the group in its page, which tells the reason and how to confirm the permission. QGroundControl doesn't
/// keep the vehicle from arming.
SettingsGroupLayout {
    heading:    qsTr("Geozones")
    visible:    notReadyText !== ""

    /// Empty when geozones don't keep the active vehicle from being ready
    readonly property string notReadyText: GeoZoneMonitor.monitoring ? (GeoZoneMonitor.activeVehicle?.notReadyWarning ?? "") : ""

    QGCLabel {
        Layout.fillWidth:       true
        Layout.preferredWidth:  ScreenTools.defaultFontPixelWidth * 50
        wrapMode:               Text.WordWrap
        textFormat:             Text.PlainText
        text:                   notReadyText
    }

    QGCLabel {
        Layout.fillWidth:       true
        Layout.preferredWidth:  ScreenTools.defaultFontPixelWidth * 50
        wrapMode:               Text.WordWrap
        font.pointSize:         ScreenTools.smallFontPointSize
        text:                   qsTr("Confirm your permission to fly here in the geozone alert, in the details of the zone (click it on the map) or in the pre-flight checklist.")
    }
}
