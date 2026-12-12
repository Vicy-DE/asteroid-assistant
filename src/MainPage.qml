/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

Item {
    id: page

    readonly property string st: Assistant.state
    readonly property bool recording: st === "arming" || st === "recording"
    readonly property bool answering: st === "requesting" || st === "streaming" || st === "done"
    property bool hint: false
    // The section whose mic button started the recording stays visible while it is held.
    property string origin: "idle"
    function recordingFrom(section) { return page.recording && page.origin === section }

    // ------------------------------------------------------------ header line
    Label {
        id: header
        anchors.top: parent.top
        anchors.topMargin: Dims.h(7)
        anchors.horizontalCenter: parent.horizontalCenter
        width: Dims.w(56)
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        font.pixelSize: Dims.l(4)
        color: "#AAFFFFFF"
        visible: !page.recording && st !== "confirm"
        text: page.answering && Assistant.question.length ? Assistant.question
              : Assistant.usingChatGptPlan ? qsTr("Using ChatGPT plan") : Assistant.providerLabel
    }

    // ------------------------------------------------------------------ idle
    Item {
        anchors.fill: parent
        visible: st === "idle" || page.recordingFrom("idle")

        Label {
            anchors.bottom: mic.top
            anchors.bottomMargin: Dims.h(4)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Dims.w(70)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            font.pixelSize: Dims.l(5)
            text: page.recording ? (st === "arming" ? qsTr("Starting…") : qsTr("Listening"))
                  : !Assistant.ready || !Assistant.sttReady ? Assistant.setupHint
                  : qsTr("Hold to talk")
        }
        MicButton {
            id: mic
            anchors.centerIn: parent
            onPressedDown: page.origin = "idle"
            onTapped: page.hint = true
        }
        Label {
            anchors.top: mic.bottom
            anchors.topMargin: Dims.h(3)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Dims.w(60)
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            font.pixelSize: Dims.l(4.2)
            color: "#CCFFFFFF"
            visible: !page.recording
            text: page.hint ? qsTr("Hold the button while you speak")
                            : Assistant.lastQuestion.length ? "“" + Assistant.lastQuestion + "”" : ""
            MouseArea {
                anchors.fill: parent
                enabled: !page.hint && Assistant.history.length > 0
                onClicked: Assistant.openConversation(Assistant.history[0].id)
            }
        }
        Row {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Dims.h(6)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Dims.w(8)
            visible: !page.recording
            RoundButton {
                iconName: "ios-chatboxes-outline"
                diameter: Dims.l(12)
                onClicked: layerStack.push(historyPage)
            }
            RoundButton {
                iconName: "ios-settings-outline"
                diameter: Dims.l(12)
                onClicked: layerStack.push(settingsPage)
            }
        }
        Timer {
            running: page.hint
            interval: 2500
            onTriggered: page.hint = false
        }
    }

    // ------------------------------------------------------------- recording
    Arc {
        anchors.fill: parent
        anchors.margins: Dims.l(1)
        lineWidth: Dims.l(1.6)
        visible: page.recording
        progress: Assistant.recordMs / Assistant.maxRecordMs
        color: Assistant.recordMs > Assistant.maxRecordMs - 5000 ? "#FFB300" : "#4FC3F7"
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        y: page.origin === "idle" ? parent.height * 0.84 - height : Dims.h(7)
        visible: page.recording
        font.pixelSize: Dims.l(4.2)
        color: "#CCFFFFFF"
        horizontalAlignment: Text.AlignHCenter
        text: Math.floor(Assistant.recordMs / 1000) + " s\n" + qsTr("release to send · slide off to cancel")
        width: Dims.w(70)
        wrapMode: Text.WordWrap
    }

    // ---------------------------------------------------------- transcribing
    Item {
        anchors.fill: parent
        visible: st === "transcribing"
        BusyArc {
            anchors.centerIn: parent
            width: Dims.l(36)
            height: width
            lineWidth: Dims.l(1.5)
        }
        Label {
            anchors.centerIn: parent
            font.pixelSize: Dims.l(5)
            text: qsTr("Transcribing…")
        }
        RoundButton {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Dims.h(8)
            anchors.horizontalCenter: parent.horizontalCenter
            iconName: "ios-close"
            diameter: Dims.l(11)
            onClicked: Assistant.dismiss()
        }
    }

    // --------------------------------------------------------------- confirm
    Item {
        id: confirm
        anchors.fill: parent
        visible: st === "confirm" || page.recordingFrom("confirm")

        property bool counting: false
        property real remaining: 1

        function begin() {
            counting = Assistant.confirmMode === "countdown"
            remaining = 1
        }
        Connections {
            target: Assistant
            function onStateChanged() {
                if (Assistant.state === "confirm")
                    confirm.begin()
                else
                    confirm.counting = false
            }
        }
        NumberAnimation {
            target: confirm
            property: "remaining"
            from: 1
            to: 0
            duration: Assistant.countdownMs
            running: confirm.counting && st === "confirm"
            onFinished: {
                if (confirm.counting && st === "confirm") {
                    confirm.counting = false
                    Assistant.send()
                }
            }
        }
        Arc {
            anchors.fill: parent
            anchors.margins: Dims.l(1)
            lineWidth: Dims.l(1.6)
            visible: confirm.counting
            progress: confirm.remaining
        }
        Label {
            anchors.top: parent.top
            anchors.topMargin: Dims.h(8)
            anchors.horizontalCenter: parent.horizontalCenter
            font.pixelSize: Dims.l(4)
            color: "#AAFFFFFF"
            text: confirm.counting ? qsTr("Sending in %1 · tap to stop").arg(Math.ceil(confirm.remaining * Assistant.countdownMs / 1000))
                                   : page.recording ? qsTr("Listening, adds to the text") : qsTr("Send this?")
        }
        Flickable {
            id: transcriptFlick
            anchors.top: parent.top
            anchors.topMargin: Dims.h(16)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Dims.w(70)
            height: Dims.h(42)
            contentHeight: transcriptLabel.height
            clip: true
            Label {
                id: transcriptLabel
                width: parent.width
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Dims.l(5.6)
                text: "“" + Assistant.transcript + "”"
            }
        }
        MouseArea {
            anchors.fill: transcriptFlick
            enabled: confirm.counting
            onClicked: confirm.counting = false
        }
        Row {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Dims.h(12)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Dims.w(2)
            RoundButton {
                iconName: "ios-close"
                caption: qsTr("Cancel")
                opacity: page.recording ? 0 : 1
                onClicked: { confirm.counting = false; Assistant.dismiss() }
            }
            RoundButton {
                iconName: "ios-create-outline"
                caption: qsTr("Edit")
                opacity: page.recording ? 0 : 1
                onClicked: { confirm.counting = false; layerStack.push(editPage) }
            }
            MicButton {
                diameter: Dims.l(15)
                append: true
                onPressedDown: { page.origin = "confirm"; confirm.counting = false }
                onTapped: confirm.counting = false
            }
            RoundButton {
                opacity: page.recording ? 0 : 1
                iconName: "ios-send"
                caption: qsTr("Send")
                fill: "#1565C0"
                onClicked: { confirm.counting = false; Assistant.send() }
            }
        }
        MouseArea {
            anchors.fill: parent
            z: -1
            enabled: confirm.counting
            onClicked: confirm.counting = false
        }
    }

    // ---------------------------------------------------------------- answer
    Item {
        id: answerView
        anchors.fill: parent
        visible: page.answering || page.recordingFrom("done")

        property bool follow: true

        Flickable {
            id: answerFlick
            anchors.top: parent.top
            anchors.topMargin: Dims.h(16)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Dims.w(70)
            height: Dims.h(page.st === "done" ? 50 : 70)
            contentHeight: answerColumn.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            onMovementStarted: answerView.follow = false
            function keepEnd() {
                if (answerView.follow)
                    contentY = Math.max(0, contentHeight - height)
            }
            onContentHeightChanged: keepEnd()
            onHeightChanged: keepEnd()
            Column {
                id: answerColumn
                width: parent.width
                spacing: Dims.h(2)
                Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    font.pixelSize: Dims.l(6)
                    lineHeight: 1.05
                    text: Assistant.answer
                }
                BusyArc {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Dims.l(10)
                    height: width
                    lineWidth: Dims.l(1)
                    visible: page.st === "requesting" || page.st === "streaming"
                }
            }
        }
        Connections {
            target: Assistant
            function onStateChanged() {
                if (Assistant.state === "requesting") {
                    answerView.follow = true
                    answerFlick.contentY = 0
                } else if (Assistant.state === "done") {
                    Qt.callLater(answerView.settle)
                }
            }
        }
        // An answer read while it streamed stays at its end; one that finished
        // while the screen was off is shown from the start.
        function settle() {
            if (Qt.application.state !== Qt.ApplicationActive) {
                answerView.follow = false
                answerFlick.contentY = 0
            } else {
                answerFlick.keepEnd()
            }
        }
        Row {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Dims.h(9)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Dims.w(4)
            visible: page.st === "done" || page.recordingFrom("done")
            RoundButton {
                iconName: "ios-add"
                diameter: Dims.l(12)
                caption: qsTr("New")
                opacity: page.recording ? 0 : 1
                onClicked: Assistant.newChat()
            }
            MicButton {
                diameter: Dims.l(19)
                onPressedDown: page.origin = "done"
                onTapped: page.hint = true
            }
            RoundButton {
                opacity: page.recording ? 0 : 1
                iconName: Assistant.canContinue ? "ios-arrow-round-forward" : "ios-chatboxes-outline"
                diameter: Dims.l(12)
                caption: Assistant.canContinue ? qsTr("More") : qsTr("History")
                onClicked: Assistant.canContinue ? Assistant.continueAnswer() : layerStack.push(historyPage)
            }
        }
        RoundButton {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Dims.h(4)
            anchors.horizontalCenter: parent.horizontalCenter
            iconName: "ios-close"
            diameter: Dims.l(10)
            visible: page.st === "requesting" || page.st === "streaming"
            onClicked: Assistant.dismiss()
        }
    }

    // ----------------------------------------------------------------- error
    Item {
        anchors.fill: parent
        visible: st === "error" || page.recordingFrom("error")

        Column {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -Dims.h(6)
            width: Dims.w(72)
            spacing: Dims.h(2)
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font.pixelSize: Dims.l(6.5)
                font.bold: true
                text: Assistant.errorTitle
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font.pixelSize: Dims.l(4.4)
                color: "#DDFFFFFF"
                text: Assistant.errorText + (Assistant.retryIn > 0 ? "\n" + qsTr("Retry in %1 s").arg(Assistant.retryIn) : "")
                maximumLineCount: 7
                elide: Text.ElideRight
            }
        }
        Row {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Dims.h(8)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Dims.w(4)
            RoundButton {
                iconName: "ios-close"
                caption: Assistant.errorAction === "newchat" ? qsTr("New chat") : qsTr("Close")
                onClicked: Assistant.dismiss()
            }
            RoundButton {
                visible: Assistant.errorAction === "retry"
                iconName: "ios-refresh"
                caption: qsTr("Retry")
                fill: "#1565C0"
                onClicked: Assistant.retry()
            }
            RoundButton {
                visible: Assistant.errorAction === "setup" || Assistant.errorAction === "signin" || Assistant.errorAction === "usage"
                iconName: "ios-settings-outline"
                caption: Assistant.errorAction === "usage" ? qsTr("Usage") : qsTr("Settings")
                fill: "#1565C0"
                onClicked: {
                    Assistant.dismiss()
                    layerStack.push(Assistant.errorAction === "setup" ? settingsPage : chatGptPage)
                }
            }
            MicButton {
                visible: Assistant.errorKind === "nospeech"
                diameter: Dims.l(15)
                onPressedDown: page.origin = "error"
            }
        }
    }
}
