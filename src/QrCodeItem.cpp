/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "QrCodeItem.h"

#include <QPainter>

#ifdef HAVE_QRENCODE
#include <qrencode.h>
#endif

QrCodeItem::QrCodeItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
}

void QrCodeItem::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    m_modules.clear();
    m_size = 0;
#ifdef HAVE_QRENCODE
    if (!text.isEmpty()) {
        QRcode *code = QRcode_encodeString(text.toUtf8().constData(), 0, QR_ECLEVEL_M, QR_MODE_8, 1);
        if (code) {
            m_size = code->width;
            m_modules.resize(m_size * m_size);
            for (int i = 0; i < m_size * m_size; ++i)
                m_modules[i] = code->data[i] & 1;
            QRcode_free(code);
        }
    }
#endif
    emit textChanged();
    update();
}

void QrCodeItem::paint(QPainter *painter)
{
    if (m_size <= 0)
        return;
    const int quiet = 2;
    const int total = m_size + 2 * quiet;
    const qreal side = qMin(width(), height());
    const qreal cell = qFloor(side / total) > 0 ? qFloor(side / total) : side / total;
    const qreal offX = (width() - cell * total) / 2;
    const qreal offY = (height() - cell * total) / 2;
    painter->fillRect(QRectF(offX, offY, cell * total, cell * total), Qt::white);
    for (int y = 0; y < m_size; ++y) {
        for (int x = 0; x < m_size; ++x) {
            if (m_modules[y * m_size + x])
                painter->fillRect(QRectF(offX + (x + quiet) * cell, offY + (y + quiet) * cell, cell, cell), Qt::black);
        }
    }
}
