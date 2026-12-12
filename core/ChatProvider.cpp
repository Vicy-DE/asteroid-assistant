/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "ChatProvider.h"

#include <QNetworkAccessManager>

ChatProvider::ChatProvider(QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent)
    , m_nam(nam)
{
    qRegisterMetaType<ChatResult>();
    qRegisterMetaType<ChatError>();
    m_idle.setInterval(1000);
    connect(&m_idle, &QTimer::timeout, this, &ChatProvider::onIdle);
}

void ChatProvider::setIdleTimeout(int ms)
{
    m_idleMs = ms;
    m_idle.setInterval(qBound(20, ms / 4, 1000));
}

ChatProvider::~ChatProvider()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
    }
}

void ChatProvider::beginOffline()
{
    m_sse.reset();
    m_visible.clear();
    m_running = true;
    m_settled = false;
    resetStream();
}

void ChatProvider::feed(const QByteArray &bytes)
{
    const QList<SseEvent> events = m_sse.feed(bytes);
    for (const SseEvent &ev : events) {
        if (m_settled)
            return;
        handleEvent(ev);
    }
}

void ChatProvider::endOfStream()
{
    for (const SseEvent &ev : m_sse.finish()) {
        if (m_settled)
            return;
        handleEvent(ev);
    }
    if (!m_settled)
        handleEnd();
}

void ChatProvider::send(QNetworkRequest request, const QByteArray &body)
{
    detachReply();
    m_sse.reset();
    m_visible.clear();
    m_sslErrors.clear();
    m_headers.clear();
    m_errorBody.clear();
    m_status = 0;
    m_running = true;
    m_settled = false;
    m_errorMode = false;
    m_stalled = false;
    m_cancelled = false;
    m_gotData = false;
    resetStream();

    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_reply = m_nam->post(request, body);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, &ChatProvider::onMetaData);
    connect(m_reply, &QNetworkReply::readyRead, this, &ChatProvider::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &ChatProvider::onFinished);
    connect(m_reply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError> &errors) {
        m_sslErrors = errors;
    });
    m_lastData.start();
    m_idle.start();
}

void ChatProvider::cancel()
{
    m_cancelled = true;
    m_settled = true;
    m_running = false;
    m_idle.stop();
    detachReply();
}

void ChatProvider::detachReply()
{
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->disconnect(this);
        if (r->isRunning())
            r->abort();
        r->deleteLater();
    }
}

void ChatProvider::onMetaData()
{
    if (!m_reply || m_status)
        return;
    m_status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    for (const auto &pair : m_reply->rawHeaderPairs())
        m_headers.insert(pair.first.toLower(), pair.second);
    const QByteArray type = m_headers.value("content-type").toLower();
    if (m_status >= 300 || (m_status >= 200 && !type.contains("event-stream")))
        m_errorMode = true;
}

void ChatProvider::onReadyRead()
{
    if (!m_reply)
        return;
    if (!m_status)
        onMetaData();
    const QByteArray data = m_reply->readAll();
    if (data.isEmpty())
        return;
    if (qEnvironmentVariableIsSet("ASTEROID_ASSISTANT_DEBUG"))
        qDebug("data: %lld bytes after %lld ms", qint64(data.size()), m_lastData.elapsed());
    m_lastData.start();
    m_gotData = true;
    if (m_errorMode) {
        if (m_errorBody.size() < 65536)
            m_errorBody.append(data);
        return;
    }
    feed(data);
}

void ChatProvider::onFinished()
{
    QNetworkReply *reply = m_reply;
    if (!reply)
        return;
    if (!m_settled && reply->bytesAvailable())
        onReadyRead();
    m_idle.stop();
    const QNetworkReply::NetworkError err = reply->error();
    const QString errText = reply->errorString();
    m_reply = nullptr;
    reply->disconnect(this);
    reply->deleteLater();
    if (m_settled)
        return;
    if (!m_status)
        m_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    if (m_status >= 300 || (m_errorMode && m_status)) {
        ChatError e;
        if (m_status >= 300) {
            e = ChatErrors::fromHttp(m_status, m_errorBody, m_headers);
        } else {
            e.kind = ErrorKind::Server;
            e.httpStatus = m_status;
            e.message = QStringLiteral("Unexpected response (%1)").arg(QString::fromLatin1(m_headers.value("content-type")));
        }
        if (handleHttpError(e))
            return;
        fail(e);
        return;
    }
    if (err != QNetworkReply::NoError) {
        ChatError e;
        e.message = errText;
        if (m_stalled) {
            e.kind = ErrorKind::Stalled;
        } else if (err == QNetworkReply::OperationCanceledError) {
            e.kind = m_cancelled ? ErrorKind::Cancelled : ErrorKind::StreamBroken;
        } else if (err == QNetworkReply::SslHandshakeFailedError) {
            e.kind = ErrorKind::Tls;
            for (const QSslError &s : std::as_const(m_sslErrors)) {
                if (s.error() == QSslError::CertificateNotYetValid || s.error() == QSslError::CertificateExpired)
                    e.kind = ErrorKind::Clock;
            }
        } else if (err == QNetworkReply::TimeoutError) {
            e.kind = ErrorKind::Timeout;
        } else {
            e.kind = m_gotData ? ErrorKind::StreamBroken : ErrorKind::Network;
        }
        fail(e);
        return;
    }
    endOfStream();
}

void ChatProvider::onIdle()
{
    if (qEnvironmentVariableIsSet("ASTEROID_ASSISTANT_DEBUG"))
        qDebug("idle check: reply=%d settled=%d elapsed=%lld limit=%d", m_reply ? 1 : 0, m_settled, m_lastData.elapsed(), m_idleMs);
    if (m_reply && !m_settled && m_lastData.elapsed() >= m_idleMs) {
        m_stalled = true;
        m_reply->abort();
    }
}

void ChatProvider::handleEnd()
{
    ChatError e;
    e.kind = ErrorKind::StreamBroken;
    e.message = QStringLiteral("The answer stream ended early");
    fail(e);
}

bool ChatProvider::handleHttpError(const ChatError &)
{
    return false;
}

void ChatProvider::emitDelta(const QString &text)
{
    if (text.isEmpty())
        return;
    m_visible += text;
    emit delta(text);
}

void ChatProvider::resetVisible()
{
    m_visible.clear();
    emit textReset();
}

void ChatProvider::fail(ChatError error)
{
    if (m_settled)
        return;
    m_settled = true;
    m_running = false;
    m_idle.stop();
    if (error.partialText.isEmpty())
        error.partialText = m_visible;
    detachReply();
    emit failed(error);
}

void ChatProvider::succeed(const ChatResult &result)
{
    if (m_settled)
        return;
    m_settled = true;
    m_running = false;
    m_idle.stop();
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->disconnect(this);
        connect(r, &QNetworkReply::finished, r, &QObject::deleteLater);
        if (r->isFinished())
            r->deleteLater();
    }
    emit finished(result);
}
