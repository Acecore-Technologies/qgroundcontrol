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
        // The combo boxes write to subEditConfig as they change
    }

    QGCLabel { text: qsTr("Device") }
    QGCComboBox {
        id:                     devFileCombo
        Layout.preferredWidth:  _secondColumnWidth
        model:                  [ "DataLink1", "DataLink2" ]

        // Device nodes of the UARTs which the data link radios of the ground station are wired to
        readonly property var devFiles: [ "/dev/ttyHS1", "/dev/ttyHS5" ]

        onActivated: (index) => {
            if (index !== -1) {
                subEditConfig.devFile = devFiles[index]
            }
        }

        Component.onCompleted: {
            var index = Math.max(devFiles.indexOf(subEditConfig.devFile), 0)
            currentIndex = index
            subEditConfig.devFile = devFiles[index]
        }
    }

    QGCLabel { text: qsTr("Baud Rate") }
    QGCComboBox {
        id:                     baudCombo
        Layout.preferredWidth:  _secondColumnWidth
        model:                  [ "9600", "57600", "115200", "230400" ]

        readonly property int _defaultIndex: 2

        onActivated: (index) => {
            if (index !== -1) {
                subEditConfig.baudRate = model[index]
            }
        }

        Component.onCompleted: {
            var index = model.indexOf(subEditConfig.baudRate)
            if (index === -1) {
                index = _defaultIndex
                subEditConfig.baudRate = model[index]
            }
            currentIndex = index
        }
    }
}
