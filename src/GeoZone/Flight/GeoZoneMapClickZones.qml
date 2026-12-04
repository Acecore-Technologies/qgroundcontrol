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
import QGroundControl

/// The geozones at the clicked location, first in the panel FlyViewMap.qml opens at map clicks: a button for each of
/// the first ones, by name, which opens its details with the choice of the others, like a click on the map does where
/// the panel doesn't open
ColumnLayout {
    id:                 control
    Layout.fillWidth:   true
    spacing:            ScreenTools.defaultFontPixelWidth / 2
    visible:            _zones.length > 0

    required property var mapLayer      ///< GeoZoneFlyMapLayer
    required property var coordinate    ///< Clicked location
    required property var dropPanel     ///< Panel with the buttons, closed when one is clicked

    readonly property int maxNamedZones:    3   ///< Zones with a button of their own, the most restrictive ones
    readonly property int maxNameLength:    32  ///< Characters of a zone name on its button

    readonly property var _zones: mapLayer.zonesAt(coordinate)

    function _show(zone) {
        dropPanel.close()
        mapLayer.showZone(zone, _zones)
    }

    Repeater {
        model: control._zones.slice(0, control.maxNamedZones)

        QGCButton {
            Layout.fillWidth:   true
            text:               qsTr("Geozone: %1").arg(_name.length > control.maxNameLength ? _name.substring(0, control.maxNameLength - 1) + "\u2026" : _name)
            onClicked:          control._show(modelData)

            required property var modelData

            readonly property string _name: modelData.displayName
        }
    }

    QGCButton {
        Layout.fillWidth:   true
        text:               qsTr("All %1 geozones here").arg(control._zones.length)
        visible:            control._zones.length > control.maxNamedZones
        onClicked:          control._show(control._zones[0])
    }
}
