/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Config.h"
#include "Paths.h"
#include "SetupServer.h"
#include "TestUtil.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QtTest>

#include <sys/stat.h>

class TestSetupServer : public QObject
{
    Q_OBJECT

    QNetworkAccessManager nam;

    QByteArray request(quint16 port, const QByteArray &form = QByteArray(), int *status = nullptr)
    {
        QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(port)));
        QNetworkReply *r;
        if (form.isNull()) {
            r = nam.get(req);
        } else {
            req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
            r = nam.post(req, form);
        }
        if (!QTest::qWaitFor([r] { return r->isFinished(); }, 5000))
            return QByteArray();
        if (status)
            *status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = r->readAll();
        r->deleteLater();
        return body;
    }

private slots:
    void savesKeysWithPin()
    {
        TempHome home;
        Config::load();
        SetupServer s;
        QString err;
        QVERIFY(s.start(0, 60, &err));
        QCOMPARE(s.pin().size(), 6);
        QSignalSpy saved(&s, &SetupServer::saved);
        QSignalSpy stopped(&s, &SetupServer::stopped);
        int status = 0;
        QVERIFY(request(s.port(), QByteArray(), &status).contains("PIN shown on the watch"));
        QCOMPARE(status, 200);

        QByteArray page = request(s.port(), "pin=000000x&anthropic_key=sk-ant-1234567890");
        QVERIFY(page.contains("Wrong PIN"));
        QCOMPARE(s.failedAttempts(), 1);
        QVERIFY(!QFile::exists(Paths::secretsFile()));

        page = request(s.port(), "pin=" + s.pin().toLatin1() + "&anthropic_key=sk ant");
        QVERIFY(page.contains("does not look like an API key"));

        page = request(s.port(), "pin=" + s.pin().toLatin1() + "&provider=openai&openai_key=sk-proj-AbC%2B123_456"
                                 "&stt_base_url=http%3A%2F%2F192.168.1.10%3A8000%2Fv1&stt_model=whisper-1");
        QVERIFY2(page.contains("Saved"), page.constData());
        QTRY_COMPARE(stopped.size(), 1);
        QCOMPARE(stopped.first().first().toString(), QStringLiteral("saved"));
        QCOMPARE(saved.size(), 1);
        QVERIFY(!s.isRunning());
        const Config c = Config::load();
        QCOMPARE(c.secrets.openaiKey, QStringLiteral("sk-proj-AbC+123_456"));
        QCOMPARE(c.provider, QStringLiteral("openai"));
        QCOMPARE(c.stt.baseUrl, QStringLiteral("http://192.168.1.10:8000/v1"));
        QCOMPARE(c.stt.model, QStringLiteral("whisper-1"));
        struct stat st;
        QCOMPARE(::stat(QFile::encodeName(Paths::secretsFile()).constData(), &st), 0);
        QCOMPARE(int(st.st_mode & 0777), 0600);
        QVERIFY(request(s.port()).isEmpty());
    }

    void locksAfterFiveWrongPins()
    {
        TempHome home;
        SetupServer s;
        QString err;
        QVERIFY(s.start(0, 60, &err));
        QSignalSpy stopped(&s, &SetupServer::stopped);
        const QByteArray wrong = s.pin() == "123456" ? "pin=654321" : "pin=123456";
        for (int i = 0; i < 4; ++i)
            QVERIFY(request(s.port(), wrong + "&openai_key=sk-1234567890").contains("Wrong PIN"));
        int status = 0;
        QVERIFY(request(s.port(), wrong + "&openai_key=sk-1234567890", &status).contains("Too many wrong PINs"));
        QCOMPARE(status, 403);
        QTRY_COMPARE(stopped.size(), 1);
        QCOMPARE(stopped.first().first().toString(), QStringLiteral("locked"));
        QVERIFY(!QFile::exists(Paths::secretsFile()));
    }

    void stopsAfterLifetime()
    {
        TempHome home;
        SetupServer s;
        QString err;
        QVERIFY(s.start(0, 1, &err));
        QSignalSpy stopped(&s, &SetupServer::stopped);
        QTRY_COMPARE_WITH_TIMEOUT(stopped.size(), 1, 3000);
        QCOMPARE(stopped.first().first().toString(), QStringLiteral("timeout"));
    }
};

QTEST_GUILESS_MAIN(TestSetupServer)
#include "tst_setupserver.moc"
