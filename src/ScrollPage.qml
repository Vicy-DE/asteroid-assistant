/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls

// A page with a title and a crown-scrollable column, inset for the round screen.
Item {
    id: page

    property var pop
    property int depth
    property string title
    default property alias content: column.data

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: column.height + Dims.h(40)
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            y: Dims.h(20)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Dims.w(76)
            spacing: Dims.h(1)
        }
    }
    PageHeader {
        text: page.title
    }
}
