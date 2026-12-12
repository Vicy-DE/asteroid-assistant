/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.assistant

ScrollPage {
    id: page
    title: qsTr("History")

    property var pendingDelete: null

    Label {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        visible: Assistant.history.length === 0
        text: qsTr("No conversations yet.")
        font.pixelSize: Dims.l(4.5)
    }
    Repeater {
        model: Assistant.history
        SettingRow {
            title: modelData.title
            value: modelData.when + " · " + qsTr("hold to delete")
            onClicked: {
                Assistant.openConversation(modelData.id)
                layerStack.push(conversationPage)
            }
            MouseArea {
                anchors.fill: parent
                onClicked: parent.clicked()
                onPressAndHold: {
                    page.pendingDelete = modelData.id
                    remorse.start()
                }
            }
        }
    }
    SettingRow {
        visible: Assistant.history.length > 0
        title: qsTr("Delete all")
        onClicked: {
            page.pendingDelete = -1
            remorse.start()
        }
    }
    RemorseTimer {
        id: remorse
        parent: page
        duration: 3000
        gaugeSegmentAmount: 6
        action: page.pendingDelete === -1 ? qsTr("Deleting all") : qsTr("Deleting")
        cancelText: qsTr("Tap to cancel")
        onTriggered: {
            if (page.pendingDelete === -1)
                Assistant.deleteAllHistory()
            else if (page.pendingDelete !== null)
                Assistant.deleteConversation(page.pendingDelete)
            page.pendingDelete = null
        }
        onCancelled: page.pendingDelete = null
    }
}
