/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "MockHttpServer.h"
#include "SttClient.h"
#include "TestUtil.h"

#include <QNetworkAccessManager>
#include <QtTest>

class TestStt : public QObject
{
    Q_OBJECT

    SttConfig config(const QString &base, const QString &model, const QString &language) const
    {
        SttConfig c;
        c.baseUrl = base;
        c.path = QStringLiteral("/audio/transcriptions");
        c.model = model;
        c.language = language;
        c.languageField = QStringLiteral("auto");
        c.prompt = QStringLiteral("AsteroidOS");
        c.keywords = QStringList{"hoki"};
        c.key = QStringLiteral("sk-stt-123456");
        c.keyRequired = true;
        return c;
    }

private slots:
    void languageFieldChoice()
    {
        QCOMPARE(SttClient::languageField(config("x", "gpt-transcribe", "de")), QStringLiteral("languages[]"));
        QCOMPARE(SttClient::languageField(config("x", "whisper-1", "de")), QStringLiteral("language"));
        QCOMPARE(SttClient::languageField(config("x", "gpt-transcribe", "auto")), QString());
        SttConfig c = config("x", "gpt-transcribe", "de");
        c.languageField = QStringLiteral("none");
        QCOMPARE(SttClient::languageField(c), QString());
    }

    void multipartUpload()
    {
        MockHttpServer server;
        server.handler = [](const MockRequest &) {
            MockResponse r;
            r.chunks << R"({"text":" Wie hoch ist der Feldberg? ","languages":[{"code":"de"}]})";
            return r;
        };
        QNetworkAccessManager nam;
        SttClient stt(config(server.url() + "/v1", "gpt-transcribe", "de"), &nam);
        QString text, lang;
        bool done = false;
        connect(&stt, &SttClient::finished, this, [&](const QString &t, const QString &l) { text = t; lang = l; done = true; });
        connect(&stt, &SttClient::failed, this, [&](const ChatError &) { done = true; });
        const QByteArray audio = QByteArray("fLaC") + QByteArray(1000, '\x01');
        stt.transcribe(audio, "audio/flac", "speech.flac");
        QTRY_VERIFY_WITH_TIMEOUT(done, 5000);
        QCOMPARE(text, QStringLiteral("Wie hoch ist der Feldberg?"));
        QCOMPARE(lang, QStringLiteral("de"));
        const MockRequest &r = server.requests.first();
        QCOMPARE(r.path, QByteArray("/v1/audio/transcriptions"));
        QCOMPARE(r.headers.value("authorization"), QByteArray("Bearer sk-stt-123456"));
        QVERIFY(r.headers.value("content-type").startsWith("multipart/form-data"));
        QVERIFY(r.body.contains("name=\"file\"; filename=\"speech.flac\""));
        QVERIFY(r.body.toLower().contains("content-type: audio/flac"));
        QVERIFY(r.body.contains(audio));
        QVERIFY(r.body.contains("name=\"model\"\r\n\r\ngpt-transcribe"));
        QVERIFY(r.body.contains("name=\"languages[]\"\r\n\r\nde"));
        QVERIFY(!r.body.contains("name=\"language\""));
        QVERIFY(r.body.contains("name=\"keywords[]\"\r\n\r\nhoki"));
        QVERIFY(r.body.contains("name=\"response_format\"\r\n\r\njson"));
    }

    void errors()
    {
        MockHttpServer server;
        server.handler = [](const MockRequest &) {
            MockResponse r;
            r.status = 401;
            r.chunks << R"({"error":{"message":"Incorrect API key provided","type":"invalid_request_error","code":"invalid_api_key","param":null}})";
            return r;
        };
        QNetworkAccessManager nam;
        SttClient stt(config(server.url(), "whisper-1", "auto"), &nam);
        ChatError err;
        bool failed = false;
        connect(&stt, &SttClient::failed, this, [&](const ChatError &e) { err = e; failed = true; });
        stt.transcribe("RIFF", "audio/wav", "speech.wav");
        QTRY_VERIFY_WITH_TIMEOUT(failed, 5000);
        QCOMPARE(err.kind, ErrorKind::Auth);
        QVERIFY(!server.requests.first().body.contains("name=\"language"));
    }

    void notConfigured()
    {
        QNetworkAccessManager nam;
        SttConfig c = config("https://api.openai.com/v1", "gpt-transcribe", "auto");
        c.key.clear();
        SttClient stt(c, &nam);
        bool failed = false;
        ErrorKind kind = ErrorKind::None;
        connect(&stt, &SttClient::failed, this, [&](const ChatError &e) { kind = e.kind; failed = true; });
        stt.transcribe("x", "audio/wav", "a.wav");
        QTRY_VERIFY(failed);
        QCOMPARE(kind, ErrorKind::NotConfigured);
    }

    void plainTextResponse()
    {
        QString lang;
        QCOMPARE(SttClient::parseText("  hello there \n", &lang), QStringLiteral("hello there"));
    }
};

QTEST_GUILESS_MAIN(TestStt)
#include "tst_stt.moc"
