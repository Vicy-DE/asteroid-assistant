/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>

class QTcpServer;
class QTcpSocket;

// A short-lived HTTP page on the watch's network interfaces where a phone
// browser can enter API keys. Protected by a 6-digit PIN shown on the watch;
// stops after a successful save, after 5 wrong PINs or after a timeout.
class SetupServer : public QObject
{
    Q_OBJECT
public:
    explicit SetupServer(QObject *parent = nullptr);
    ~SetupServer() override;

    bool start(quint16 port, int lifetimeSeconds, QString *error);
    void stop(const QString &reason = QStringLiteral("closed"));
    bool isRunning() const { return m_server; }
    QString pin() const { return m_pin; }
    quint16 port() const { return m_port; }
    QStringList urls() const;
    int remainingSeconds() const;
    int failedAttempts() const { return m_failures; }

    static const int maxFailures = 5;

signals:
    void saved(const QStringList &items);
    void stopped(const QString &reason);
    void attempted(bool pinOk);

private:
    void onConnection();
    void onData(QTcpSocket *socket);
    void respond(QTcpSocket *socket, const QByteArray &status, const QString &html);
    QString formPage(const QString &message = QString()) const;
    QString handlePost(const QByteArray &body, bool *done);

    QTcpServer *m_server = nullptr;
    QTimer m_lifetime;
    QElapsedTimer m_started;
    int m_lifetimeMs = 0;
    QString m_pin;
    quint16 m_port = 0;
    int m_failures = 0;
};
