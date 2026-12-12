/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls

// A circular icon button with an optional caption under it.
Item {
    id: root

    property alias iconName: icon.name
    property string caption: ""
    property color fill: "#33FFFFFF"
    property real diameter: Dims.l(14)
    signal clicked()

    width: Math.max(diameter, label.implicitWidth)
    height: diameter + (caption.length ? label.implicitHeight + Dims.h(1) : 0)

    Rectangle {
        id: circle
        width: root.diameter
        height: width
        radius: width / 2
        anchors.horizontalCenter: parent.horizontalCenter
        color: area.pressed ? Qt.lighter(root.fill, 1.6) : root.fill

        Icon {
            id: icon
            anchors.centerIn: parent
            width: parent.width * 0.6
            height: width
        }
    }
    Label {
        id: label
        anchors.top: circle.bottom
        anchors.topMargin: Dims.h(1)
        anchors.horizontalCenter: parent.horizontalCenter
        text: root.caption
        visible: text.length > 0
        font.pixelSize: Dims.l(3.8)
        color: "#DDFFFFFF"
    }
    MouseArea {
        id: area
        anchors.fill: parent
        onClicked: root.clicked()
    }
}
