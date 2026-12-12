/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import QtQuick.Shapes

Shape {
    id: arc

    property real progress: 0
    property real lineWidth: 6
    property color color: "#4FC3F7"
    property real startAngle: -90

    ShapePath {
        strokeColor: arc.progress > 0 ? arc.color : "transparent"
        strokeWidth: arc.lineWidth
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap

        PathAngleArc {
            centerX: arc.width / 2
            centerY: arc.height / 2
            radiusX: Math.max(0, arc.width / 2 - arc.lineWidth)
            radiusY: radiusX
            startAngle: arc.startAngle
            sweepAngle: 360 * Math.max(0, Math.min(1, arc.progress))
        }
    }
}
