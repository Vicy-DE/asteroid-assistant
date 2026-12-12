/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "TextCleanup.h"

#include <QRegularExpression>
#include <QStringList>

namespace TextCleanup {

QString forDisplay(const QString &text)
{
    static const QRegularExpression heading(QStringLiteral("^#{1,6}\\s+"));
    static const QRegularExpression bullet(QStringLiteral("^(\\s*)[-*+]\\s+"));
    QStringList out;
    for (QString line : text.split(QLatin1Char('\n'))) {
        if (line.trimmed().startsWith(QLatin1String("```")))
            continue;
        line.remove(heading);
        line.replace(bullet, QStringLiteral("\\1• "));
        line.remove(QStringLiteral("**"));
        line.remove(QStringLiteral("__"));
        line.remove(QLatin1Char('`'));
        out << line;
    }
    return out.join(QLatin1Char('\n'));
}

QString shortTitle(const QString &text, int maxChars)
{
    QString t = text.simplified();
    if (t.size() > maxChars)
        t = t.left(maxChars - 1).trimmed() + QChar(0x2026);
    return t;
}

}
