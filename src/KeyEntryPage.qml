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
    property int which: 0
    readonly property var names: ["anthropic_key", "openai_key", "stt_key"]
    readonly property var labels: [qsTr("Claude API key"), qsTr("OpenAI API key"), qsTr("Speech-to-text key")]
    property string message: ""

    function save() {
        if (Assistant.saveKey(page.names[page.which], field.text)) {
            field.text = ""
            page.message = qsTr("Saved.")
        } else {
            page.message = qsTr("That does not look like a key.")
        }
    }

    // The same keyboard placement as the Wi-Fi password entry in Settings.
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
    Label {
        id: title
        anchors.top: parent.top
        anchors.topMargin: Dims.h(12)
        anchors.horizontalCenter: parent.horizontalCenter
        font.pixelSize: Dims.l(5)
        text: "‹ " + page.labels[page.which] + " ›"
        MouseArea {
            anchors.fill: parent
            onClicked: page.which = (page.which + 1) % 3
        }
    }
    TextField {
        id: field
        anchors.top: title.bottom
        anchors.topMargin: Dims.h(3)
        anchors.horizontalCenter: parent.horizontalCenter
        width: Dims.w(80)
        textWidth: Dims.w(76)
        previewText: qsTr("tap to type the key")
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLatin
        enterKeyAction: EnterKeyAction.Done
        onEnterKeyClicked: page.save()
    }
    Label {
        anchors.top: field.bottom
        anchors.topMargin: Dims.h(1)
        anchors.horizontalCenter: parent.horizontalCenter
        width: Dims.w(70)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        font.pixelSize: Dims.l(3.6)
        color: "#CCFFFFFF"
        visible: !inputPanel.active
        text: page.message.length ? page.message : qsTr("Easier: Settings, Set up from phone.")
    }
    IconButton {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Dims.h(4)
        anchors.horizontalCenter: parent.horizontalCenter
        visible: !inputPanel.active
        iconName: "ios-checkmark-circle-outline"
        onClicked: page.save()
    }
}
