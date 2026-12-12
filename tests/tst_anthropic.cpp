/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "AnthropicProvider.h"
#include "MockHttpServer.h"
#include "TestUtil.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QtTest>

struct Outcome
{
    bool finished = false;
    bool failed = false;
    ChatResult result;
    ChatError error;
    QString streamed;
    int resets = 0;
};

class TestAnthropic : public QObject
{
    Q_OBJECT

    ProviderConfig config(const QString &baseUrl = QStringLiteral("https://api.anthropic.com")) const
    {
        ProviderConfig c;
        c.protocol = QStringLiteral("anthropic");
        c.baseUrl = baseUrl;
        c.model = QStringLiteral("claude-opus-5-5");
        c.effort = QStringLiteral("low");
        c.maxTokens = 4096;
        c.apiVersion = QStringLiteral("2026-10-21");
        c.fallbacks = true;
        c.key = QStringLiteral("test-key-123");
        return c;
    }

    static void connectOutcome(ChatProvider *p, Outcome *o)
    {
        QObject::connect(p, &ChatProvider::delta, p, [o](const QString &t) { o->streamed += t; });
        QObject::connect(p, &ChatProvider::textReset, p, [o] { o->streamed.clear(); ++o->resets; });
        QObject::connect(p, &ChatProvider::finished, p, [o](const ChatResult &r) { o->finished = true; o->result = r; });
        QObject::connect(p, &ChatProvider::failed, p, [o](const ChatError &e) { o->failed = true; o->error = e; });
    }

    Outcome replay(const QByteArray &data, int split)
    {
        QNetworkAccessManager nam;
        AnthropicProvider p(config(), &nam);
        Outcome o;
        connectOutcome(&p, &o);
        p.beginOffline();
        if (split < 0) {
            for (char c : data)
                p.feed(QByteArray(1, c));
        } else {
            p.feed(data.left(split));
            p.feed(data.mid(split));
        }
        p.endOfStream();
        return o;
    }

    Outcome runHttp(MockHttpServer &server, int idleMs = 30000)
    {
        QNetworkAccessManager nam;
        AnthropicProvider p(config(server.url()), &nam);
        p.setIdleTimeout(idleMs);
        Outcome o;
        connectOutcome(&p, &o);
        ChatRequest req;
        req.userText = QStringLiteral("Hallo");
        p.start(req);
        if (!QTest::qWaitFor([&] { return o.finished || o.failed; }, 15000))
            qWarning("provider did not settle");
        return o;
    }

private slots:
    void requestBody()
    {
        ChatRequest req;
        req.system = QStringLiteral("System prompt");
        const QByteArray raw = R"([{"type":"thinking","thinking":"","signature":"abc"},{"type":"text","text":"Antwort eins"}])";
        req.history << ChatTurn{QStringLiteral("user"), QStringLiteral("[ctx]\nFrage eins"), QByteArray()}
                    << ChatTurn{QStringLiteral("assistant"), QStringLiteral("Antwort eins"), raw};
        req.userText = QStringLiteral("[ctx]\nFrage zwei");
        const QByteArray body = AnthropicProvider::buildBody(config(), req);
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        QCOMPARE(o.value("model").toString(), QStringLiteral("claude-opus-5-5"));
        QCOMPARE(o.value("max_tokens").toInt(), 4096);
        QCOMPARE(o.value("stream").toBool(), true);
        QCOMPARE(o.value("system").toString(), QStringLiteral("System prompt"));
        QCOMPARE(o.value("output_config").toObject().value("effort").toString(), QStringLiteral("low"));
        QCOMPARE(o.value("fallbacks").toString(), QStringLiteral("default"));
        for (const char *forbidden : {"temperature", "top_p", "top_k", "thinking"})
            QVERIFY2(!o.contains(QLatin1String(forbidden)), forbidden);
        const QJsonArray m = o.value("messages").toArray();
        QCOMPARE(m.size(), 3);
        QCOMPARE(m[0].toObject().value("content").toString(), QStringLiteral("[ctx]\nFrage eins"));
        QVERIFY(body.contains(QByteArray("{\"role\":\"assistant\",\"content\":") + raw + '}'));
        QCOMPARE(m[1].toObject().value("content").toArray().size(), 2);
        QCOMPARE(m[2].toObject().value("role").toString(), QStringLiteral("user"));

        const QNetworkRequest r = AnthropicProvider::buildRequest(config());
        QCOMPARE(r.url().toString(), QStringLiteral("https://api.anthropic.com/v1/messages"));
        QCOMPARE(r.rawHeader("anthropic-version"), QByteArray("2026-10-21"));
        QCOMPARE(r.rawHeader("anthropic-beta"), QByteArray("server-side-fallback-2026-07-01"));
        QCOMPARE(r.rawHeader("x-api-key"), QByteArray("test-key-123"));
    }

    void noFallbackForHaikuOrWhenOff()
    {
        ProviderConfig c = config();
        c.model = QStringLiteral("claude-haiku-5-5");
        ChatRequest req;
        req.userText = QStringLiteral("x");
        QVERIFY(!QJsonDocument::fromJson(AnthropicProvider::buildBody(c, req)).object().contains("fallbacks"));
        QVERIFY(AnthropicProvider::buildRequest(c).rawHeader("anthropic-beta").isEmpty());
        c = config();
        c.fallbacks = false;
        QVERIFY(!QJsonDocument::fromJson(AnthropicProvider::buildBody(c, req)).object().contains("fallbacks"));
    }

    void basicStreamEverySplit()
    {
        const QByteArray data = readData(QStringLiteral("anthropic-basic.sse"));
        const QString expected = QStringLiteral("Der Feldberg ist mit 1493 m der höchste Berg Baden-Württembergs. ☀");
        for (int split = -1; split <= data.size(); ++split) {
            const Outcome o = replay(data, split);
            QVERIFY(o.finished);
            QCOMPARE(o.result.text, expected);
            QCOMPARE(o.streamed, expected);
            QCOMPARE(o.result.stopReason, QStringLiteral("end_turn"));
            QCOMPARE(o.result.inputTokens, 812);
            QCOMPARE(o.result.outputTokens, 42);
        }
        const Outcome o = replay(data, 0);
        const QJsonArray raw = QJsonDocument::fromJson(o.result.raw).array();
        QCOMPARE(raw.size(), 2);
        QCOMPARE(raw[0].toObject().value("type").toString(), QStringLiteral("thinking"));
        QCOMPARE(raw[0].toObject().value("signature").toString(), QStringLiteral("EqQBCkYIARgCIkB4c2lnbmF0dXJl"));
        QCOMPARE(raw[1].toObject().value("text").toString(), expected);
    }

    void refusal()
    {
        const Outcome o = replay(readData(QStringLiteral("anthropic-refusal.sse")), 10);
        QVERIFY(o.finished);
        QCOMPARE(o.result.stopReason, QStringLiteral("refusal"));
        QCOMPARE(o.result.refusalCategory, QStringLiteral("bio"));
        QVERIFY(o.result.raw.isEmpty());
    }

    void maxTokens()
    {
        const Outcome o = replay(readData(QStringLiteral("anthropic-max-tokens.sse")), 50);
        QVERIFY(o.finished);
        QCOMPARE(o.result.stopReason, QStringLiteral("max_tokens"));
        QCOMPARE(o.result.text, QStringLiteral("Erstens, zweitens und"));
        QVERIFY(!o.result.raw.isEmpty());
    }

    void errorEventMidStream()
    {
        const Outcome o = replay(readData(QStringLiteral("anthropic-error.sse")), 100);
        QVERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::Overloaded);
        QCOMPARE(o.error.partialText, QStringLiteral("Teil"));
    }

    void fallbackResetsTextAndDropsEarlierThinking()
    {
        const Outcome o = replay(readData(QStringLiteral("anthropic-fallback.sse")), 200);
        QVERIFY(o.finished);
        QCOMPARE(o.resets, 1);
        QCOMPARE(o.result.text, QStringLiteral("Final answer."));
        QVERIFY(o.result.fallbackUsed);
        const QJsonArray raw = QJsonDocument::fromJson(o.result.raw).array();
        QCOMPARE(raw.size(), 3);
        QCOMPARE(raw[0].toObject().value("text").toString(), QStringLiteral("Partial"));
        QCOMPARE(raw[1].toObject().value("type").toString(), QStringLiteral("fallback"));
        QCOMPARE(raw[2].toObject().value("text").toString(), QStringLiteral("Final answer."));
    }

    void truncatedStream()
    {
        const Outcome o = replay(readData(QStringLiteral("anthropic-truncated.sse")), 33);
        QVERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::StreamBroken);
        QCOMPARE(o.error.partialText, QStringLiteral("Der Feldberg ist mit 1493 m "));
    }

    void httpStreamOk()
    {
        MockHttpServer server;
        const QByteArray data = readData(QStringLiteral("anthropic-basic.sse"));
        server.handler = [&](const MockRequest &) {
            MockResponse r;
            r.contentType = "text/event-stream";
            for (int i = 0; i < data.size(); i += 97)
                r.chunks << data.mid(i, 97);
            r.chunkDelayMs = 2;
            return r;
        };
        const Outcome o = runHttp(server);
        QVERIFY(o.finished);
        QCOMPARE(o.result.outputTokens, 42);
        QCOMPARE(server.requests.size(), 1);
        const MockRequest &req = server.requests.first();
        QCOMPARE(req.path, QByteArray("/v1/messages"));
        QCOMPARE(req.headers.value("x-api-key"), QByteArray("test-key-123"));
        QCOMPARE(req.headers.value("anthropic-version"), QByteArray("2026-10-21"));
        QCOMPARE(req.headers.value("anthropic-beta"), QByteArray("server-side-fallback-2026-07-01"));
        QVERIFY(!req.body.contains("temperature"));
    }

    void httpErrors_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QByteArray>("retryAfter");
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("retry");
        QTest::newRow("401") << 401 << QByteArray(R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"},"request_id":"req_1"})")
                             << QByteArray() << int(ErrorKind::Auth) << -1;
        QTest::newRow("404") << 404 << QByteArray(R"({"type":"error","error":{"type":"not_found_error","message":"model: x"}})")
                             << QByteArray() << int(ErrorKind::NotFound) << -1;
        QTest::newRow("429") << 429 << QByteArray(R"({"type":"error","error":{"type":"rate_limit_error","message":"slow down"}})")
                             << QByteArray("7") << int(ErrorKind::RateLimit) << 7;
        QTest::newRow("429-spend") << 429 << QByteArray(R"({"type":"error","error":{"type":"rate_limit_error","message":"cap","details":{"error_code":"enforced_spend_limit_reached"}}})")
                                   << QByteArray() << int(ErrorKind::Billing) << -1;
        QTest::newRow("500") << 500 << QByteArray(R"({"type":"error","error":{"type":"api_error","message":"boom"}})")
                             << QByteArray() << int(ErrorKind::Server) << -1;
        QTest::newRow("529") << 529 << QByteArray(R"({"type":"error","error":{"type":"overloaded_error","message":"Overloaded"}})")
                             << QByteArray() << int(ErrorKind::Overloaded) << -1;
    }

    void httpErrors()
    {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(QByteArray, retryAfter);
        QFETCH(int, kind);
        QFETCH(int, retry);
        MockHttpServer server;
        server.handler = [&](const MockRequest &) {
            MockResponse r;
            r.status = status;
            r.chunks << body;
            if (!retryAfter.isEmpty())
                r.headers << qMakePair(QByteArray("retry-after"), retryAfter);
            return r;
        };
        const Outcome o = runHttp(server);
        QVERIFY(o.failed);
        QCOMPARE(int(o.error.kind), kind);
        QCOMPARE(o.error.httpStatus, status);
        QCOMPARE(o.error.retryAfter, retry);
    }

    void wrongContentType()
    {
        MockHttpServer server;
        server.handler = [](const MockRequest &) {
            MockResponse r;
            r.contentType = "text/html";
            r.chunks << "<html>captive portal</html>";
            return r;
        };
        const Outcome o = runHttp(server);
        QVERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::Server);
    }

    void brokenConnection()
    {
        MockHttpServer server;
        const QByteArray data = readData(QStringLiteral("anthropic-basic.sse"));
        server.handler = [&](const MockRequest &) {
            MockResponse r;
            r.contentType = "text/event-stream";
            r.chunks << data.left(data.indexOf("der höchste"));
            r.chunkDelayMs = 5;
            r.closeEarly = true;
            return r;
        };
        const Outcome o = runHttp(server);
        QVERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::StreamBroken);
        QCOMPARE(o.error.partialText, QStringLiteral("Der Feldberg ist mit 1493 m "));
    }

    void stalledStream()
    {
        MockHttpServer server;
        const QByteArray data = readData(QStringLiteral("anthropic-basic.sse"));
        server.handler = [&](const MockRequest &) {
            MockResponse r;
            r.contentType = "text/event-stream";
            r.chunks << data.left(300);
            r.stall = true;
            return r;
        };
        const Outcome o = runHttp(server, 400);
        QVERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::Stalled);
    }

    void missingKey()
    {
        QNetworkAccessManager nam;
        ProviderConfig c = config();
        c.key.clear();
        AnthropicProvider p(c, &nam);
        Outcome o;
        connectOutcome(&p, &o);
        ChatRequest req;
        req.userText = QStringLiteral("x");
        p.start(req);
        QVERIFY(!o.failed);
        QTRY_VERIFY(o.failed);
        QCOMPARE(o.error.kind, ErrorKind::NotConfigured);
    }
};

QTEST_GUILESS_MAIN(TestAnthropic)
#include "tst_anthropic.moc"
