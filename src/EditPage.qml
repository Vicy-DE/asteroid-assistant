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

    HandWritingKeyboard {
        anchors.fill: parent
    }
    TextField {
        id: field
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -Dims.h(14)
        width: Dims.w(80)
        textWidth: Dims.w(76)
        text: Assistant.transcript
    }
    IconButton {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Dims.h(4)
        anchors.horizontalCenter: parent.horizontalCenter
        iconName: "ios-checkmark-circle-outline"
        onClicked: {
            Assistant.transcript = field.text
            page.pop()
        }
    }
}
