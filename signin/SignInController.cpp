/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "SignInController.h"
#include "ChatGptAuth.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QTimer>

SignInController::SignInController(const Config &config, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_nam(new QNetworkAccessManager(this))
    , m_session(new ChatGptSession(config.chatgpt, m_nam, this))
{
}

void SignInController::set(const QString &state, const QString &message)
{
    m_state = state;
    m_message = message;
    emit changed();
}

void SignInController::start()
{
    delete m_flow;
    m_flow = new ChatGptSignIn(m_config.chatgpt, m_nam, this);
    connect(m_flow, &ChatGptSignIn::callbackReceived, this, [this] {
        set(QStringLiteral("working"), tr("Signing in…"));
    });
    connect(m_flow, &ChatGptSignIn::failed, this, [this](const QString &msg) {
        set(QStringLiteral("error"), msg);
    });
    connect(m_flow, &ChatGptSignIn::succeeded, this, [this](const QString &email, bool plan) {
        set(QStringLiteral("working"), tr("Signed in as %1").arg(email));
        if (!plan) {
            set(QStringLiteral("error"), tr("Signed in as %1, but ChatGPT plan usage was not allowed. "
                                            "Sign in again and allow it, or use an API key.").arg(email));
            return;
        }
        m_session->reload();
        m_session->fetchModels([this, email](const ChatError &) {
            set(QStringLiteral("done"), tr("Signed in as %1").arg(email));
            QTimer::singleShot(1500, this, &SignInController::finish);
        });
    });
    QString err;
    if (!m_flow->start(&err)) {
        set(QStringLiteral("error"), tr("Could not start the sign-in: %1").arg(err));
        return;
    }
    m_url = m_flow->authorizeUrl();
    emit urlChanged();
    set(QStringLiteral("browser"));
}

void SignInController::finish()
{
    qInfo("sign-in page closing, opening Ask");
    QProcess::startDetached(QStringLiteral("/usr/bin/asteroid-assistant"), {});
    QTimer::singleShot(3000, qApp, &QCoreApplication::quit);
}

void SignInController::close()
{
    if (m_flow)
        m_flow->cancel();
    finish();
}
