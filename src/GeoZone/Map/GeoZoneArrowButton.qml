/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick

import QGroundControl.Controls
import QGroundControl

/// Button with the small arrow of QGCComboBox after its text: down for a menu or a section it opens, up while the
/// section is open. The arrow is an image, since the font of the application has no triangles and the fonts Android
/// falls back to have no small ones.
QGCButton {
    id: control

    property bool arrowUp: false

    rightPadding: leftPadding + arrow.width + (ScreenTools.defaultFontPixelWidth / 2)

    QGCColoredImage {
        id:                     arrow
        anchors.right:          parent.right
        anchors.rightMargin:    control.leftPadding
        anchors.verticalCenter: parent.verticalCenter
        height:                 ScreenTools.defaultFontPixelWidth
        width:                  height
        source:                 "/qmlimages/arrow-down.png"
        color:                  control.textColor
        rotation:               control.arrowUp ? 180 : 0
    }
}
