/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatProvider.h"
#include "Config.h"

#include <QJsonArray>

class TokenSource;

// OpenAI Responses API (POST /v1/responses) with streaming, either with an API
// key or with a Sign in with ChatGPT access token (ChatGPT plan usage).
class OpenAiProvider : public ChatProvider
{
    Q_OBJECT
public:
    enum Mode { ApiKey, ChatGpt };

    OpenAiProvider(const ProviderConfig &config, Mode mode, QNetworkAccessManager *nam, QObject *parent = nullptr);

    QString protocol() const override { return m_mode == ChatGpt ? QStringLiteral("chatgpt") : QStringLiteral("openai"); }
    void start(const ChatRequest &request) override;
    void setTokenSource(TokenSource *source) { m_tokens = source; }

    static QByteArray buildBody(const ProviderConfig &config, Mode mode, const ChatRequest &request);
    static QNetworkRequest buildRequest(const ProviderConfig &config, const QString &bearer);

protected:
    void resetStream() override;
    void handleEvent(const SseEvent &event) override;
    bool handleHttpError(const ChatError &error) override;

private:
    void sendWithToken(bool forceRefresh);
    void complete(const QJsonObject &response, const QString &stopReason);
    static ErrorKind kindForCode(const QString &code);

    ProviderConfig m_config;
    Mode m_mode;
    TokenSource *m_tokens = nullptr;
    QByteArray m_body;
    bool m_authRetried = false;
    QJsonArray m_items;
    QString m_model;
    QString m_refusal;
};
