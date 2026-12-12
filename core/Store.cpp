/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Store.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

static int s_counter = 0;

Store::Store()
    : m_connection(QStringLiteral("assistant-store-%1").arg(++s_counter))
{
}

Store::~Store()
{
    close();
}

bool Store::isOpen() const
{
    return QSqlDatabase::contains(m_connection) && QSqlDatabase::database(m_connection, false).isOpen();
}

bool Store::open(const QString &path, QString *error)
{
    close();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    db.setDatabaseName(path);
    if (!db.open()) {
        if (error) *error = db.lastError().text();
        return false;
    }
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
    q.exec(QStringLiteral("PRAGMA journal_mode = WAL"));
    q.exec(QStringLiteral("PRAGMA user_version"));
    const int version = q.next() ? q.value(0).toInt() : 0;
    if (version < 1) {
        const char *schema[] = {
            "CREATE TABLE IF NOT EXISTS conversation ("
            " id INTEGER PRIMARY KEY, created INTEGER, updated INTEGER,"
            " title TEXT, protocol TEXT, model TEXT)",
            "CREATE TABLE IF NOT EXISTS turn ("
            " id INTEGER PRIMARY KEY,"
            " conversation INTEGER REFERENCES conversation(id) ON DELETE CASCADE,"
            " role TEXT, text TEXT, raw TEXT,"
            " stt_ms INTEGER, ttft_ms INTEGER, total_ms INTEGER,"
            " in_tokens INTEGER, out_tokens INTEGER, created INTEGER)",
            "CREATE INDEX IF NOT EXISTS turn_conversation ON turn(conversation)",
            "PRAGMA user_version = 1",
        };
        for (const char *sql : schema) {
            if (!q.exec(QString::fromLatin1(sql))) {
                if (error) *error = q.lastError().text();
                return false;
            }
        }
    }
    return true;
}

void Store::close()
{
    if (QSqlDatabase::contains(m_connection)) {
        {
            QSqlDatabase db = QSqlDatabase::database(m_connection, false);
            db.close();
        }
        QSqlDatabase::removeDatabase(m_connection);
    }
}

qint64 Store::createConversation(const QString &title, const QString &protocol, const QString &model)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    q.prepare(QStringLiteral("INSERT INTO conversation (created, updated, title, protocol, model) VALUES (?, ?, ?, ?, ?)"));
    q.addBindValue(now);
    q.addBindValue(now);
    q.addBindValue(title);
    q.addBindValue(protocol);
    q.addBindValue(model);
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

bool Store::addTurn(qint64 conversation, const QString &role, const QString &text, const QByteArray &raw, const TurnStats &stats)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    q.prepare(QStringLiteral("INSERT INTO turn (conversation, role, text, raw, stt_ms, ttft_ms, total_ms, in_tokens, out_tokens, created)"
                             " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(conversation);
    q.addBindValue(role);
    q.addBindValue(text);
    q.addBindValue(raw.isEmpty() ? QVariant() : QVariant(QString::fromUtf8(raw)));
    q.addBindValue(stats.sttMs);
    q.addBindValue(stats.ttftMs);
    q.addBindValue(stats.totalMs);
    q.addBindValue(stats.inTokens);
    q.addBindValue(stats.outTokens);
    q.addBindValue(now);
    if (!q.exec())
        return false;
    QSqlQuery u(db);
    u.prepare(QStringLiteral("UPDATE conversation SET updated = ? WHERE id = ?"));
    u.addBindValue(now);
    u.addBindValue(conversation);
    return u.exec();
}

QList<ChatTurn> Store::turns(qint64 conversation) const
{
    QList<ChatTurn> out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT role, text, raw FROM turn WHERE conversation = ? ORDER BY id"));
    q.addBindValue(conversation);
    if (!q.exec())
        return out;
    while (q.next()) {
        ChatTurn t;
        t.role = q.value(0).toString();
        t.text = q.value(1).toString();
        t.raw = q.value(2).toString().toUtf8();
        out.append(t);
    }
    return out;
}

static ConversationInfo readInfo(const QSqlQuery &q)
{
    ConversationInfo c;
    c.id = q.value(0).toLongLong();
    c.title = q.value(1).toString();
    c.created = q.value(2).toLongLong();
    c.updated = q.value(3).toLongLong();
    c.protocol = q.value(4).toString();
    c.model = q.value(5).toString();
    c.turns = q.value(6).toInt();
    return c;
}

static const char kInfoSelect[] =
    "SELECT c.id, c.title, c.created, c.updated, c.protocol, c.model,"
    " (SELECT COUNT(*) FROM turn t WHERE t.conversation = c.id) FROM conversation c";

ConversationInfo Store::conversation(qint64 id) const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kInfoSelect) + QStringLiteral(" WHERE c.id = ?"));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return readInfo(q);
    return ConversationInfo();
}

QList<ConversationInfo> Store::conversations(int limit) const
{
    QList<ConversationInfo> out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kInfoSelect) + QStringLiteral(" ORDER BY c.updated DESC, c.id DESC LIMIT ?"));
    q.addBindValue(limit);
    if (!q.exec())
        return out;
    while (q.next())
        out.append(readInfo(q));
    return out;
}

bool Store::deleteConversation(qint64 id)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM conversation WHERE id = ?"));
    q.addBindValue(id);
    return q.exec();
}

bool Store::deleteAll()
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    const bool ok = q.exec(QStringLiteral("DELETE FROM turn")) && q.exec(QStringLiteral("DELETE FROM conversation"));
    q.exec(QStringLiteral("VACUUM"));
    return ok;
}

int Store::applyRetention(int keepDays, int keepCount)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    const qint64 cutoff = QDateTime::currentSecsSinceEpoch() - qint64(keepDays) * 86400;
    int removed = 0;
    q.prepare(QStringLiteral("DELETE FROM conversation WHERE updated < ?"));
    q.addBindValue(cutoff);
    if (q.exec())
        removed += q.numRowsAffected();
    QSqlQuery k(db);
    k.prepare(QStringLiteral("DELETE FROM conversation WHERE id NOT IN"
                             " (SELECT id FROM conversation ORDER BY updated DESC, id DESC LIMIT ?)"));
    k.addBindValue(keepCount);
    if (k.exec())
        removed += k.numRowsAffected();
    return removed;
}
