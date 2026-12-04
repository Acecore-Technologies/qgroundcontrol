/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtLocation
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoZone

/// Map visuals for the ED-269 / ED-318 geozones loaded by GeoZoneManager
Item {
    id: _root

    property var    map
    property bool   showZones:          true    ///< False hides the zones on this map, like the small picture in picture map
    property real   labelMinZoomLevel:  12      ///< Zone labels are only shown from this zoom level up
    property var    highlightedZones:   []      ///< Zones drawn with a white border, which the map filters don't hide
    property var    keptZones:          []      ///< Zones the map filters don't hide, like those the flight alerts report
    property var    missionController:  null    ///< The altitude filter shows the zones near the altitudes of its mission
    property bool   vehicleAltitudes:   false   ///< The altitude filter shows the zones near the altitude of the active vehicle
    property bool   fitToAddedSources:  false   ///< Moves the map to the zones of files and feeds the user adds when they are out of view or too small to see
    property bool   showPrediction:     false   ///< Shows where the active vehicle enters a zone at its velocity, see GeoZoneMonitor
    property real   filterHintBottomMargin: ScreenTools.defaultFontPixelHeight  ///< Of the hint about zones hidden by the map filters

    readonly property int hiddenZoneCount:      _mapModel.hiddenZoneCount   ///< Smallest zones in view left out to limit the number of map items
    readonly property int filteredZoneCount:    _mapModel.filteredZoneCount ///< Zones in view hidden by the map filters, see GeoZoneLegend

    readonly property var   _geoZoneManager:    GeoZoneManager
    readonly property bool  _showZones:         showZones && map.visible // Items are not kept for maps in hidden views
    readonly property bool  _showLabels:        _showZones && map.zoomLevel >= labelMinZoomLevel

    function _showZoneInfo(zone, zones) {
        geoZoneInfoDialogComponent.createObject(mainWindow, { geoZone: zone, zones: zones ? zones : [] }).open()
    }

    /// @return Zones shown at the coordinate, see GeoZoneMapModel::zonesAt
    function zonesAt(coordinate) {
        return _showZones ? _mapModel.zonesAt(coordinate) : []
    }

    /// Shows the details of a zone, with the choice of the others of zones, like those at a clicked location
    function showZone(zone, zones) {
        _showZoneInfo(zone, zones)
    }

    /// Shows the details of the shown zones at the coordinate, with a choice where several overlap
    /// @return true if there are zones at the coordinate
    function showZonesAt(coordinate) {
        const zones = zonesAt(coordinate)
        if (zones.length === 0) {
            return false
        }
        _showZoneInfo(zones[0], zones)
        return true
    }

    Component {
        id: geoZoneInfoDialogComponent

        GeoZoneInfoDialog { }
    }

    property var _boxToFit: null

    function _fitAddedSource() {
        if (!_boxToFit || !map.visible) {
            return
        }
        const box = _boxToFit
        _boxToFit = null
        const view = map.visibleRegion.boundingGeoRectangle()
        // Also when the zones would only be a few pixels wide
        const tooSmall = (box.width * 20 < view.width) && (box.height * 20 < view.height)
        if (box.isValid && (!view.intersects(box) || tooSmall)) {
            map.fitViewportToGeoShape(box, ScreenTools.defaultFontPixelHeight)
        }
    }

    Connections {
        target:     _root._geoZoneManager
        enabled:    _root.fitToAddedSources
        function onSourceAdded(source) {
            // Files added together are shown together when the map is shown again
            _root._boxToFit = _root._boxToFit && _root._boxToFit.isValid ? _root._boxToFit.united(source.boundingBox) : source.boundingBox
            _root._fitAddedSource()
        }
    }

    // Zones picked in a search are shown on the visible map. A map which shows no zones, like the small picture in
    // picture map, is left as it is and still opens the details, so that the pick is never lost.
    Connections {
        target:     _root._geoZoneManager
        enabled:    _root.map.visible
        function onShowZoneRequested(zone) {
            const box = zone.boundingBox
            if (_root.showZones) {
                if (box.isValid) {
                    // At least about a kilometer across, so small zones are shown with their surroundings
                    const minimumSize = 0.01
                    const fitBox = QtPositioning.rectangle(box.center, Math.max(box.width, minimumSize), Math.max(box.height, minimumSize))
                    _root.map.fitViewportToGeoShape(fitBox, ScreenTools.defaultFontPixelHeight * 4)
                }
            }
            _root._showZoneInfo(zone)
        }
    }

    // Sources can be added while the map's view is hidden
    Connections {
        target:     _root.map
        enabled:    _root._boxToFit !== null
        function onVisibleChanged() { _root._fitAddedSource() }
    }

    // Only shapes in or near the view are created, see GeoZoneMapModel
    GeoZoneMapModel {
        id:                 _mapModel
        highlightedZones:   _root.highlightedZones
        keptZones:          _root.keptZones
        missionController:  _root.missionController
        vehicleAltitudes:   _root.vehicleAltitudes
        // Estimated extents of the labels, which don't overlap
        labelCharWidth:     ScreenTools.smallFontPixelWidth
        labelHeight:        ScreenTools.defaultFontPixelHeight * 1.2
    }

    function _updateView() {
        _mapModel.setView(_showZones ? map.visibleRegion.boundingGeoRectangle() : QtPositioning.rectangle(), map.zoomLevel, _showLabels)
        // The geozone services download the area shown, see GeoZoneManager::setMapView
        if (showZones && map.visible) {
            _geoZoneManager.setMapView(map.visibleRegion.boundingGeoRectangle())
        }
    }

    // Throttled so the zones follow a pan or zoom without updating on every frame
    Timer {
        id:             viewUpdateTimer
        interval:       250
        onTriggered:    _root._updateView()
    }

    function _scheduleViewUpdate() {
        if (!viewUpdateTimer.running) {
            viewUpdateTimer.start()
        }
    }

    on_ShowZonesChanged:    _updateView()
    on_ShowLabelsChanged:   _scheduleViewUpdate()

    Connections {
        target:                             _root.map
        function onVisibleRegionChanged()   { _root._scheduleViewUpdate() }
    }

    readonly property bool _predictionShown: showPrediction && map.visible && (GeoZoneMonitor.activeVehicle?.predictedEntryTime ?? -1) >= 0
    // The level of the entry, like the alerts
    readonly property color _predictionColor: _predictionShown ? GeoZoneStyle.levelColor(GeoZoneMonitor.predictionLevel, GeoZoneStyle.restrictionColor(GeoZoneMonitor.activeVehicle?.predictedEntryZone?.restriction)) : "transparent"

    Component.onCompleted: {
        _scheduleViewUpdate()
        map.addMapItem(_alertPositionItem)
        map.addMapItem(_predictedPathItem)
        map.addMapItem(_predictedEntryItem)
    }

    // Path of the active vehicle to the zone it enters at its velocity
    MapPolyline {
        id:             _predictedPathItem
        path:           _root._predictionShown ? GeoZoneMonitor.activeVehicle?.predictedPath ?? [] : []
        line.width:     ScreenTools.defaultFontPixelHeight / 5
        line.color:     _root._predictionColor
        visible:        _root._predictionShown
        z:              QGroundControl.zOrderMapItems
    }

    // Entry point with the seconds left
    MapQuickItem {
        id:             _predictedEntryItem
        coordinate:     GeoZoneMonitor.activeVehicle?.predictedEntry ?? QtPositioning.coordinate()
        visible:        _root._predictionShown
        anchorPoint.x:  entryDot.width / 2
        anchorPoint.y:  entryDot.height / 2
        z:              QGroundControl.zOrderMapItems + 1

        sourceItem: Item {
            width:  entryDot.width + entryLabel.width
            height: entryDot.height

            Rectangle {
                id:             entryDot
                width:          ScreenTools.defaultFontPixelHeight
                height:         width
                radius:         width / 2
                color:          Qt.rgba(0, 0, 0, 0.5)
                border.color:   _root._predictionColor
                border.width:   ScreenTools.defaultFontPixelHeight / 5
            }

            Rectangle {
                anchors.left:           entryDot.right
                anchors.leftMargin:     ScreenTools.defaultFontPixelWidth / 2
                anchors.verticalCenter: entryDot.verticalCenter
                width:                  entryLabel.contentWidth + ScreenTools.defaultFontPixelWidth
                height:                 entryLabel.contentHeight + ScreenTools.defaultFontPixelHeight / 4
                radius:                 height / 4
                color:                  Qt.rgba(0, 0, 0, 0.6)
                border.color:           _root._predictionColor

                QGCLabel {
                    id:                 entryLabel
                    anchors.centerIn:   parent
                    color:              "white"
                    font.pointSize:     ScreenTools.smallFontPointSize
                    textFormat:         Text.PlainText
                    text:               _root._predictionShown ?
                                            qsTr("%1 in %2 s").arg(GeoZoneMonitor.activeVehicle?.predictedEntryZone?.displayName).arg(GeoZoneMonitor.activeVehicle?.predictedEntryTime) : ""
                }
            }
        }
    }

    // Vehicle position of the alert shown from the alert history, click to hide it
    MapQuickItem {
        id:             _alertPositionItem
        coordinate:     GeoZoneMonitor.alertHistory.shownPosition
        visible:        _root.showZones && coordinate.isValid
        anchorPoint.x:  sourceItem.width / 2
        anchorPoint.y:  sourceItem.height / 2
        z:              QGroundControl.zOrderMapItems + 1

        sourceItem: Rectangle {
            width:          ScreenTools.defaultFontPixelHeight * 1.6
            height:         width
            radius:         width / 2
            color:          Qt.rgba(0, 0, 0, 0.4)
            border.color:   GeoZoneStyle.highlightColor
            border.width:   ScreenTools.defaultFontPixelHeight / 6

            Rectangle {
                anchors.centerIn:   parent
                width:              parent.width / 3
                height:             width
                radius:             width / 2
                color:              GeoZoneStyle.highlightColor
            }

            QGCMouseArea {
                anchors.fill:   parent
                onClicked:      GeoZoneMonitor.alertHistory.clearShownPosition()
            }
        }
    }

    // All shapes are drawn by one item over the map, below the other map items
    GeoZoneMapLayer {
        parent:             _root.map
        anchors.fill:       parent
        map:                _root.map
        model:              _mapModel
        visible:            _root._showZones
        z:                  QGroundControl.zOrderMapItems - 3
        restrictionColors:  [ GeoZone.Prohibited, GeoZone.ReqAuthorisation, GeoZone.Conditional, GeoZone.NoRestriction, GeoZone.USpace, GeoZone.Unknown ]
                                .map(restriction => GeoZoneStyle.restrictionColor(restriction))
        highlightColor:     GeoZoneStyle.highlightColor
        activeFillAlpha:    GeoZoneStyle.activeFillAlpha
        inactiveFillAlpha:  GeoZoneStyle.inactiveFillAlpha
        outlinesOnly:       _root._geoZoneManager.display.outlinesOnly
    }

    // Zones in view hidden by the map filters, which can be forgotten, with a reset
    Rectangle {
        parent:                     _root.map
        anchors.horizontalCenter:   parent.horizontalCenter
        anchors.bottom:             parent.bottom
        anchors.bottomMargin:       _root.filterHintBottomMargin
        width:                      filterHintRow.implicitWidth + ScreenTools.defaultFontPixelWidth
        height:                     filterHintRow.implicitHeight + ScreenTools.defaultFontPixelHeight / 4
        radius:                     ScreenTools.defaultFontPixelHeight / 4
        color:                      Qt.rgba(0, 0, 0, 0.6)
        visible:                    _root._showZones && _root.filteredZoneCount > 0
        z:                          QGroundControl.zOrderWidgets

        // Clicks on the hint don't reach the map
        QGCMouseArea {
            anchors.fill: parent
        }

        RowLayout {
            id:                 filterHintRow
            anchors.centerIn:   parent
            spacing:            ScreenTools.defaultFontPixelWidth

            QGCLabel {
                text:           qsTr("%n zone(s) in view hidden by map filters", "", _root.filteredZoneCount)
                color:          "white"
                font.pointSize: ScreenTools.smallFontPointSize
            }

            QGCButton {
                text:       qsTr("Reset Filters")
                onClicked:  _root._geoZoneManager.display.resetFilters()
            }
        }
    }

    // Clickable zone labels which show the zone details. The model has a row per zone, so that panning the map only
    // makes the labels of the zones coming into view.
    Instantiator {
        model: _mapModel.labels

        delegate: MapQuickItem {
            id:             labelItem
            coordinate:     zone.center
            anchorPoint.x:  sourceItem.width / 2
            anchorPoint.y:  sourceItem.height / 2
            z:              QGroundControl.zOrderMapItems - 1

            required property var zone  ///< GeoZoneInfo

            sourceItem: Rectangle {
                width:          labelRow.implicitWidth + ScreenTools.defaultFontPixelWidth
                height:         labelRow.implicitHeight + ScreenTools.defaultFontPixelHeight / 4
                radius:         height / 4
                color:          Qt.rgba(0, 0, 0, 0.6)
                border.color:   GeoZoneStyle.restrictionColor(labelItem.zone.restriction)

                Accessible.role:    Accessible.Button
                Accessible.name:    labelItem.zone.displayName + ", " + labelItem.zone.restrictionText

                // The restriction letter, so that the color isn't its only cue
                Row {
                    id:                 labelRow
                    anchors.centerIn:   parent
                    spacing:            ScreenTools.defaultFontPixelWidth / 2

                    GeoZoneBadge {
                        anchors.verticalCenter: parent.verticalCenter
                        text:                   GeoZoneStyle.restrictionLetter(labelItem.zone.restriction)
                        color:                  GeoZoneStyle.restrictionColor(labelItem.zone.restriction)
                        textColor:              GeoZoneStyle.restrictionTextColor(labelItem.zone.restriction)
                    }

                    QGCLabel {
                        anchors.verticalCenter: parent.verticalCenter
                        text:                   labelItem.zone.displayName
                        textFormat:             Text.PlainText
                        color:                  "white"
                        font.pointSize:         ScreenTools.smallFontPointSize
                    }
                }

                QGCMouseArea {
                    anchors.fill:   parent
                    onClicked:      _root._showZoneInfo(labelItem.zone)
                }
            }
        }

        onObjectAdded:      (index, object) => _root.map.addMapItem(object)
        onObjectRemoved:    (index, object) => _root.map.removeMapItem(object)
    }
}
