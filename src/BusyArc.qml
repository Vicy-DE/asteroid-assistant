/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick

Arc {
    progress: 0.22
    RotationAnimation on rotation {
        from: 0
        to: 360
        duration: 1100
        loops: Animation.Infinite
        running: visible
    }
}
