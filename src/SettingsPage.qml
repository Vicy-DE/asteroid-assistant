/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

ScrollPage {
    id: page
    title: qsTr("Settings")

    function yesNo(v) { return v ? qsTr("set") : qsTr("missing") }

    SettingRow {
        title: qsTr("Answer with")
        value: Assistant.providerLabel + " · " + Assistant.model + (Assistant.ready ? "" : " · " + qsTr("not set up"))
        onClicked: layerStack.push(choicePage, {
            title: qsTr("Answer with"),
            current: Assistant.provider,
            options: [
                { value: "anthropic", label: "Claude", detail: qsTr("Claude API key") },
                { value: "openai", label: "OpenAI", detail: qsTr("OpenAI API key") },
                { value: "chatgpt", label: "ChatGPT", detail: qsTr("Your ChatGPT plan (sign in)") }
            ],
            apply: function(v) { Assistant.provider = v }
        })
    }
    SettingRow {
        title: qsTr("Set up from phone")
        value: qsTr("Enter API keys in the phone browser")
        onClicked: layerStack.push(phoneSetupPage)
    }
    SettingRow {
        title: qsTr("ChatGPT account")
        value: Assistant.chatgptSignedIn ? Assistant.chatgptEmail : qsTr("Not signed in")
        onClicked: layerStack.push(chatGptPage)
    }
    SettingRow {
        title: qsTr("Enter a key on the watch")
        value: qsTr("Claude %1 · OpenAI %2 · STT %3").arg(page.yesNo(Assistant.anthropicKeySet))
                   .arg(page.yesNo(Assistant.openaiKeySet)).arg(page.yesNo(Assistant.sttKeySet))
        onClicked: layerStack.push(keyEntryPage)
    }
    SettingRow {
        title: qsTr("Speech language")
        value: (Assistant.language === "auto" ? qsTr("Automatic") : Assistant.language)
               + " · " + (Assistant.sttReady ? Assistant.sttServer : qsTr("speech to text not set up"))
        onClicked: layerStack.push(choicePage, {
            title: qsTr("Speech language"),
            current: Assistant.language,
            options: [
                { value: "auto", label: qsTr("Automatic") },
                { value: "de", label: "Deutsch" },
                { value: "en", label: "English" },
                { value: "fr", label: "Français" },
                { value: "es", label: "Español" },
                { value: "it", label: "Italiano" },
                { value: "nl", label: "Nederlands" }
            ],
            apply: function(v) { Assistant.language = v }
        })
    }
    SettingRow {
        title: qsTr("Before sending")
        value: Assistant.confirmMode === "countdown" ? qsTr("Countdown %1 s").arg(Assistant.countdownMs / 1000)
             : Assistant.confirmMode === "always" ? qsTr("Wait for Send") : qsTr("Send at once")
        onClicked: layerStack.push(choicePage, {
            title: qsTr("Before sending"),
            current: Assistant.confirmMode,
            options: [
                { value: "countdown", label: qsTr("Countdown") },
                { value: "always", label: qsTr("Wait for Send") },
                { value: "never", label: qsTr("Send at once") }
            ],
            apply: function(v) { Assistant.confirmMode = v }
        })
    }
    SettingRow {
        title: qsTr("Delete all history")
        onClicked: remorse.start()
    }
    Label {
        width: parent.width
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        font.pixelSize: Dims.l(3.6)
        color: "#AAFFFFFF"
        text: (Assistant.secretsProblem.length ? "secrets.conf: " + Assistant.secretsProblem + "\n" : "")
              + qsTr("Ask sends your recorded question to the speech-to-text service and the text to %1. Keys and history stay on the watch.").arg(Assistant.providerLabel)
    }
    RemorseTimer {
        id: remorse
        parent: page
        duration: 3000
        gaugeSegmentAmount: 6
        action: qsTr("Deleting history")
        cancelText: qsTr("Tap to cancel")
        onTriggered: Assistant.deleteAllHistory()
    }
}
