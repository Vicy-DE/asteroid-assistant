/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "AnthropicProvider.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QUrl>

static const char kFallbackBeta[] = "server-side-fallback-2026-07-01";

AnthropicProvider::AnthropicProvider(const ProviderConfig &config, QNetworkAccessManager *nam, QObject *parent)
    : ChatProvider(nam, parent)
    , m_config(config)
{
}

bool AnthropicProvider::useFallbacks(const ProviderConfig &config)
{
    // Claude Haiku 5.5 has no server-side fallback.
    return config.fallbacks && !config.model.contains(QLatin1String("haiku"));
}

QByteArray AnthropicProvider::buildBody(const ProviderConfig &config, const ChatRequest &request)
{
    auto compact = [](const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); };
    QList<QByteArray> messages;
    for (const ChatTurn &turn : request.history) {
        if (turn.role == QLatin1String("assistant")) {
            if (!JsonSplice::arrayContent(turn.raw).isEmpty()) {
                messages << QByteArray("{\"role\":\"assistant\",\"content\":") + turn.raw.trimmed() + '}';
            } else {
                QJsonObject text{{QStringLiteral("type"), QStringLiteral("text")}, {QStringLiteral("text"), turn.text}};
                messages << compact(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")},
                                                {QStringLiteral("content"), QJsonArray{text}}});
            }
        } else {
            messages << compact(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), turn.text}});
        }
    }
    messages << compact(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), request.userText}});

    QJsonObject body;
    body.insert(QStringLiteral("model"), config.model);
    body.insert(QStringLiteral("max_tokens"), config.maxTokens);
    body.insert(QStringLiteral("stream"), true);
    if (!request.system.isEmpty())
        body.insert(QStringLiteral("system"), request.system);
    if (!config.effort.isEmpty())
        body.insert(QStringLiteral("output_config"), QJsonObject{{QStringLiteral("effort"), config.effort}});
    if (useFallbacks(config))
        body.insert(QStringLiteral("fallbacks"), QStringLiteral("default"));
    return JsonSplice::withRawArray(body, QStringLiteral("messages"), messages);
}

QNetworkRequest AnthropicProvider::buildRequest(const ProviderConfig &config)
{
    QNetworkRequest req(QUrl(config.baseUrl + QStringLiteral("/v1/messages")));
    req.setRawHeader("x-api-key", config.key.toUtf8());
    req.setRawHeader("anthropic-version", config.apiVersion.toUtf8());
    req.setRawHeader("content-type", "application/json");
    req.setRawHeader("accept", "text/event-stream");
    if (useFallbacks(config))
        req.setRawHeader("anthropic-beta", kFallbackBeta);
    return req;
}

void AnthropicProvider::start(const ChatRequest &request)
{
    if (m_config.key.isEmpty()) {
        ChatError e;
        e.kind = ErrorKind::NotConfigured;
        e.message = QStringLiteral("No Claude API key");
        beginOffline();
        QTimer::singleShot(0, this, [this, e] { fail(e); });
        return;
    }
    send(buildRequest(m_config), buildBody(m_config, request));
}

void AnthropicProvider::resetStream()
{
    m_blocks.clear();
    m_model.clear();
    m_stopReason.clear();
    m_refusalCategory.clear();
    m_inputTokens = 0;
    m_outputTokens = 0;
    m_lastFallback = -1;
}

static ErrorKind kindForType(const QString &type)
{
    if (type == QLatin1String("overloaded_error"))
        return ErrorKind::Overloaded;
    if (type == QLatin1String("rate_limit_error"))
        return ErrorKind::RateLimit;
    if (type == QLatin1String("authentication_error"))
        return ErrorKind::Auth;
    if (type == QLatin1String("permission_error"))
        return ErrorKind::Permission;
    if (type == QLatin1String("invalid_request_error"))
        return ErrorKind::BadRequest;
    if (type == QLatin1String("not_found_error"))
        return ErrorKind::NotFound;
    if (type == QLatin1String("billing_error"))
        return ErrorKind::Billing;
    return ErrorKind::Server;
}

void AnthropicProvider::handleEvent(const SseEvent &event)
{
    const QJsonObject obj = QJsonDocument::fromJson(event.data).object();
    QString type = obj.value(QStringLiteral("type")).toString();
    if (type.isEmpty())
        type = QString::fromUtf8(event.event);

    if (type == QLatin1String("content_block_delta")) {
        const int index = obj.value(QStringLiteral("index")).toInt();
        const QJsonObject d = obj.value(QStringLiteral("delta")).toObject();
        const QString dtype = d.value(QStringLiteral("type")).toString();
        Block &b = m_blocks[index];
        if (dtype == QLatin1String("text_delta")) {
            const QString t = d.value(QStringLiteral("text")).toString();
            b.text += t;
            if (index > m_lastFallback)
                emitDelta(t);
        } else if (dtype == QLatin1String("thinking_delta")) {
            b.thinking += d.value(QStringLiteral("thinking")).toString();
        } else if (dtype == QLatin1String("signature_delta")) {
            b.signature += d.value(QStringLiteral("signature")).toString();
        } else if (dtype == QLatin1String("input_json_delta")) {
            b.partialJson += d.value(QStringLiteral("partial_json")).toString().toUtf8();
        }
    } else if (type == QLatin1String("content_block_start")) {
        const int index = obj.value(QStringLiteral("index")).toInt();
        Block b;
        b.object = obj.value(QStringLiteral("content_block")).toObject();
        const QString btype = b.object.value(QStringLiteral("type")).toString();
        b.text = b.object.value(QStringLiteral("text")).toString();
        b.thinking = b.object.value(QStringLiteral("thinking")).toString();
        b.signature = b.object.value(QStringLiteral("signature")).toString();
        m_blocks.insert(index, b);
        if (btype == QLatin1String("fallback")) {
            m_lastFallback = index;
            resetVisible();
        } else if (btype == QLatin1String("text") && !b.text.isEmpty()) {
            emitDelta(b.text);
        }
    } else if (type == QLatin1String("message_start")) {
        const QJsonObject msg = obj.value(QStringLiteral("message")).toObject();
        m_model = msg.value(QStringLiteral("model")).toString();
        m_inputTokens = msg.value(QStringLiteral("usage")).toObject().value(QStringLiteral("input_tokens")).toInt();
    } else if (type == QLatin1String("message_delta")) {
        const QJsonObject d = obj.value(QStringLiteral("delta")).toObject();
        if (d.value(QStringLiteral("stop_reason")).isString())
            m_stopReason = d.value(QStringLiteral("stop_reason")).toString();
        const QJsonValue details = d.value(QStringLiteral("stop_details"));
        if (details.isObject())
            m_refusalCategory = details.toObject().value(QStringLiteral("category")).toString();
        const QJsonObject usage = obj.value(QStringLiteral("usage")).toObject();
        if (usage.contains(QStringLiteral("output_tokens")))
            m_outputTokens = usage.value(QStringLiteral("output_tokens")).toInt();
        if (usage.contains(QStringLiteral("input_tokens")))
            m_inputTokens = usage.value(QStringLiteral("input_tokens")).toInt();
    } else if (type == QLatin1String("message_stop")) {
        complete();
    } else if (type == QLatin1String("error")) {
        const QJsonObject err = obj.value(QStringLiteral("error")).toObject();
        ChatError e;
        e.type = err.value(QStringLiteral("type")).toString();
        e.message = err.value(QStringLiteral("message")).toString();
        e.requestId = obj.value(QStringLiteral("request_id")).toString();
        e.kind = kindForType(e.type);
        fail(e);
    }
}

QByteArray AnthropicProvider::buildRaw() const
{
    QJsonArray content;
    for (auto it = m_blocks.cbegin(); it != m_blocks.cend(); ++it) {
        const Block &b = it.value();
        QJsonObject o = b.object;
        const QString type = o.value(QStringLiteral("type")).toString();
        // After a fallback, the turn is echoed without the reasoning that came before the switch.
        if (it.key() < m_lastFallback && type != QLatin1String("text") && type != QLatin1String("fallback"))
            continue;
        if (type == QLatin1String("text")) {
            o.insert(QStringLiteral("text"), b.text);
        } else if (type == QLatin1String("thinking")) {
            o.insert(QStringLiteral("thinking"), b.thinking);
            o.insert(QStringLiteral("signature"), b.signature);
        } else if (!b.partialJson.isEmpty()) {
            o.insert(QStringLiteral("input"), QJsonDocument::fromJson(b.partialJson).object());
        }
        content.append(o);
    }
    return QJsonDocument(content).toJson(QJsonDocument::Compact);
}

void AnthropicProvider::complete()
{
    ChatResult r;
    r.text = visibleText();
    r.model = m_model;
    r.inputTokens = m_inputTokens;
    r.outputTokens = m_outputTokens;
    r.fallbackUsed = m_lastFallback >= 0;
    r.refusalCategory = m_refusalCategory;
    if (m_stopReason == QLatin1String("refusal"))
        r.stopReason = QStringLiteral("refusal");
    else if (m_stopReason == QLatin1String("max_tokens") || m_stopReason == QLatin1String("model_context_window_exceeded"))
        r.stopReason = QStringLiteral("max_tokens");
    else if (m_stopReason.isEmpty() || m_stopReason == QLatin1String("end_turn") || m_stopReason == QLatin1String("stop_sequence"))
        r.stopReason = QStringLiteral("end_turn");
    else
        r.stopReason = m_stopReason;
    if (r.stopReason != QLatin1String("refusal"))
        r.raw = buildRaw();
    succeed(r);
}
