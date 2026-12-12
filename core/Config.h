/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>

struct Secrets
{
    QString anthropicKey;
    QString openaiKey;
    QString sttKey;
};

struct ProviderConfig
{
    QString protocol;      // anthropic | openai | chatgpt
    QString baseUrl;
    QString model;
    QString effort;
    QString verbosity;
    int maxTokens = 4096;
    QString apiVersion;
    bool fallbacks = true;
    QString key;
};

struct ChatGptConfig
{
    QString apiBaseUrl;
    QString authBaseUrl;
    QString model;
    QString effort;
    QString verbosity;
    int port = 1455;
    QString appName;
    QString webFlags;
};

struct SttConfig
{
    QString baseUrl;
    QString path;
    QString model;
    QString language;
    QString languageField;  // auto | language | languages | none
    QString prompt;
    QStringList keywords;
    QString format;         // flac | wav
    QString keyChoice;      // auto | stt | openai | none
    QString key;            // resolved
    bool keyRequired = false;

    QString url() const;
    bool usable() const { return !baseUrl.isEmpty() && (!keyRequired || !key.isEmpty()); }
};

class Config
{
public:
    static Config load();
    static QString defaultText();
    static bool setValue(const QString &key, const QVariant &value);

    static Secrets loadSecrets(QString *error);
    // Merges non-empty values into secrets.conf (keys: anthropic_key, openai_key, stt_key).
    // A value of "-" removes the entry.
    static bool saveSecrets(const QMap<QString, QString> &values, QString *error);

    QString provider;
    QString language;
    QString confirm;
    int countdownMs = 2000;
    int maxRecordS = 30;
    QString micDevice;
    bool keepLastAudio = false;
    int historyTurns = 8;
    int historyKeepDays = 30;
    int historyKeepCount = 50;
    int setupPort = 8080;
    QString systemPromptFile;

    ProviderConfig anthropic;
    ProviderConfig openai;
    ChatGptConfig chatgpt;
    SttConfig stt;

    Secrets secrets;
    QString secretsError;

    QString systemPrompt() const;
    static QString defaultSystemPrompt();
};
