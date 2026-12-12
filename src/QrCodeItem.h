/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QQuickPaintedItem>
#include <QVector>

class QrCodeItem : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(bool valid READ valid NOTIFY textChanged)
public:
    explicit QrCodeItem(QQuickItem *parent = nullptr);
    QString text() const { return m_text; }
    void setText(const QString &text);
    bool valid() const { return m_size > 0; }
    void paint(QPainter *painter) override;

signals:
    void textChanged();

private:
    QString m_text;
    QVector<bool> m_modules;
    int m_size = 0;
};
