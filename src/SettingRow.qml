/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls

Item {
    id: row

    property string title
    property string value
    property bool enabled: true
    signal clicked()

    width: parent ? parent.width : Dims.w(76)
    height: Math.max(Dims.h(15), column.implicitHeight + Dims.h(4))
    opacity: enabled ? 1 : 0.5

    Rectangle {
        anchors.fill: parent
        anchors.margins: Dims.h(0.8)
        radius: Dims.l(3)
        color: area.pressed ? "#33FFFFFF" : "#18FFFFFF"
    }
    Column {
        id: column
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Dims.w(3)
        Label {
            width: parent.width
            text: row.title
            font.pixelSize: Dims.l(5)
            wrapMode: Text.WordWrap
        }
        Label {
            width: parent.width
            text: row.value
            visible: text.length > 0
            font.pixelSize: Dims.l(3.8)
            color: "#BBFFFFFF"
            wrapMode: Text.WordWrap
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        enabled: row.enabled
        onClicked: row.clicked()
    }
}
