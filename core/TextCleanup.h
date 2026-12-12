/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QString>

namespace TextCleanup {
// Light Markdown removal for display on the watch; the stored raw answer is unchanged.
QString forDisplay(const QString &text);
QString shortTitle(const QString &text, int maxChars = 48);
}
