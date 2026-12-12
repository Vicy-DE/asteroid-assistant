/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

// Hold to talk: press starts recording, release sends, sliding off cancels.
Item {
    id: root

    property real diameter: Dims.l(32)
    property bool append: false
    readonly property bool recording: Assistant.state === "arming" || Assistant.state === "recording"
    signal tapped()
    signal pressedDown()

    width: diameter
    height: diameter

    Rectangle {
        anchors.centerIn: parent
        width: root.diameter * (1.0 + (root.recording ? Assistant.level * 0.35 : 0))
        height: width
        radius: width / 2
        color: "#334FC3F7"
        visible: root.recording
        Behavior on width { NumberAnimation { duration: 70 } }
    }
    Rectangle {
        id: disc
        anchors.centerIn: parent
        width: root.diameter
        height: width
        radius: width / 2
        color: root.recording ? "#E53935" : (area.pressed ? "#1E88E5" : "#1565C0")
        Icon {
            anchors.centerIn: parent
            width: parent.width * 0.55
            height: width
            name: "ios-mic"
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        property double pressedAt: 0
        onPressed: {
            pressedAt = Date.now()
            root.pressedDown()
            if (root.append)
                Assistant.appendRecording()
            else
                Assistant.startRecording()
        }
        onReleased: {
            if (Date.now() - pressedAt < 350) {
                Assistant.cancelRecording()
                root.tapped()
            } else if (containsMouse) {
                Assistant.stopRecording()
            } else {
                Assistant.cancelRecording()
            }
        }
        onCanceled: Assistant.cancelRecording()
    }
}
