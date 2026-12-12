/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QByteArray>
#include <QList>

struct SseEvent
{
    QByteArray event;
    QByteArray data;
    QByteArray id;
};

// Server-sent events parser working on raw bytes, so that multi-byte UTF-8
// sequences split across reads stay intact until the event is complete.
class SseParser
{
public:
    QList<SseEvent> feed(const QByteArray &chunk);
    // End of stream: an event whose last line ended but lacks the blank line is still delivered.
    QList<SseEvent> finish();
    void reset();

private:
    void processLine(const QByteArray &line, QList<SseEvent> &out);

    QByteArray m_line;
    bool m_skipLf = false;
    SseEvent m_current;
    bool m_hasData = false;
};
