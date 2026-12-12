/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

// Shown once after the first sign-in with ChatGPT plan usage enabled.
Rectangle {
    color: "#F0000000"

    MouseArea {
        anchors.fill: parent
    }
    Column {
        anchors.centerIn: parent
        width: Dims.w(72)
        spacing: Dims.h(3)
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            font.pixelSize: Dims.l(6.4)
            font.bold: true
            text: qsTr("You're using your ChatGPT plan")
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            font.pixelSize: Dims.l(4.2)
            text: qsTr("Questions you ask in Ask now use your ChatGPT plan. Manage usage in ChatGPT settings: chatgpt.com/settings/usage")
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Dims.w(40)
            height: Dims.h(13)
            radius: height / 2
            color: gotIt.pressed ? "#DDDDDD" : "#FFFFFF"
            Label {
                anchors.centerIn: parent
                text: qsTr("Got it")
                color: "#000000"
                font.pixelSize: Dims.l(5)
            }
            MouseArea {
                id: gotIt
                anchors.fill: parent
                onClicked: Assistant.acknowledgeChatGptPlan()
            }
        }
    }
}
