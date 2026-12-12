/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "SttClient.h"

#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSslError>
#include <QTimer>
#include <QUrl>

SttClient::SttClient(const SttConfig &config, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_nam(nam)
{
    qRegisterMetaType<ChatError>();
}

SttClient::~SttClient()
{
    cancel();
}

QString SttClient::languageField(const SttConfig &config)
{
    if (config.language.isEmpty() || config.language == QLatin1String("auto"))
        return QString();
    if (config.languageField == QLatin1String("none"))
        return QString();
    if (config.languageField == QLatin1String("language"))
        return QStringLiteral("language");
    if (config.languageField == QLatin1String("languages"))
        return QStringLiteral("languages[]");
    return config.model.startsWith(QLatin1String("gpt-transcribe")) ? QStringLiteral("languages[]") : QStringLiteral("language");
}

QString SttClient::parseText(const QByteArray &body, QString *language)
{
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject())
        return QString::fromUtf8(body).trimmed();
    const QJsonObject o = doc.object();
    if (language) {
        const QJsonArray langs = o.value(QStringLiteral("languages")).toArray();
        *language = langs.isEmpty() ? o.value(QStringLiteral("language")).toString()
                                    : langs.first().toObject().value(QStringLiteral("code")).toString();
    }
    return o.value(QStringLiteral("text")).toString().trimmed();
}

static QHttpPart textPart(const QString &name, const QString &value)
{
    QHttpPart p;
    p.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"%1\"").arg(name));
    p.setBody(value.toUtf8());
    return p;
}

void SttClient::transcribe(const QByteArray &audio, const QString &mimeType, const QString &fileName)
{
    cancel();
    if (m_config.baseUrl.isEmpty() || (m_config.keyRequired && m_config.key.isEmpty())) {
        ChatError e;
        e.kind = ErrorKind::NotConfigured;
        e.message = QStringLiteral("Speech to text is not set up");
        QTimer::singleShot(0, this, [this, e] { emit failed(e); });
        return;
    }
    auto *multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart file;
    file.setHeader(QNetworkRequest::ContentDispositionHeader,
                   QStringLiteral("form-data; name=\"file\"; filename=\"%1\"").arg(fileName));
    file.setHeader(QNetworkRequest::ContentTypeHeader, mimeType);
    file.setBody(audio);
    multi->append(file);
    if (!m_config.model.isEmpty())
        multi->append(textPart(QStringLiteral("model"), m_config.model));
    multi->append(textPart(QStringLiteral("response_format"), QStringLiteral("json")));
    const QString field = languageField(m_config);
    if (!field.isEmpty())
        multi->append(textPart(field, m_config.language));
    if (!m_config.prompt.isEmpty())
        multi->append(textPart(QStringLiteral("prompt"), m_config.prompt));
    for (const QString &k : m_config.keywords)
        multi->append(textPart(QStringLiteral("keywords[]"), k));

    QNetworkRequest req{QUrl(m_config.url())};
    if (!m_config.key.isEmpty())
        req.setRawHeader("authorization", "Bearer " + m_config.key.toUtf8());
    req.setRawHeader("accept", "application/json");
    req.setTransferTimeout(30000);
    m_reply = m_nam->post(req, multi);
    multi->setParent(m_reply);
    QNetworkReply *reply = m_reply;
    auto sslErrors = std::make_shared<QList<QSslError>>();
    connect(reply, &QNetworkReply::sslErrors, this, [sslErrors](const QList<QSslError> &e) { *sslErrors = e; });
    connect(reply, &QNetworkReply::finished, this, [this, reply, sslErrors] {
        reply->deleteLater();
        if (m_reply != reply)
            return;
        m_reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        if (status >= 200 && status < 300) {
            QString lang;
            emit finished(parseText(body, &lang), lang);
            return;
        }
        ChatError e;
        if (status) {
            QHash<QByteArray, QByteArray> headers;
            for (const auto &h : reply->rawHeaderPairs())
                headers.insert(h.first.toLower(), h.second);
            e = ChatErrors::fromHttp(status, body, headers);
        } else {
            e.message = reply->errorString();
            switch (reply->error()) {
            case QNetworkReply::SslHandshakeFailedError:
                e.kind = ErrorKind::Tls;
                for (const QSslError &s : std::as_const(*sslErrors))
                    if (s.error() == QSslError::CertificateNotYetValid || s.error() == QSslError::CertificateExpired)
                        e.kind = ErrorKind::Clock;
                break;
            case QNetworkReply::TimeoutError:
            case QNetworkReply::OperationCanceledError:
                e.kind = ErrorKind::Timeout;
                break;
            default:
                e.kind = ErrorKind::Network;
            }
        }
        emit failed(e);
    });
}

void SttClient::cancel()
{
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
}
