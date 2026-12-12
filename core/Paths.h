/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <QString>

namespace Paths {
QString configDir();
QString dataDir();
QString cacheDir();
QString configFile();
QString secretsFile();
QString chatgptFile();
QString hostIdFile();
QString historyDb();
bool ensurePrivateDir(const QString &dir);
}
