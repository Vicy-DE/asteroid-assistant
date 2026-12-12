/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Store.h"
#include "TestUtil.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>

class TestStore : public QObject
{
    Q_OBJECT
private slots:
    void turnsAreAppendOnlyAndReplayed()
    {
        QTemporaryDir dir;
        Store s;
        QVERIFY(s.open(dir.path() + "/h.db"));
        const qint64 id = s.createConversation("Frage", "anthropic", "claude-opus-5-5");
        QVERIFY(id > 0);
        const QByteArray raw = R"([{"type":"thinking","thinking":"","signature":"abc"},{"type":"text","text":"Ä"}])";
        QVERIFY(s.addTurn(id, "user", "Frage", "[ctx]\nFrage"));
        QVERIFY(s.addTurn(id, "assistant", "Ä", raw));
        const QList<ChatTurn> t = s.turns(id);
        QCOMPARE(t.size(), 2);
        QCOMPARE(t[0].role, QStringLiteral("user"));
        QCOMPARE(t[0].raw, QByteArray("[ctx]\nFrage"));
        QCOMPARE(t[1].raw, raw);
        const ConversationInfo info = s.conversation(id);
        QCOMPARE(info.turns, 2);
        QCOMPARE(info.protocol, QStringLiteral("anthropic"));
    }

    void retentionAndCascade()
    {
        QTemporaryDir dir;
        Store s;
        QVERIFY(s.open(dir.path() + "/h.db"));
        QList<qint64> ids;
        for (int i = 0; i < 5; ++i) {
            ids << s.createConversation(QString::number(i), "openai", "m");
            s.addTurn(ids.last(), "user", "q", QByteArray());
        }
        QCOMPARE(s.conversations().size(), 5);
        QCOMPARE(s.applyRetention(30, 3), 2);
        QCOMPARE(s.conversations().size(), 3);
        QVERIFY(s.turns(ids[0]).isEmpty());
        QVERIFY(s.deleteConversation(ids[4]));
        QCOMPARE(s.conversations().size(), 2);
        QVERIFY(s.turns(ids[4]).isEmpty());
        {
            QSqlQuery q(QSqlDatabase::database(QStringLiteral("assistant-store-2")));
            q.exec("UPDATE conversation SET updated = 1");
        }
        QCOMPARE(s.applyRetention(30, 50), 2);
        QCOMPARE(s.conversations().size(), 0);
    }

    void deleteAll()
    {
        QTemporaryDir dir;
        Store s;
        QVERIFY(s.open(dir.path() + "/h.db"));
        const qint64 id = s.createConversation("x", "chatgpt", "m");
        s.addTurn(id, "user", "q", QByteArray());
        QVERIFY(s.deleteAll());
        QCOMPARE(s.conversations().size(), 0);
        QVERIFY(s.turns(id).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestStore)
#include "tst_store.moc"
