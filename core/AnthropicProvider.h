/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatProvider.h"
#include "Config.h"

#include <QJsonObject>
#include <QMap>

// Claude Messages API (POST /v1/messages) with streaming.
class AnthropicProvider : public ChatProvider
{
    Q_OBJECT
public:
    AnthropicProvider(const ProviderConfig &config, QNetworkAccessManager *nam, QObject *parent = nullptr);

    QString protocol() const override { return QStringLiteral("anthropic"); }
    void start(const ChatRequest &request) override;

    static bool useFallbacks(const ProviderConfig &config);
    static QByteArray buildBody(const ProviderConfig &config, const ChatRequest &request);
    static QNetworkRequest buildRequest(const ProviderConfig &config);

protected:
    void resetStream() override;
    void handleEvent(const SseEvent &event) override;

private:
    struct Block {
        QJsonObject object;
        QString text;
        QString thinking;
        QString signature;
        QByteArray partialJson;
    };
    QByteArray buildRaw() const;
    void complete();

    ProviderConfig m_config;
    QMap<int, Block> m_blocks;
    QString m_model;
    QString m_stopReason;
    QString m_refusalCategory;
    int m_inputTokens = 0;
    int m_outputTokens = 0;
    int m_lastFallback = -1;
};
