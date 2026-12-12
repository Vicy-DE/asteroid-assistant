/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "OpenAiProvider.h"
#include "TokenSource.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QUrl>

OpenAiProvider::OpenAiProvider(const ProviderConfig &config, Mode mode, QNetworkAccessManager *nam, QObject *parent)
    : ChatProvider(nam, parent)
    , m_config(config)
    , m_mode(mode)
{
}

QByteArray OpenAiProvider::buildBody(const ProviderConfig &config, Mode mode, const ChatRequest &request)
{
    auto compact = [](const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); };
    auto message = [&compact](const QString &role, const QString &partType, const QString &text) {
        QJsonObject part{{QStringLiteral("type"), partType}, {QStringLiteral("text"), text}};
        if (partType == QLatin1String("output_text"))
            part.insert(QStringLiteral("annotations"), QJsonArray());
        return compact(QJsonObject{{QStringLiteral("type"), QStringLiteral("message")},
                                   {QStringLiteral("role"), role},
                                   {QStringLiteral("content"), QJsonArray{part}}});
    };
    QList<QByteArray> input;
    for (const ChatTurn &turn : request.history) {
        if (turn.role == QLatin1String("assistant")) {
            // Every output item of the earlier response, as it came back.
            const QByteArray items = JsonSplice::arrayContent(turn.raw);
            input << (items.isEmpty() ? message(QStringLiteral("assistant"), QStringLiteral("output_text"), turn.text) : items);
        } else {
            input << message(QStringLiteral("user"), QStringLiteral("input_text"), turn.text);
        }
    }
    input << message(QStringLiteral("user"), QStringLiteral("input_text"), request.userText);

    QJsonObject body;
    body.insert(QStringLiteral("model"), config.model);
    if (!request.system.isEmpty())
        body.insert(QStringLiteral("instructions"), request.system);
    body.insert(QStringLiteral("stream"), true);
    body.insert(QStringLiteral("store"), false);
    if (!config.effort.isEmpty())
        body.insert(QStringLiteral("reasoning"), QJsonObject{{QStringLiteral("effort"), config.effort}});
    if (!config.verbosity.isEmpty())
        body.insert(QStringLiteral("text"), QJsonObject{{QStringLiteral("verbosity"), config.verbosity}});
    // The ChatGPT plan route rejects max_output_tokens.
    if (mode == ApiKey && config.maxTokens > 0)
        body.insert(QStringLiteral("max_output_tokens"), config.maxTokens);
    return JsonSplice::withRawArray(body, QStringLiteral("input"), input);
}

QNetworkRequest OpenAiProvider::buildRequest(const ProviderConfig &config, const QString &bearer)
{
    QNetworkRequest req(QUrl(config.baseUrl + QStringLiteral("/responses")));
    req.setRawHeader("authorization", "Bearer " + bearer.toUtf8());
    req.setRawHeader("content-type", "application/json");
    req.setRawHeader("accept", "text/event-stream");
    return req;
}

void OpenAiProvider::start(const ChatRequest &request)
{
    m_body = buildBody(m_config, m_mode, request);
    m_authRetried = false;
    if (m_mode == ApiKey) {
        if (m_config.key.isEmpty()) {
            ChatError e;
            e.kind = ErrorKind::NotConfigured;
            e.message = QStringLiteral("No OpenAI API key");
            beginOffline();
            QTimer::singleShot(0, this, [this, e] { fail(e); });
            return;
        }
        send(buildRequest(m_config, m_config.key), m_body);
        return;
    }
    sendWithToken(false);
}

void OpenAiProvider::sendWithToken(bool forceRefresh)
{
    if (!m_tokens) {
        ChatError e;
        e.kind = ErrorKind::SignInRequired;
        beginOffline();
        QTimer::singleShot(0, this, [this, e] { fail(e); });
        return;
    }
    beginOffline();
    m_tokens->withToken(this, forceRefresh, [this](const QString &token, const ChatError &error) {
        if (settled())
            return;
        if (token.isEmpty()) {
            fail(error);
            return;
        }
        send(buildRequest(m_config, token), m_body);
    });
}

bool OpenAiProvider::handleHttpError(const ChatError &error)
{
    if (m_mode == ChatGpt && error.httpStatus == 401 && !m_authRetried) {
        m_authRetried = true;
        sendWithToken(true);
        return true;
    }
    return false;
}

void OpenAiProvider::resetStream()
{
    m_items = QJsonArray();
    m_model.clear();
    m_refusal.clear();
}

ErrorKind OpenAiProvider::kindForCode(const QString &code)
{
    if (code == QLatin1String("rate_limit_exceeded"))
        return ErrorKind::RateLimit;
    if (code == QLatin1String("subscription_sharing_usage_limit_exceeded"))
        return ErrorKind::UsageLimit;
    if (code == QLatin1String("subscription_sharing_usage_unavailable") || code == QLatin1String("subscription_sharing_user_unavailable")
        || code == QLatin1String("server_is_overloaded"))
        return ErrorKind::Overloaded;
    if (code == QLatin1String("subscription_sharing_user_not_eligible"))
        return ErrorKind::PlanDisabled;
    if (code == QLatin1String("subscription_sharing_invalid_user"))
        return ErrorKind::SignInRequired;
    if (code == QLatin1String("insufficient_quota"))
        return ErrorKind::Billing;
    if (code == QLatin1String("invalid_prompt") || code == QLatin1String("subscription_sharing_unsupported_capability"))
        return ErrorKind::BadRequest;
    if (code == QLatin1String("model_not_found"))
        return ErrorKind::NotFound;
    return ErrorKind::Server;
}

void OpenAiProvider::handleEvent(const SseEvent &event)
{
    if (event.data.trimmed() == "[DONE]") {
        if (!settled())
            handleEnd();
        return;
    }
    const QJsonObject obj = QJsonDocument::fromJson(event.data).object();
    QString type = obj.value(QStringLiteral("type")).toString();
    if (type.isEmpty())
        type = QString::fromUtf8(event.event);

    if (type == QLatin1String("response.output_text.delta")) {
        emitDelta(obj.value(QStringLiteral("delta")).toString());
    } else if (type == QLatin1String("response.refusal.delta")) {
        m_refusal += obj.value(QStringLiteral("delta")).toString();
    } else if (type == QLatin1String("response.output_item.done")) {
        m_items.append(obj.value(QStringLiteral("item")));
    } else if (type == QLatin1String("response.created") || type == QLatin1String("response.in_progress")) {
        m_model = obj.value(QStringLiteral("response")).toObject().value(QStringLiteral("model")).toString(m_model);
    } else if (type == QLatin1String("response.completed")) {
        complete(obj.value(QStringLiteral("response")).toObject(), QStringLiteral("end_turn"));
    } else if (type == QLatin1String("response.incomplete")) {
        const QJsonObject resp = obj.value(QStringLiteral("response")).toObject();
        const QString reason = resp.value(QStringLiteral("incomplete_details")).toObject().value(QStringLiteral("reason")).toString();
        QString stop = QStringLiteral("other");
        if (reason == QLatin1String("max_output_tokens"))
            stop = QStringLiteral("max_tokens");
        else if (reason == QLatin1String("content_filter"))
            stop = QStringLiteral("refusal");
        complete(resp, stop);
    } else if (type == QLatin1String("response.failed")) {
        const QJsonObject err = obj.value(QStringLiteral("response")).toObject().value(QStringLiteral("error")).toObject();
        ChatError e;
        e.code = err.value(QStringLiteral("code")).toString();
        e.message = err.value(QStringLiteral("message")).toString();
        e.param = err.value(QStringLiteral("param")).toString();
        e.kind = kindForCode(e.code);
        fail(e);
    } else if (type == QLatin1String("error")) {
        QJsonObject err = obj.value(QStringLiteral("error")).toObject();
        if (err.isEmpty())
            err = obj;
        ChatError e;
        e.code = err.value(QStringLiteral("code")).toString();
        e.type = err.value(QStringLiteral("type")).toString();
        e.message = err.value(QStringLiteral("message")).toString();
        e.param = err.value(QStringLiteral("param")).toString();
        e.kind = kindForCode(e.code.isEmpty() ? e.type : e.code);
        fail(e);
    }
}

void OpenAiProvider::complete(const QJsonObject &response, const QString &stopReason)
{
    ChatResult r;
    r.text = visibleText();
    r.model = response.value(QStringLiteral("model")).toString(m_model);
    const QJsonObject usage = response.value(QStringLiteral("usage")).toObject();
    r.inputTokens = usage.value(QStringLiteral("input_tokens")).toInt();
    r.outputTokens = usage.value(QStringLiteral("output_tokens")).toInt();
    r.stopReason = stopReason;
    if (r.text.isEmpty() && !m_refusal.isEmpty()) {
        r.stopReason = QStringLiteral("refusal");
        r.refusalCategory = m_refusal;
    }
    if (r.stopReason != QLatin1String("refusal")) {
        QJsonArray output = response.value(QStringLiteral("output")).toArray();
        if (output.isEmpty())
            output = m_items;
        r.raw = QJsonDocument(output).toJson(QJsonDocument::Compact);
    }
    succeed(r);
}
