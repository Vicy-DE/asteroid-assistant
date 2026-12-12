/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "MockHttpServer.h"
#include "OpenAiProvider.h"
#include "TestUtil.h"
#include "TokenSource.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QtTest>

struct Outcome
{
    bool finished = false;
    bool failed = false;
    ChatResult result;
    ChatError error;
    QString streamed;
};

class FakeTokens : public TokenSource
{
public:
    QStringList tokens{QStringLiteral("old-token"), QStringLiteral("new-token")};
    int calls = 0;
    QList<bool> forced;
    void withToken(QObject *context, bool forceRefresh, Callback callback) override
    {
        forced << forceRefresh;
        const QString t = tokens.value(qMin(calls++, int(tokens.size()) - 1));
        QTimer::singleShot(0, context, [callback, t] { callback(t, ChatError()); });
    }
};

class TestOpenAi : public QObject
{
    Q_OBJECT

    ProviderConfig config(const QString &base = QStringLiteral("https://api.openai.com/v1")) const
    {
        ProviderConfig c;
        c.protocol = QStringLiteral("openai");
        c.baseUrl = base;
        c.model = QStringLiteral("gpt-6.2-sol");
        c.effort = QStringLiteral("low");
        c.verbosity = QStringLiteral("low");
        c.maxTokens = 2048;
        c.key = QStringLiteral("sk-test-1234");
        return c;
    }

    static void connectOutcome(ChatProvider *p, Outcome *o)
    {
        QObject::connect(p, &ChatProvider::delta, p, [o](const QString &t) { o->streamed += t; });
        QObject::connect(p, &ChatProvider::finished, p, [o](const ChatResult &r) { o->finished = true; o->result = r; });
        QObject::connect(p, &ChatProvider::failed, p, [o](const ChatError &e) { o->failed = true; o->error = e; });
    }

    Outcome replay(const QString &file, int split)
    {
        const QByteArray data = readData(file);
        QNetworkAccessManager nam;
        OpenAiProvider p(config(), OpenAiProvider::ApiKey, &nam);
        Outcome o;
        connectOutcome(&p, &o);
        p.beginOffline();
        p.feed(data.left(split));
        p.feed(data.mid(split));
        p.endOfStream();
        return o;
    }

private slots:
    void requestBodyApiKey()
    {
        ChatRequest req;
        req.system = QStringLiteral("Be brief");
        req.history << ChatTurn{QStringLiteral("user"), QStringLiteral("Q1"), QByteArray()}
                    << ChatTurn{QStringLiteral("assistant"), QStringLiteral("A1"),
                                QByteArray(R"([{"id":"rs_1","type":"reasoning","summary":[],"encrypted_content":"x"},{"id":"msg_1","type":"message","role":"assistant","phase":"final_answer","content":[{"type":"output_text","text":"A1","annotations":[]}]}])")};
        req.userText = QStringLiteral("Q2");
        const QByteArray bytes = OpenAiProvider::buildBody(config(), OpenAiProvider::ApiKey, req);
        QVERIFY(bytes.contains(R"({"id":"rs_1","type":"reasoning","summary":[],"encrypted_content":"x"},{"id":"msg_1")"));
        const QJsonObject o = QJsonDocument::fromJson(bytes).object();
        QCOMPARE(o.value("model").toString(), QStringLiteral("gpt-6.2-sol"));
        QCOMPARE(o.value("instructions").toString(), QStringLiteral("Be brief"));
        QCOMPARE(o.value("stream").toBool(), true);
        QCOMPARE(o.value("store").toBool(true), false);
        QCOMPARE(o.value("reasoning").toObject().value("effort").toString(), QStringLiteral("low"));
        QCOMPARE(o.value("text").toObject().value("verbosity").toString(), QStringLiteral("low"));
        QCOMPARE(o.value("max_output_tokens").toInt(), 2048);
        QVERIFY(!o.contains("temperature"));
        const QJsonArray input = o.value("input").toArray();
        QCOMPARE(input.size(), 4);
        QCOMPARE(input[0].toObject().value("role").toString(), QStringLiteral("user"));
        QCOMPARE(input[1].toObject().value("type").toString(), QStringLiteral("reasoning"));
        QCOMPARE(input[2].toObject().value("phase").toString(), QStringLiteral("final_answer"));
        QCOMPARE(input[3].toObject().value("content").toArray()[0].toObject().value("text").toString(), QStringLiteral("Q2"));
        for (const QJsonValue &v : input)
            QVERIFY(v.toObject().value("role").toString() != QLatin1String("system"));
    }

    void requestBodyChatGpt()
    {
        ChatRequest req;
        req.system = QStringLiteral("Be brief");
        req.userText = QStringLiteral("Q");
        const QJsonObject o = QJsonDocument::fromJson(OpenAiProvider::buildBody(config(), OpenAiProvider::ChatGpt, req)).object();
        QCOMPARE(o.value("store").toBool(true), false);
        QCOMPARE(o.value("stream").toBool(), true);
        QVERIFY(o.value("input").isArray());
        for (const char *forbidden : {"max_output_tokens", "temperature", "top_p", "previous_response_id", "metadata", "user",
                                      "truncation", "background", "conversation", "prompt", "safety_identifier"})
            QVERIFY2(!o.contains(QLatin1String(forbidden)), forbidden);
    }

    void basicEverySplit()
    {
        const QByteArray data = readData(QStringLiteral("openai-basic.sse"));
        const QString expected = QStringLiteral("Der Feldberg ist 1493 m hoch – ü.");
        for (int split = 0; split <= data.size(); split += 3) {
            const Outcome o = replay(QStringLiteral("openai-basic.sse"), split);
            QVERIFY(o.finished);
            QCOMPARE(o.result.text, expected);
            QCOMPARE(o.streamed, expected);
            QCOMPARE(o.result.stopReason, QStringLiteral("end_turn"));
            QCOMPARE(o.result.inputTokens, 120);
            QCOMPARE(o.result.outputTokens, 30);
        }
        const Outcome o = replay(QStringLiteral("openai-basic.sse"), 0);
        const QJsonArray raw = QJsonDocument::fromJson(o.result.raw).array();
        QCOMPARE(raw.size(), 2);
        QCOMPARE(raw[0].toObject().value("encrypted_content").toString(), QStringLiteral("gAAAAABencrypted"));
        QCOMPARE(raw[1].toObject().value("phase").toString(), QStringLiteral("final_answer"));
    }

    void incomplete()
    {
        const Outcome o = replay(QStringLiteral("openai-incomplete.sse"), 40);
        QVERIFY(o.finished);
        QCOMPARE(o.result.stopReason, QStringLiteral("max_tokens"));
        QCOMPARE(o.result.text, QStringLiteral("Eins, zwei"));
    }

    void failedUsageLimit()
    {
        const Outcome o = replay(QStringLiteral("openai-failed.sse"), 40);
        QVERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::UsageLimit);
        QCOMPARE(o.error.code, QStringLiteral("subscription_sharing_usage_limit_exceeded"));
    }

    void refusal()
    {
        const Outcome o = replay(QStringLiteral("openai-refusal.sse"), 40);
        QVERIFY(o.finished);
        QCOMPARE(o.result.stopReason, QStringLiteral("refusal"));
        QVERIFY(o.result.raw.isEmpty());
    }

    void errorEvent()
    {
        const Outcome o = replay(QStringLiteral("openai-error.sse"), 40);
        QVERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::RateLimit);
    }

    void httpOkWithKey()
    {
        MockHttpServer server;
        const QByteArray data = readData(QStringLiteral("openai-basic.sse"));
        server.handler = [&](const MockRequest &) {
            MockResponse r;
            r.contentType = "text/event-stream; charset=utf-8";
            r.chunks << data.left(500) << data.mid(500);
            r.chunkDelayMs = 5;
            return r;
        };
        QNetworkAccessManager nam;
        OpenAiProvider p(config(server.url() + QStringLiteral("/v1")), OpenAiProvider::ApiKey, &nam);
        Outcome o;
        connectOutcome(&p, &o);
        ChatRequest req;
        req.userText = QStringLiteral("x");
        p.start(req);
        QTRY_VERIFY_WITH_TIMEOUT(o.finished || o.failed, 10000);
        QVERIFY(o.finished);
        QCOMPARE(server.requests.first().path, QByteArray("/v1/responses"));
        QCOMPARE(server.requests.first().headers.value("authorization"), QByteArray("Bearer sk-test-1234"));
    }

    void chatGptRefreshesOn401()
    {
        MockHttpServer server;
        const QByteArray data = readData(QStringLiteral("openai-basic.sse"));
        server.handler = [&](const MockRequest &req) {
            MockResponse r;
            if (req.headers.value("authorization") == "Bearer old-token") {
                r.status = 401;
                r.chunks << R"({"detail":"token expired"})";
                return r;
            }
            r.contentType = "text/event-stream";
            r.chunks << data;
            return r;
        };
        QNetworkAccessManager nam;
        FakeTokens tokens;
        OpenAiProvider p(config(server.url() + QStringLiteral("/v1")), OpenAiProvider::ChatGpt, &nam);
        p.setTokenSource(&tokens);
        Outcome o;
        connectOutcome(&p, &o);
        ChatRequest req;
        req.userText = QStringLiteral("x");
        p.start(req);
        QTRY_VERIFY_WITH_TIMEOUT(o.finished || o.failed, 10000);
        QVERIFY(o.finished);
        QCOMPARE(server.requests.size(), 2);
        QCOMPARE(tokens.forced, (QList<bool>{false, true}));
        QVERIFY(!server.requests.last().body.contains("max_output_tokens"));
    }

    void chatGptErrorsBeforeStream_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<int>("kind");
        QTest::newRow("detail-403") << 403 << QByteArray(R"({"detail":"region"})") << int(ErrorKind::Permission);
        QTest::newRow("not-eligible") << 403 << QByteArray(R"({"error":{"code":"subscription_sharing_user_not_eligible","message":"no","type":"x","param":null}})") << int(ErrorKind::PlanDisabled);
        QTest::newRow("usage-limit") << 429 << QByteArray(R"({"error":{"code":"subscription_sharing_usage_limit_exceeded","message":"limit","type":"x","param":null}})") << int(ErrorKind::UsageLimit);
        QTest::newRow("unavailable") << 503 << QByteArray(R"({"detail":"Direct routing is unavailable"})") << int(ErrorKind::Overloaded);
    }

    void chatGptErrorsBeforeStream()
    {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(int, kind);
        MockHttpServer server;
        server.handler = [&](const MockRequest &) {
            MockResponse r;
            r.status = status;
            r.chunks << body;
            return r;
        };
        QNetworkAccessManager nam;
        FakeTokens tokens;
        OpenAiProvider p(config(server.url() + QStringLiteral("/v1")), OpenAiProvider::ChatGpt, &nam);
        p.setTokenSource(&tokens);
        Outcome o;
        connectOutcome(&p, &o);
        ChatRequest req;
        req.userText = QStringLiteral("x");
        p.start(req);
        QTRY_VERIFY_WITH_TIMEOUT(o.failed, 10000);
        QCOMPARE(int(o.error.kind), kind);
    }
};

QTEST_GUILESS_MAIN(TestOpenAi)
#include "tst_openai.moc"
