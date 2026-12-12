/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "ChatGptAuth.h"
#include "MockHttpServer.h"
#include "Paths.h"
#include "TestUtil.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QtTest>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <sys/stat.h>

class Signer
{
public:
    Signer() { key = EVP_RSA_gen(2048); }
    ~Signer() { EVP_PKEY_free(key); }

    QJsonObject jwks(const QString &kid = QStringLiteral("k1")) const
    {
        BIGNUM *n = nullptr, *e = nullptr;
        EVP_PKEY_get_bn_param(key, OSSL_PKEY_PARAM_RSA_N, &n);
        EVP_PKEY_get_bn_param(key, OSSL_PKEY_PARAM_RSA_E, &e);
        auto bytes = [](BIGNUM *b) {
            QByteArray out(BN_num_bytes(b), Qt::Uninitialized);
            BN_bn2bin(b, reinterpret_cast<unsigned char *>(out.data()));
            return Oidc::base64Url(out);
        };
        QJsonObject k{{"kty", "RSA"}, {"kid", kid}, {"alg", "RS256"}, {"use", "sig"},
                      {"n", QString::fromLatin1(bytes(n))}, {"e", QString::fromLatin1(bytes(e))}};
        BN_free(n);
        BN_free(e);
        return QJsonObject{{"keys", QJsonArray{k}}};
    }

    QByteArray sign(const QJsonObject &claims, const QString &kid = QStringLiteral("k1")) const
    {
        const QJsonObject header{{"alg", "RS256"}, {"typ", "JWT"}, {"kid", kid}};
        const QByteArray input = Oidc::base64Url(QJsonDocument(header).toJson(QJsonDocument::Compact)) + '.'
                                 + Oidc::base64Url(QJsonDocument(claims).toJson(QJsonDocument::Compact));
        EVP_MD_CTX *md = EVP_MD_CTX_new();
        size_t len = 0;
        EVP_DigestSignInit(md, nullptr, EVP_sha256(), nullptr, key);
        EVP_DigestSign(md, nullptr, &len, reinterpret_cast<const unsigned char *>(input.constData()), size_t(input.size()));
        QByteArray sig(int(len), Qt::Uninitialized);
        EVP_DigestSign(md, reinterpret_cast<unsigned char *>(sig.data()), &len,
                       reinterpret_cast<const unsigned char *>(input.constData()), size_t(input.size()));
        EVP_MD_CTX_free(md);
        sig.resize(int(len));
        return input + '.' + Oidc::base64Url(sig);
    }

    EVP_PKEY *key = nullptr;
};

class TestChatGptAuth : public QObject
{
    Q_OBJECT

    Signer signer;

    QJsonObject claims(const QString &iss, const QString &aud, const QString &nonce, qint64 exp) const
    {
        return QJsonObject{{"iss", iss}, {"aud", aud}, {"sub", "user-123"}, {"email", "user@example.com"},
                           {"nonce", nonce}, {"iat", double(QDateTime::currentSecsSinceEpoch())}, {"exp", double(exp)}};
    }

private slots:
    void pkceVector()
    {
        // RFC 7636 appendix B
        QCOMPARE(Oidc::pkceChallenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
                 QByteArray("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
        const QByteArray a = Oidc::randomToken(32), b = Oidc::randomToken(32);
        QCOMPARE(a.size(), 43);
        QVERIFY(a != b);
        QVERIFY(!a.contains('=') && !a.contains('+') && !a.contains('/'));
    }

    void idTokenValidation()
    {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const QString iss = QStringLiteral("https://auth.openai.com");
        const QJsonObject jwks = signer.jwks();
        QString why;
        QJsonObject out;
        const QByteArray good = signer.sign(claims(iss, "oaiapp_1", "n1", now + 600));
        QVERIFY2(Oidc::validateIdToken(good, jwks, iss, "oaiapp_1", "n1", now, &out, &why), qPrintable(why));
        QCOMPARE(out.value("sub").toString(), QStringLiteral("user-123"));
        QVERIFY(!Oidc::validateIdToken(good, jwks, iss, "oaiapp_1", "other-nonce", now, nullptr, &why));
        QVERIFY(why.contains("nonce"));
        QVERIFY(!Oidc::validateIdToken(good, jwks, iss, "oaiapp_2", "n1", now, nullptr, &why));
        QVERIFY(why.contains("audience"));
        QVERIFY(!Oidc::validateIdToken(good, jwks, "https://evil.example", "oaiapp_1", "n1", now, nullptr, &why));
        QVERIFY(!Oidc::validateIdToken(signer.sign(claims(iss, "oaiapp_1", "n1", now - 3600)), jwks, iss, "oaiapp_1", "n1", now, nullptr, &why));
        QVERIFY(why.contains("expired"));
        QByteArray tampered = good;
        tampered[tampered.indexOf('.') + 5] = tampered[tampered.indexOf('.') + 5] == 'A' ? 'B' : 'A';
        QVERIFY(!Oidc::validateIdToken(tampered, jwks, iss, "oaiapp_1", "n1", now, nullptr, &why));
        Signer other;
        QVERIFY(!Oidc::validateIdToken(good, other.jwks(), iss, "oaiapp_1", "n1", now, nullptr, &why));
        QJsonObject arrayAud = claims(iss, QString(), "n1", now + 600);
        arrayAud.insert("aud", QJsonArray{"https://api.openai.com/v1", "oaiapp_1"});
        QVERIFY(Oidc::validateIdToken(signer.sign(arrayAud), jwks, iss, "oaiapp_1", "n1", now, nullptr, &why));
        QJsonObject badAzp = claims(iss, "oaiapp_1", "n1", now + 600);
        badAzp.insert("azp", "someone-else");
        QVERIFY(!Oidc::validateIdToken(signer.sign(badAzp), jwks, iss, "oaiapp_1", "n1", now, nullptr, &why));
    }

    void fullFlowRefreshAndSignOut()
    {
        TempHome home;
        MockHttpServer server;
        QString nonce;
        QString refreshToken = QStringLiteral("refresh-1");
        int refreshCalls = 0;
        bool reuseError = false;
        bool revoked = false;
        server.handler = [&](const MockRequest &req) {
            MockResponse r;
            const QUrlQuery form(QString::fromUtf8(req.body));
            if (req.path == "/.well-known/jwks.json") {
                r.chunks << QJsonDocument(signer.jwks()).toJson();
            } else if (req.path == "/api/accounts/oauth/token" && form.queryItemValue("grant_type") == "authorization_code") {
                const bool ok = form.queryItemValue("code") == "code123" && form.queryItemValue("client_id") == "oaiapp_test"
                                && !form.queryItemValue("code_verifier").isEmpty()
                                && form.queryItemValue("resource", QUrl::FullyDecoded) == "https://api.openai.com/v1"
                                && form.queryItemValue("redirect_uri", QUrl::FullyDecoded).startsWith("http://127.0.0.1:");
                if (!ok) {
                    r.status = 400;
                    r.chunks << R"({"error":"invalid_grant"})";
                    return r;
                }
                const QByteArray id = signer.sign(claims(server.url(), "oaiapp_test", nonce, QDateTime::currentSecsSinceEpoch() + 3600));
                r.chunks << QJsonDocument(QJsonObject{{"access_token", "access-1"}, {"refresh_token", refreshToken}, {"id_token", QString::fromLatin1(id)},
                                                      {"token_type", "Bearer"}, {"expires_in", 3600},
                                                      {"scope", "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct"}})
                                .toJson();
            } else if (req.path == "/api/accounts/oauth/token" && form.queryItemValue("grant_type") == "refresh_token") {
                ++refreshCalls;
                if (reuseError || form.queryItemValue("refresh_token") != refreshToken || form.queryItemValue("client_id") != "oaiapp_test") {
                    r.status = 400;
                    r.chunks << R"({"error":"refresh_token_reused","error_description":"x"})";
                    return r;
                }
                refreshToken = QStringLiteral("refresh-%1").arg(refreshCalls + 1);
                r.chunks << QJsonDocument(QJsonObject{{"access_token", QStringLiteral("access-%1").arg(refreshCalls + 1)},
                                                      {"refresh_token", refreshToken}, {"expires_in", 3600}})
                                .toJson();
            } else if (req.path == "/api/accounts/oauth/revoke") {
                revoked = form.queryItemValue("token") == refreshToken && form.queryItemValue("token_type_hint") == "refresh_token";
            } else if (req.path == "/v1/models") {
                r.chunks << R"({"models":[{"slug":"gpt-6.1-sol","display_name":"GPT-6.1 Sol","visibility":"list"},{"slug":"hidden","visibility":"hide"}]})";
            } else {
                r.status = 404;
            }
            return r;
        };

        ChatGptConfig cfg;
        cfg.authBaseUrl = server.url();
        cfg.apiBaseUrl = server.url() + QStringLiteral("/v1");
        cfg.port = 0;
        cfg.appName = QStringLiteral("Ask for AsteroidOS");
        QNetworkAccessManager nam;

        ChatGptSignIn flow(cfg, &nam);
        QString why;
        QVERIFY2(flow.start(&why), qPrintable(why));
        QVERIFY(flow.isRegistration());
        const QUrlQuery q(flow.authorizeUrl());
        QCOMPARE(flow.authorizeUrl().path(), QStringLiteral("/api/accounts/authorize"));
        QCOMPARE(q.queryItemValue("client_id"), QStringLiteral("dynamic_agent_client"));
        QCOMPARE(q.queryItemValue("agent_name_hint", QUrl::FullyDecoded), QStringLiteral("Ask for AsteroidOS"));
        QVERIFY(q.queryItemValue("ext_agent_host_id", QUrl::FullyDecoded).startsWith("urn:uuid:"));
        QCOMPARE(q.queryItemValue("scope", QUrl::FullyDecoded),
                 QStringLiteral("openid profile email offline_access resource.invoke chatgpt.tokens.use.direct"));
        QCOMPARE(q.queryItemValue("resource", QUrl::FullyDecoded), QStringLiteral("https://api.openai.com/v1"));
        QCOMPARE(q.queryItemValue("code_challenge_method"), QStringLiteral("S256"));
        QCOMPARE(q.queryItemValue("response_type"), QStringLiteral("code"));
        QCOMPARE(q.queryItemValue("redirect_uri", QUrl::FullyDecoded), QStringLiteral("http://127.0.0.1:%1/auth/callback").arg(flow.port()));
        QVERIFY(!q.hasQueryItem("id_token_hint"));
        nonce = q.queryItemValue("nonce");
        const QString state = q.queryItemValue("state");

        bool ok = false, failed = false;
        QString failure;
        connect(&flow, &ChatGptSignIn::succeeded, this, [&](const QString &email, bool plan) { ok = plan && email == "user@example.com"; });
        connect(&flow, &ChatGptSignIn::failed, this, [&](const QString &m) { failed = true; failure = m; });

        // The browser comes back to the loopback listener.
        QNetworkReply *cb = nam.get(QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:%1/auth/callback?code=code123&state=%2&client_id=oaiapp_test&scope=openid")
                                                             .arg(flow.port()).arg(state))));
        QTRY_VERIFY_WITH_TIMEOUT(cb->isFinished(), 5000);
        QCOMPARE(cb->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QVERIFY(cb->readAll().contains("Signed in"));
        cb->deleteLater();
        QTRY_VERIFY_WITH_TIMEOUT(ok || failed, 10000);
        QVERIFY2(ok, qPrintable(failure));

        struct stat st;
        QCOMPARE(::stat(QFile::encodeName(Paths::chatgptFile()).constData(), &st), 0);
        QCOMPARE(int(st.st_mode & 0777), 0600);
        ChatGptCredentials c = ChatGptCredentials::load();
        QCOMPARE(c.clientId, QStringLiteral("oaiapp_test"));
        QCOMPARE(c.subject, QStringLiteral("user-123"));
        QCOMPARE(c.refreshToken, QStringLiteral("refresh-1"));
        QVERIFY(c.planEnabled());
        QVERIFY(!c.planAcknowledged);
        QVERIFY(c.hostId.startsWith("urn:uuid:"));

        // Models
        ChatGptSession session(cfg, &nam);
        bool modelsDone = false;
        session.fetchModels([&](const ChatError &e) { modelsDone = e.kind == ErrorKind::None; });
        QTRY_VERIFY_WITH_TIMEOUT(modelsDone, 5000);
        QCOMPARE(session.credentials().models, QStringList{"gpt-6.1-sol"});
        QCOMPARE(session.preferredModel("gpt-6.2-sol"), QStringLiteral("gpt-6.1-sol"));

        // Expired access token: refresh rotates the refresh token.
        c = ChatGptCredentials::load();
        c.expiresAt = QDateTime::currentSecsSinceEpoch() - 5;
        QVERIFY(c.save());
        QString token;
        ChatError tokenError;
        bool got = false;
        session.withToken(this, false, [&](const QString &t, const ChatError &e) { token = t; tokenError = e; got = true; });
        QTRY_VERIFY_WITH_TIMEOUT(got, 5000);
        QCOMPARE(token, QStringLiteral("access-2"));
        QCOMPARE(ChatGptCredentials::load().refreshToken, QStringLiteral("refresh-2"));

        // A fresh token is used without a refresh.
        got = false;
        session.withToken(this, false, [&](const QString &t, const ChatError &) { token = t; got = true; });
        QTRY_VERIFY(got);
        QCOMPARE(refreshCalls, 1);

        // Forced refresh (after a 401).
        got = false;
        session.withToken(this, true, [&](const QString &t, const ChatError &) { token = t; got = true; });
        QTRY_VERIFY_WITH_TIMEOUT(got, 5000);
        QCOMPARE(token, QStringLiteral("access-3"));

        // Sign out revokes the refresh token and keeps the registration.
        bool signedOut = false, wasRevoked = false;
        session.signOut([&](bool r) { signedOut = true; wasRevoked = r; });
        QTRY_VERIFY_WITH_TIMEOUT(signedOut, 5000);
        QVERIFY(wasRevoked && revoked);
        c = ChatGptCredentials::load();
        QVERIFY(!c.hasTokens());
        QCOMPARE(c.clientId, QStringLiteral("oaiapp_test"));

        // Reauthorization uses the issued client and hints, without agent_name_hint.
        ChatGptSignIn again(cfg, &nam);
        QVERIFY(again.start(&why));
        QVERIFY(!again.isRegistration());
        const QUrlQuery q2(again.authorizeUrl());
        QCOMPARE(q2.queryItemValue("client_id"), QStringLiteral("oaiapp_test"));
        QVERIFY(!q2.hasQueryItem("agent_name_hint"));
        QCOMPARE(q2.queryItemValue("login_hint", QUrl::FullyDecoded), QStringLiteral("user@example.com"));
        QVERIFY(q2.hasQueryItem("id_token_hint"));
        QCOMPARE(q2.queryItemValue("ext_agent_host_id", QUrl::FullyDecoded), c.hostId);

        // A callback with another client id is rejected.
        bool rejected = false;
        connect(&again, &ChatGptSignIn::failed, this, [&](const QString &) { rejected = true; });
        QUrlQuery bad;
        bad.addQueryItem("state", q2.queryItemValue("state"));
        bad.addQueryItem("code", "code123");
        bad.addQueryItem("client_id", "oaiapp_other");
        again.handleCallback(bad);
        QVERIFY(rejected);
    }

    void terminalRefreshErrorClearsTokens()
    {
        TempHome home;
        MockHttpServer server;
        server.handler = [](const MockRequest &) {
            MockResponse r;
            r.status = 400;
            r.chunks << R"({"error":"refresh_token_expired"})";
            return r;
        };
        ChatGptCredentials c;
        c.clientId = "oaiapp_x";
        c.subject = "s";
        c.accessToken = "a";
        c.refreshToken = "r";
        c.scopes = QStringList{"chatgpt.tokens.use.direct"};
        c.expiresAt = QDateTime::currentSecsSinceEpoch() - 1;
        QVERIFY(c.save());
        ChatGptConfig cfg;
        cfg.authBaseUrl = server.url();
        QNetworkAccessManager nam;
        ChatGptSession session(cfg, &nam);
        ChatError err;
        bool got = false;
        session.withToken(this, false, [&](const QString &t, const ChatError &e) { QVERIFY(t.isEmpty()); err = e; got = true; });
        QTRY_VERIFY_WITH_TIMEOUT(got, 5000);
        QCOMPARE(err.kind, ErrorKind::SignInRequired);
        c = ChatGptCredentials::load();
        QVERIFY(!c.hasTokens());
        QCOMPARE(c.clientId, QStringLiteral("oaiapp_x"));
    }

    void planScopeMissing()
    {
        TempHome home;
        ChatGptCredentials c;
        c.clientId = "oaiapp_x";
        c.accessToken = "a";
        c.refreshToken = "r";
        c.scopes = QStringList{"openid", "email"};
        c.expiresAt = QDateTime::currentSecsSinceEpoch() + 1000;
        QVERIFY(c.save());
        ChatGptConfig cfg;
        QNetworkAccessManager nam;
        ChatGptSession session(cfg, &nam);
        ChatError err;
        bool got = false;
        session.withToken(this, false, [&](const QString &, const ChatError &e) { err = e; got = true; });
        QTRY_VERIFY(got);
        QCOMPARE(err.kind, ErrorKind::PlanDisabled);
    }

    void wrongStateIsRejected()
    {
        TempHome home;
        ChatGptConfig cfg;
        cfg.authBaseUrl = QStringLiteral("http://127.0.0.1:9");
        cfg.port = 0;
        QNetworkAccessManager nam;
        ChatGptSignIn flow(cfg, &nam);
        QString why;
        QVERIFY(flow.start(&why));
        bool failed = false;
        connect(&flow, &ChatGptSignIn::failed, this, [&](const QString &) { failed = true; });
        QUrlQuery q;
        q.addQueryItem("state", "forged");
        q.addQueryItem("code", "x");
        q.addQueryItem("client_id", "oaiapp_evil");
        flow.handleCallback(q);
        QVERIFY(failed);
    }
};

QTEST_GUILESS_MAIN(TestChatGptAuth)
#include "tst_chatgptauth.moc"
