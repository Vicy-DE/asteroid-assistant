/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <QByteArray>
#include <QString>

namespace SecureFile {
// Writes data to path atomically (temporary file, fsync, rename) with mode 0600.
bool writeAtomic(const QString &path, const QByteArray &data, QString *error = nullptr);
// Empty when path is a regular file owned by this user without group/other bits.
QString checkPrivate(const QString &path);
bool readPrivate(const QString &path, QByteArray *out, QString *error);
}
