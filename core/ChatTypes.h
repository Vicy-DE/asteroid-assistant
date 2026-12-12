/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMetaType>
#include <QString>

enum class ErrorKind {
    None,
    Network,
    Tls,
    Clock,
    Timeout,
    Stalled,
    StreamBroken,
    Auth,
    Permission,
    Region,
    NotFound,
    BadRequest,
    RateLimit,
    UsageLimit,
    Billing,
    Overloaded,
    Server,
    NotConfigured,
    SignInRequired,
    PlanDisabled,
    Cancelled,
    Unknown,
};

struct ChatError
{
    ErrorKind kind = ErrorKind::None;
    int httpStatus = 0;
    int retryAfter = -1;
    QString type;
    QString code;
    QString param;
    QString message;
    QString requestId;
    QString partialText;
};

struct ChatTurn
{
    QString role;      // user | assistant
    QString text;
    QByteArray raw;    // provider-native assistant content, replayed unchanged
};

struct ChatRequest
{
    QList<ChatTurn> history;
    QString userText;
    QString system;
};

struct ChatResult
{
    QString text;
    QByteArray raw;
    QString stopReason;   // end_turn | max_tokens | refusal | other
    QString refusalCategory;
    QString model;
    int inputTokens = 0;
    int outputTokens = 0;
    bool fallbackUsed = false;
};

Q_DECLARE_METATYPE(ChatError)
Q_DECLARE_METATYPE(ChatResult)

class QJsonObject;

namespace JsonSplice {
// Compact JSON of object with key set to an array whose elements are raw JSON
// texts inserted unchanged (stored provider output is replayed byte for byte).
QByteArray withRawArray(const QJsonObject &object, const QString &key, const QList<QByteArray> &elements);
// The elements of a JSON array text, without the brackets; empty if it is not an array.
QByteArray arrayContent(const QByteArray &array);
}

namespace ChatErrors {
QString kindName(ErrorKind kind);
// Builds an error from a non-2xx response. headers are lower-case names.
ChatError fromHttp(int status, const QByteArray &body, const QHash<QByteArray, QByteArray> &headers);
int parseRetryAfter(const QByteArray &value);
}
