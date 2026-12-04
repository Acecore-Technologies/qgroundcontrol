import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Link data of the Taisync radio in the remote controller, shown in a box which can be dragged around the
/// Fly View and collapsed to a button. The link data is received whether or not the box is shown: it also
/// provides the RC RSSI and the pilot/observer role.
Item {
    id: root

    property bool _showEnabled: QGroundControl.settingsManager.appSettings.taisyncFlyViewShow.rawValue
    property bool _expanded:    true
    // The box is shown once it has been centered, so that it does not visibly jump there
    property bool _positioned:  false
    property real _buttonSize:  ScreenTools.defaultFontPixelHeight * 2.5
    property real _radius:      ScreenTools.defaultFontPixelWidth / 2
    // Readable on top of both the map and the video, whatever the palette
    property color _backgroundColor:    Qt.rgba(1, 1, 1, 100 / 255)
    property color _foregroundColor:    "black"

    TaisyncInfo {
        id: taisyncInfo
    }

    Rectangle {
        id:             linkDataBox
        objectName:     "taisyncLinkData_box"
        width:          valueGrid.implicitWidth + hideButton.width * 2
        height:         valueGrid.implicitHeight + ScreenTools.defaultFontPixelWidth * 2
        radius:         root._radius
        color:          root._backgroundColor
        border.width:   1
        border.color:   root._foregroundColor
        clip:           true
        visible:        root._showEnabled && root._expanded && root._positioned

        // Once dragged the box stays where the user put it
        property bool _dragged: false

        function _center() {
            x = (root.width - width) / 2
            y = (root.height - height) / 2
        }

        onWidthChanged:     if (!_dragged) _center()
        onHeightChanged:    if (!_dragged) _center()

        Component.onCompleted: {
            Qt.callLater(function() {
                linkDataBox._center()
                root._positioned = true
            })
        }

        MouseArea {
            anchors.fill:   parent
            drag.target:    linkDataBox

            property real _lastPressTime:   0
            property int  _quickPressCount: 0

            // Pressing the box 8 times in a row, at most half a second apart, shows or hides the noise floor values
            onPressed: {
                linkDataBox._dragged = true

                const now = Date.now()
                _quickPressCount = (now - _lastPressTime <= 500) ? _quickPressCount + 1 : 1
                _lastPressTime = now
                if (_quickPressCount >= 8) {
                    QGroundControl.settingsManager.appSettings.showExtra = !QGroundControl.settingsManager.appSettings.showExtra
                    _quickPressCount = 0
                }
            }
        }

        GridLayout {
            id:                 valueGrid
            anchors.centerIn:   parent
            columns:            4
            columnSpacing:      ScreenTools.defaultFontPixelWidth * 3
            rowSpacing:         ScreenTools.defaultFontPixelWidth

            property var _linkValues: [
                { "key": qsTr("airRSSI1"),  "value": "-" + taisyncInfo.airRSSI0 + "dBm" },
                { "key": qsTr("gndRSSI1"),  "value": "-" + taisyncInfo.gndRSSI0 + "dBm" },
                { "key": qsTr("airRSSI2"),  "value": "-" + taisyncInfo.airRSSI1 + "dBm" },
                { "key": qsTr("gndRSSI2"),  "value": "-" + taisyncInfo.gndRSSI1 + "dBm" },
                { "key": qsTr("airSNR"),    "value": taisyncInfo.airSNR + "dB" },
                { "key": qsTr("gndSNR"),    "value": taisyncInfo.gndSNR + "dB" },
                { "key": qsTr("airPass"),   "value": taisyncInfo.airLDPCPass },
                { "key": qsTr("gndPass"),   "value": taisyncInfo.gndLDPCPass },
                { "key": qsTr("airFailed"), "value": taisyncInfo.airLDPCFailed },
                { "key": qsTr("gndFailed"), "value": taisyncInfo.gndLDPCFailed },
                { "key": qsTr("airAnt"),    "value": taisyncInfo.ant },
                { "key": qsTr("gndAnt"),    "value": taisyncInfo.antGnd },
                { "key": qsTr("freq"),      "value": taisyncInfo.currFreq },
                { "key": qsTr("mcs"),       "value": taisyncInfo.mcs },
                { "key": qsTr("range"),     "value": taisyncInfo.range + "m" },
                { "key": qsTr("rate"),      "value": taisyncInfo.dataRate + "kbps" }
            ]
            // Noise floor per frequency, air side [A] and ground side [G]
            property var _noiseValues: QGroundControl.settingsManager.appSettings.showExtra
                                            ? _noiseModel(taisyncInfo.noiseTitles, taisyncInfo.noiseValuesA, taisyncInfo.noiseValuesG)
                                            : []
            property var _values: _linkValues.concat(_noiseValues)

            function _noiseModel(titles, valuesA, valuesG) {
                let model = []
                const count = Math.max(valuesA.length, valuesG.length)
                for (let i = 0; i < count; i++) {
                    const title = i < titles.length ? titles[i] : `${i + 1}`
                    if (i < valuesA.length) {
                        model.push({ "key": `[A] ${title}`, "value": valuesA[i] })
                    }
                    if (i < valuesG.length) {
                        model.push({ "key": `[G] ${title}`, "value": valuesG[i] })
                    }
                }
                return model
            }

            // One label for each key and each value. The model is a count so that the labels are not recreated
            // whenever a value changes.
            Repeater {
                model: valueGrid._values.length * 2

                QGCLabel {
                    objectName:             "taisyncLinkData_label" + index
                    Layout.alignment:       Qt.AlignVCenter | Qt.AlignLeft
                    Layout.fillWidth:       true
                    Layout.preferredWidth:  _maxWidth
                    text:                   _entry ? (index % 2 === 0 ? _entry.key : _entry.value) : ""
                    color:                  root._foregroundColor

                    required property int index

                    property var  _entry:       valueGrid._values[Math.floor(index / 2)]
                    // The columns only grow, otherwise the box would change size with every value
                    property real _maxWidth:    0

                    onImplicitWidthChanged: _maxWidth = Math.max(_maxWidth, implicitWidth)
                }
            }
        }

        Item {
            id:             hideButton
            objectName:     "taisyncLinkData_hideButton"
            anchors.top:    parent.top
            anchors.right:  parent.right
            width:          root._buttonSize
            height:         width

            Image {
                anchors.top:        parent.top
                anchors.right:      parent.right
                anchors.margins:    linkDataBox.border.width
                width:              Math.round(parent.width * 0.8)
                height:             width
                fillMode:           Image.PreserveAspectFit
                source:             "/res/hide.png"
            }

            MouseArea {
                anchors.fill:   parent
                onClicked:      root._expanded = false
            }
        }
    }

    Rectangle {
        id:             showButton
        objectName:     "taisyncLinkData_showButton"
        x:              (root.width - width) / 2
        y:              (root.height - height) / 2
        width:          root._buttonSize
        height:         width
        radius:         root._radius
        color:          root._backgroundColor
        border.width:   1
        border.color:   root._foregroundColor
        visible:        root._showEnabled && !root._expanded && root._positioned

        Image {
            anchors.centerIn:   parent
            width:              Math.round(parent.width * 0.8)
            height:             width
            fillMode:           Image.PreserveAspectFit
            source:             "/res/view.png"
        }

        MouseArea {
            anchors.fill:   parent
            drag.target:    showButton
            onClicked:      root._expanded = true
        }
    }
}
