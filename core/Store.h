/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatTypes.h"

#include <QList>
#include <QString>

struct TurnStats
{
    int sttMs = 0;
    int ttftMs = 0;
    int totalMs = 0;
    int inTokens = 0;
    int outTokens = 0;
};

struct ConversationInfo
{
    qint64 id = 0;
    QString title;
    qint64 created = 0;
    qint64 updated = 0;
    QString protocol;
    QString model;
    int turns = 0;
};

// Conversation history in SQLite. Turns are append-only, so provider-native
// assistant content can be replayed unchanged.
class Store
{
public:
    Store();
    ~Store();

    bool open(const QString &path, QString *error = nullptr);
    void close();
    bool isOpen() const;

    qint64 createConversation(const QString &title, const QString &protocol, const QString &model);
    bool addTurn(qint64 conversation, const QString &role, const QString &text, const QByteArray &raw,
                 const TurnStats &stats = TurnStats());
    QList<ChatTurn> turns(qint64 conversation) const;
    ConversationInfo conversation(qint64 id) const;
    QList<ConversationInfo> conversations(int limit = 100) const;
    bool deleteConversation(qint64 id);
    bool deleteAll();
    int applyRetention(int keepDays, int keepCount);

private:
    QString m_connection;
};
