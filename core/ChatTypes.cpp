/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "ChatTypes.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRandomGenerator>

#include <algorithm>

namespace JsonSplice {

QByteArray withRawArray(const QJsonObject &object, const QString &key, const QList<QByteArray> &elements)
{
    QByteArray marker;
    QByteArray out;
    do {
        marker = "\"@raw-" + QByteArray::number(QRandomGenerator::global()->generate64(), 16) + "@\"";
    } while (std::any_of(elements.cbegin(), elements.cend(), [&](const QByteArray &e) { return e.contains(marker); }));
    QJsonObject o = object;
    o.insert(key, QString::fromLatin1(marker.mid(1, marker.size() - 2)));
    out = QJsonDocument(o).toJson(QJsonDocument::Compact);
    out.replace(marker, '[' + elements.join(',') + ']');
    return out;
}

QByteArray arrayContent(const QByteArray &array)
{
    const QByteArray t = array.trimmed();
    if (!t.startsWith('[') || !t.endsWith(']') || !QJsonDocument::fromJson(t).isArray())
        return QByteArray();
    return t.mid(1, t.size() - 2).trimmed();
}

}

namespace ChatErrors {

QString kindName(ErrorKind kind)
{
    switch (kind) {
    case ErrorKind::None: return QStringLiteral("none");
    case ErrorKind::Network: return QStringLiteral("network");
    case ErrorKind::Tls: return QStringLiteral("tls");
    case ErrorKind::Clock: return QStringLiteral("clock");
    case ErrorKind::Timeout: return QStringLiteral("timeout");
    case ErrorKind::Stalled: return QStringLiteral("stalled");
    case ErrorKind::StreamBroken: return QStringLiteral("stream_broken");
    case ErrorKind::Auth: return QStringLiteral("auth");
    case ErrorKind::Permission: return QStringLiteral("permission");
    case ErrorKind::Region: return QStringLiteral("region");
    case ErrorKind::NotFound: return QStringLiteral("not_found");
    case ErrorKind::BadRequest: return QStringLiteral("bad_request");
    case ErrorKind::RateLimit: return QStringLiteral("rate_limit");
    case ErrorKind::UsageLimit: return QStringLiteral("usage_limit");
    case ErrorKind::Billing: return QStringLiteral("billing");
    case ErrorKind::Overloaded: return QStringLiteral("overloaded");
    case ErrorKind::Server: return QStringLiteral("server");
    case ErrorKind::NotConfigured: return QStringLiteral("not_configured");
    case ErrorKind::SignInRequired: return QStringLiteral("signin_required");
    case ErrorKind::PlanDisabled: return QStringLiteral("plan_disabled");
    case ErrorKind::Cancelled: return QStringLiteral("cancelled");
    case ErrorKind::Unknown: break;
    }
    return QStringLiteral("unknown");
}

int parseRetryAfter(const QByteArray &value)
{
    const QByteArray v = value.trimmed();
    if (v.isEmpty())
        return -1;
    bool ok = false;
    const double secs = v.toDouble(&ok);
    if (ok)
        return qMax(0, int(secs + 0.999));
    const QDateTime when = QDateTime::fromString(QString::fromLatin1(v), Qt::RFC2822Date);
    if (when.isValid())
        return qMax<qint64>(0, QDateTime::currentDateTimeUtc().secsTo(when));
    return -1;
}

ChatError fromHttp(int status, const QByteArray &body, const QHash<QByteArray, QByteArray> &headers)
{
    ChatError e;
    e.httpStatus = status;
    e.retryAfter = parseRetryAfter(headers.value("retry-after"));
    e.requestId = QString::fromLatin1(headers.value("request-id", headers.value("x-request-id")));

    const QJsonObject root = QJsonDocument::fromJson(body).object();
    const QJsonValue errVal = root.value(QStringLiteral("error"));
    if (errVal.isObject()) {
        const QJsonObject err = errVal.toObject();
        e.type = err.value(QStringLiteral("type")).toString();
        e.code = err.value(QStringLiteral("code")).toString();
        e.param = err.value(QStringLiteral("param")).toString();
        e.message = err.value(QStringLiteral("message")).toString();
        const QString detailCode = err.value(QStringLiteral("details")).toObject().value(QStringLiteral("error_code")).toString();
        if (e.code.isEmpty())
            e.code = detailCode;
    } else if (errVal.isString()) {
        e.code = errVal.toString();
        e.message = root.value(QStringLiteral("error_description")).toString();
    } else if (root.value(QStringLiteral("detail")).isString()) {
        e.message = root.value(QStringLiteral("detail")).toString();
    } else {
        e.message = QString::fromUtf8(body.left(200)).simplified();
    }
    if (e.requestId.isEmpty())
        e.requestId = root.value(QStringLiteral("request_id")).toString();

    const QString code = e.code;
    switch (status) {
    case 400:
    case 413:
    case 422:
        e.kind = (code == QLatin1String("model_not_found")) ? ErrorKind::NotFound : ErrorKind::BadRequest;
        break;
    case 401:
        e.kind = ErrorKind::Auth;
        break;
    case 402:
        e.kind = ErrorKind::Billing;
        break;
    case 403:
        if (code == QLatin1String("unsupported_country_region_territory"))
            e.kind = ErrorKind::Region;
        else if (code == QLatin1String("subscription_sharing_user_not_eligible"))
            e.kind = ErrorKind::PlanDisabled;
        else
            e.kind = ErrorKind::Permission;
        break;
    case 404:
        e.kind = ErrorKind::NotFound;
        break;
    case 429:
        if (code == QLatin1String("subscription_sharing_usage_limit_exceeded"))
            e.kind = ErrorKind::UsageLimit;
        else if (code == QLatin1String("insufficient_quota") || code == QLatin1String("enforced_spend_limit_reached")
                 || code == QLatin1String("credit_balance_exhausted"))
            e.kind = ErrorKind::Billing;
        else
            e.kind = ErrorKind::RateLimit;
        break;
    case 503:
    case 529:
        e.kind = ErrorKind::Overloaded;
        break;
    default:
        if (e.type == QLatin1String("overloaded_error"))
            e.kind = ErrorKind::Overloaded;
        else if (status >= 500)
            e.kind = ErrorKind::Server;
        else
            e.kind = ErrorKind::Unknown;
    }
    return e;
}

}
