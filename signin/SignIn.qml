/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
import QtQuick
import QtQuick.VirtualKeyboard
import QtWebEngine
import org.asteroid.controls
import Nemo.KeepAlive

Application {
    id: root

    centerColor: "#000000"
    outerColor: "#000000"
    leftIndicVisible: false
    topIndicVisible: false
    // The launcher keeps edge swipes otherwise, which swallows taps on the top
    // row. It only takes effect once the window's surface exists.
    Timer {
        interval: 500
        running: true
        onTriggered: root.overridesSystemGestures = true
    }

    property real zoom: 0.75

    DisplayBlanking {
        preventBlanking: true
    }

    WebEngineView {
        id: web
        anchors.fill: parent
        anchors.topMargin: Dims.h(13)
        // With the keyboard open the page shrinks, so the focused field scrolls into view.
        anchors.bottomMargin: inputPanel.active ? root.height * 0.52 : Dims.h(8)
        anchors.leftMargin: Dims.w(4)
        anchors.rightMargin: Dims.w(4)
        visible: signIn.state === "browser"
        onVisibleChanged: if (!visible) stop()
        // The default profile is off-the-record: nothing of the sign-in stays on disk.
        url: signIn.url
        zoomFactor: root.zoom
        settings.javascriptCanAccessClipboard: false
        settings.pluginsEnabled: false
        settings.pdfViewerEnabled: false
        settings.showScrollBars: false
        onNewWindowRequested: (request) => { web.url = request.requestedUrl }
        onLoadingChanged: (info) => {
            if (info.status === WebEngineLoadingInfo.LoadFailedStatus && signIn.state === "browser")
                status.text = qsTr("Page did not load: %1").arg(info.errorString)
            else
                status.text = ""
        }
    }

    Row {
        anchors.top: parent.top
        anchors.topMargin: Dims.h(3)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: Dims.w(3)
        IconButton {
            width: Dims.l(10)
            height: width
            iconName: "ios-remove-circle-outline"
            visible: signIn.state === "browser"
            onClicked: root.zoom = Math.max(0.4, root.zoom - 0.1)
        }
        IconButton {
            width: Dims.l(10)
            height: width
            iconName: "ios-close-circle-outline"
            onClicked: signIn.close()
        }
        IconButton {
            width: Dims.l(10)
            height: width
            iconName: "ios-add-circle-outline"
            visible: signIn.state === "browser"
            onClicked: root.zoom = Math.min(1.5, root.zoom + 0.1)
        }
    }

    Label {
        id: status
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Dims.h(2)
        anchors.horizontalCenter: parent.horizontalCenter
        width: Dims.w(60)
        horizontalAlignment: Text.AlignHCenter
        font.pixelSize: Dims.l(3.4)
        elide: Text.ElideRight
    }

    Column {
        anchors.centerIn: parent
        width: Dims.w(72)
        spacing: Dims.h(3)
        visible: signIn.state !== "browser"
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            font.pixelSize: Dims.l(5.5)
            text: signIn.state === "error" ? qsTr("Sign-in failed") : signIn.message.length ? signIn.message : qsTr("Continue with ChatGPT")
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            font.pixelSize: Dims.l(4.2)
            visible: signIn.state === "error"
            text: signIn.message
        }
        IconButton {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: signIn.state === "error"
            iconName: "ios-refresh"
            onClicked: signIn.start()
        }
    }

    // The keyboard of the Wi-Fi password entry in Settings; it opens for the login fields.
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
}
