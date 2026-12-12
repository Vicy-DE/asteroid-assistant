/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "Config.h"

#include <QObject>
#include <QUrl>

class ChatGptSignIn;
class ChatGptSession;
class QNetworkAccessManager;

class SignInController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QUrl url READ url NOTIFY urlChanged)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit SignInController(const Config &config, QObject *parent = nullptr);

    QUrl url() const { return m_url; }
    QString state() const { return m_state; }
    QString message() const { return m_message; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void close();

signals:
    void changed();
    void urlChanged();

private:
    void set(const QString &state, const QString &message = QString());
    void finish();

    Config m_config;
    QNetworkAccessManager *m_nam;
    ChatGptSignIn *m_flow = nullptr;
    ChatGptSession *m_session;
    QUrl m_url;
    QString m_state;
    QString m_message;
};
