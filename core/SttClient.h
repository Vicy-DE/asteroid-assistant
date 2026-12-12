/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatTypes.h"
#include "Config.h"

#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;

// Speech to text through an OpenAI-compatible /audio/transcriptions endpoint.
class SttClient : public QObject
{
    Q_OBJECT
public:
    SttClient(const SttConfig &config, QNetworkAccessManager *nam, QObject *parent = nullptr);
    ~SttClient() override;

    void transcribe(const QByteArray &audio, const QString &mimeType, const QString &fileName);
    void cancel();
    bool isRunning() const { return m_reply; }

    // Which language field to send for this config: "", "language" or "languages[]".
    static QString languageField(const SttConfig &config);
    static QString parseText(const QByteArray &body, QString *language);

signals:
    void finished(const QString &text, const QString &language);
    void failed(const ChatError &error);

private:
    SttConfig m_config;
    QNetworkAccessManager *m_nam;
    QPointer<QNetworkReply> m_reply;
};
