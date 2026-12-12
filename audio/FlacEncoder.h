/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QByteArray>
#include <QString>

namespace FlacEncoder {
// Encodes 16-bit mono PCM as a FLAC file in memory.
QByteArray encode(const QByteArray &pcm, int rate, QString *error = nullptr);
}
