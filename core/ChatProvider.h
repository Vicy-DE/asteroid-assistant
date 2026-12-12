/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatTypes.h"
#include "SseParser.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QSslError>
#include <QTimer>

class QNetworkAccessManager;

class ChatProvider : public QObject
{
    Q_OBJECT
public:
    explicit ChatProvider(QNetworkAccessManager *nam, QObject *parent = nullptr);
    ~ChatProvider() override;

    virtual QString protocol() const = 0;
    virtual void start(const ChatRequest &request) = 0;
    void cancel();
    bool isRunning() const { return m_running; }
    void setIdleTimeout(int ms);

    // Feed recorded stream bytes without a network (tests and replay).
    void beginOffline();
    void feed(const QByteArray &bytes);
    void endOfStream();

signals:
    void delta(const QString &text);
    void textReset();
    void finished(const ChatResult &result);
    void failed(const ChatError &error);

protected:
    void send(QNetworkRequest request, const QByteArray &body);
    virtual void resetStream() = 0;
    virtual void handleEvent(const SseEvent &event) = 0;
    // The HTTP stream ended before the provider saw its completion event.
    virtual void handleEnd();
    // Return true when the error was handled (for example by a retry).
    virtual bool handleHttpError(const ChatError &error);

    void emitDelta(const QString &text);
    void resetVisible();
    QString visibleText() const { return m_visible; }
    void fail(ChatError error);
    void succeed(const ChatResult &result);
    bool settled() const { return m_settled; }

    QNetworkAccessManager *m_nam;

private:
    void onMetaData();
    void onReadyRead();
    void onFinished();
    void onIdle();
    void detachReply();

    QPointer<QNetworkReply> m_reply;
    SseParser m_sse;
    QTimer m_idle;
    QElapsedTimer m_lastData;
    int m_idleMs = 30000;
    QList<QSslError> m_sslErrors;
    QHash<QByteArray, QByteArray> m_headers;
    QByteArray m_errorBody;
    QString m_visible;
    int m_status = 0;
    bool m_running = false;
    bool m_settled = false;
    bool m_errorMode = false;
    bool m_stalled = false;
    bool m_cancelled = false;
    bool m_gotData = false;
};
