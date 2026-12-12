/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

Item {
    id: page

    property var pop
    property int depth

    Component.onCompleted: Assistant.startPhoneSetup()
    Component.onDestruction: Assistant.stopPhoneSetup()

    Connections {
        target: Assistant
        function onSetupSaved() { doneTimer.start() }
    }
    Timer {
        id: doneTimer
        interval: 2500
        onTriggered: page.pop()
    }

    Flickable {
        anchors.fill: parent
        contentHeight: column.height + Dims.h(30)
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            y: Dims.h(9)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Dims.w(74)
            spacing: Dims.h(1.5)

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Dims.l(4.4)
                wrapMode: Text.WordWrap
                text: Assistant.setupActive ? qsTr("Open on your phone (same Wi-Fi):") : qsTr("Phone setup")
            }
            QrCode {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Dims.l(44)
                height: width
                text: Assistant.setupActive && Assistant.setupUrls.length ? Assistant.setupUrls[0] : ""
                visible: valid
            }
            Repeater {
                model: Assistant.setupActive ? Assistant.setupUrls : []
                Label {
                    width: column.width
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: Dims.l(4.6)
                    text: modelData
                }
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                visible: Assistant.setupActive
                font.pixelSize: Dims.l(9)
                font.letterSpacing: Dims.l(1)
                text: Assistant.setupPin
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font.pixelSize: Dims.l(3.8)
                color: "#CCFFFFFF"
                text: (Assistant.setupStatus.length ? Assistant.setupStatus + "\n" : "")
                      + (Assistant.setupActive ? qsTr("PIN · closes in %1:%2").arg(Math.floor(Assistant.setupRemaining / 60))
                                                     .arg(("0" + Assistant.setupRemaining % 60).slice(-2)) : "")
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font.pixelSize: Dims.l(3.4)
                color: "#99FFFFFF"
                text: qsTr("Plain HTTP inside your local network: use a network you trust and keys with a spending limit.")
            }
            RoundButton {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !Assistant.setupActive
                iconName: "ios-refresh"
                caption: qsTr("Start again")
                onClicked: Assistant.startPhoneSetup()
            }
        }
    }
}
