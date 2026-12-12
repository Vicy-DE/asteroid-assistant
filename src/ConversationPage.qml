/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

ScrollPage {
    id: page
    title: qsTr("Conversation")

    Repeater {
        model: Assistant.turns
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            font.pixelSize: Dims.l(modelData.role === "user" ? 4.8 : 5.4)
            color: modelData.role === "user" ? "#9FD8FF" : "#FFFFFF"
            text: (modelData.role === "user" ? qsTr("Q: ") : "") + modelData.text
            bottomPadding: Dims.h(2)
        }
    }
    RoundButton {
        anchors.horizontalCenter: parent.horizontalCenter
        iconName: "ios-mic"
        caption: qsTr("Continue this chat")
        fill: "#1565C0"
        onClicked: {
            // Back to the main page, where the mic asks in this conversation.
            while (layerStack.layers.length > 0)
                layerStack.pop(layerStack.currentLayer)
        }
    }
}
