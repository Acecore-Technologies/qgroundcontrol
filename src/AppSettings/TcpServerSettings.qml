import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

GridLayout {
    columns:        2
    rowSpacing:     _rowSpacing
    columnSpacing:  _colSpacing

    function saveSettings() {
        subEditConfig.port = parseInt(portField.text)
    }

    QGCLabel { text: qsTr("Listen Port") }
    QGCTextField {
        id:                     portField
        Layout.preferredWidth:  _secondColumnWidth
        text:                   subEditConfig ? subEditConfig.port.toString() : ""
        inputMethodHints:       Qt.ImhFormattedNumbersOnly
        placeholderText:        qsTr("5760")

        validator: IntValidator {
            bottom: 1
            top: 65535
        }
    }
}
