/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls

ScrollPage {
    id: page

    property var options: []      // [{ value, label, detail }]
    property string current
    property var apply

    Repeater {
        model: page.options
        SettingRow {
            title: (modelData.value === page.current ? "✓ " : "") + modelData.label
            value: modelData.detail || ""
            onClicked: {
                if (page.apply)
                    page.apply(modelData.value)
                page.pop()
            }
        }
    }
}
