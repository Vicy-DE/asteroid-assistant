/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
import QtQuick
import QtQuick.VirtualKeyboard
import org.asteroid.controls
import org.asteroid.assistant

Item {
    id: page

    property var pop
    property int depth

    function done() {
        Assistant.transcript = field.text
        page.pop()
    }

    InputPanel {
        id: inputPanel
        z: 99
        visible: active
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.topMargin: -Dims.h(25)
        height: Dims.h(100)
        width: Dims.w(100)
        externalLanguageSwitchEnabled: false
    }
    TextField {
        id: field
        anchors.top: parent.top
        anchors.topMargin: Dims.h(20)
        anchors.horizontalCenter: parent.horizontalCenter
        width: Dims.w(80)
        textWidth: Dims.w(76)
        text: Assistant.transcript
        enterKeyAction: EnterKeyAction.Done
        onEnterKeyClicked: page.done()
    }
    IconButton {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Dims.h(4)
        anchors.horizontalCenter: parent.horizontalCenter
        visible: !inputPanel.active
        iconName: "ios-checkmark-circle-outline"
        onClicked: page.done()
    }
}
