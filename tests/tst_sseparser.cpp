/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "SseParser.h"
#include "TestUtil.h"

#include <QtTest>

class TestSseParser : public QObject
{
    Q_OBJECT

    static QList<SseEvent> parseWhole(const QByteArray &data)
    {
        SseParser p;
        QList<SseEvent> ev = p.feed(data);
        ev += p.finish();
        return ev;
    }

    static QList<SseEvent> parseSplit(const QByteArray &data, int at)
    {
        SseParser p;
        QList<SseEvent> ev = p.feed(data.left(at));
        ev += p.feed(data.mid(at));
        ev += p.finish();
        return ev;
    }

    static bool same(const QList<SseEvent> &a, const QList<SseEvent> &b)
    {
        if (a.size() != b.size())
            return false;
        for (int i = 0; i < a.size(); ++i)
            if (a[i].event != b[i].event || a[i].data != b[i].data || a[i].id != b[i].id)
                return false;
        return true;
    }

private slots:
    void basicEvents()
    {
        const QList<SseEvent> ev = parseWhole("event: a\ndata: 1\n\nid: 7\ndata: x\ndata: y\n\n");
        QCOMPARE(ev.size(), 2);
        QCOMPARE(ev[0].event, QByteArray("a"));
        QCOMPARE(ev[0].data, QByteArray("1"));
        QCOMPARE(ev[1].event, QByteArray());
        QCOMPARE(ev[1].data, QByteArray("x\ny"));
        QCOMPARE(ev[1].id, QByteArray("7"));
    }

    void commentsAndFields()
    {
        const QList<SseEvent> ev = parseWhole(": keepalive\n\ndata:no-space\nretry: 100\nunknown: x\n\nevent: only-event\n\n");
        QCOMPARE(ev.size(), 1);
        QCOMPARE(ev[0].data, QByteArray("no-space"));
    }

    void lineEndings_data()
    {
        QTest::addColumn<QByteArray>("separator");
        QTest::newRow("lf") << QByteArray("\n");
        QTest::newRow("crlf") << QByteArray("\r\n");
        QTest::newRow("cr") << QByteArray("\r");
    }

    void lineEndings()
    {
        QFETCH(QByteArray, separator);
        QByteArray data = readData(QStringLiteral("anthropic-basic.sse"));
        const QList<SseEvent> reference = parseWhole(data);
        data.replace("\n", separator);
        QVERIFY(same(parseWhole(data), reference));
        for (int i = 0; i <= data.size(); ++i)
            QVERIFY2(same(parseSplit(data, i), reference), qPrintable(QStringLiteral("split at %1").arg(i)));
    }

    void everySplitOfEveryStream_data()
    {
        QTest::addColumn<QString>("file");
        for (const char *f : {"anthropic-basic.sse", "anthropic-fallback.sse", "openai-basic.sse", "openai-incomplete.sse"})
            QTest::newRow(f) << QString::fromLatin1(f);
    }

    void everySplitOfEveryStream()
    {
        QFETCH(QString, file);
        const QByteArray data = readData(file);
        const QList<SseEvent> reference = parseWhole(data);
        QVERIFY(reference.size() >= 3);
        for (int i = 0; i <= data.size(); ++i)
            QVERIFY(same(parseSplit(data, i), reference));
        SseParser p;
        QList<SseEvent> bytewise;
        for (char c : data)
            bytewise += p.feed(QByteArray(1, c));
        bytewise += p.finish();
        QVERIFY(same(bytewise, reference));
    }

    void utf8SplitAcrossReads()
    {
        const QByteArray data = QStringLiteral("data: Grüße ☀\n\n").toUtf8();
        const int umlaut = data.indexOf("\xc3\xbc");
        const QList<SseEvent> ev = parseSplit(data, umlaut + 1);
        QCOMPARE(ev.size(), 1);
        QCOMPARE(QString::fromUtf8(ev[0].data), QStringLiteral("Grüße ☀"));
    }

    void missingFinalBlankLine()
    {
        SseParser p;
        QList<SseEvent> ev = p.feed("data: [DONE]\n");
        QCOMPARE(ev.size(), 0);
        ev += p.finish();
        QCOMPARE(ev.size(), 1);
        QCOMPARE(ev[0].data, QByteArray("[DONE]"));
    }
};

QTEST_GUILESS_MAIN(TestSseParser)
#include "tst_sseparser.moc"
