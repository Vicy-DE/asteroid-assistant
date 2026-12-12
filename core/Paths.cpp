/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "Paths.h"

#include <QDir>
#include <QStandardPaths>

#include <sys/stat.h>

namespace Paths {

static QString appDir(QStandardPaths::StandardLocation loc)
{
    return QStandardPaths::writableLocation(loc) + QStringLiteral("/asteroid-assistant");
}

QString configDir() { return appDir(QStandardPaths::GenericConfigLocation); }
QString dataDir() { return appDir(QStandardPaths::GenericDataLocation); }
QString cacheDir() { return appDir(QStandardPaths::GenericCacheLocation); }
QString configFile() { return configDir() + QStringLiteral("/assistant.conf"); }
QString secretsFile() { return configDir() + QStringLiteral("/secrets.conf"); }
QString chatgptFile() { return configDir() + QStringLiteral("/chatgpt.json"); }
QString hostIdFile() { return configDir() + QStringLiteral("/host-id"); }
QString historyDb() { return dataDir() + QStringLiteral("/history.db"); }

bool ensurePrivateDir(const QString &dir)
{
    if (!QDir().mkpath(dir))
        return false;
    return ::chmod(QFile::encodeName(dir).constData(), 0700) == 0;
}

}
