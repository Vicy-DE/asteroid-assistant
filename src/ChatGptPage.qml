/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

ScrollPage {
    id: page
    title: "ChatGPT"

    Label {
        width: parent.width
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        font.pixelSize: Dims.l(4.4)
        text: Assistant.chatgptSignedIn
              ? qsTr("Signed in as %1").arg(Assistant.chatgptEmail)
                + (Assistant.chatgptPlanEnabled ? "\n" + qsTr("Using ChatGPT plan") : "\n" + qsTr("ChatGPT plan usage not allowed"))
              : qsTr("Use your ChatGPT plan in Ask. Requests then count towards your ChatGPT usage.")
    }
    Rectangle {
        visible: !Assistant.chatgptSignedIn
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width
        height: Dims.h(15)
        radius: height / 2
        color: signInArea.pressed ? "#333333" : "#000000"
        border.color: "#FFFFFF"
        border.width: 2
        Label {
            anchors.centerIn: parent
            text: qsTr("Continue with ChatGPT")
            font.pixelSize: Dims.l(5)
            font.bold: true
        }
        MouseArea {
            id: signInArea
            anchors.fill: parent
            onClicked: Assistant.startChatGptSignIn()
        }
    }
    Label {
        width: parent.width
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        font.pixelSize: Dims.l(3.6)
        color: "#CCFFFFFF"
        visible: text.length > 0
        text: Assistant.chatgptStatus
              + (!Assistant.signInAvailable && !Assistant.chatgptSignedIn
                 ? (Assistant.chatgptStatus.length ? "\n" : "")
                   + qsTr("Without the sign-in page on the watch, run tools/assistant-signin-chatgpt.sh on a computer with SSH access to the watch.")
                 : "")
    }
    SettingRow {
        visible: Assistant.chatgptSignedIn
        title: qsTr("Manage usage")
        value: "chatgpt.com/settings/usage"
        onClicked: usageQr.visible = !usageQr.visible
    }
    QrCode {
        id: usageQr
        visible: false
        anchors.horizontalCenter: parent.horizontalCenter
        width: Dims.l(46)
        height: width
        text: "https://chatgpt.com/settings/usage"
    }
    SettingRow {
        visible: Assistant.chatgptSignedIn
        title: qsTr("Sign out")
        onClicked: Assistant.chatGptSignOut()
    }
    SettingRow {
        visible: Assistant.chatgptRegistered
        title: qsTr("Forget account")
        value: qsTr("Remove this watch's ChatGPT registration")
        onClicked: Assistant.chatGptForget()
    }
    Label {
        width: parent.width
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        font.pixelSize: Dims.l(3.4)
        color: "#99FFFFFF"
        text: qsTr("Speech to text cannot use the ChatGPT plan: it needs an OpenAI API key or your own speech-to-text server.")
    }
}
