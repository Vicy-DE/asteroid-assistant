/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatTypes.h"
#include "Config.h"
#include "TokenSource.h"

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTcpServer;
class QTcpSocket;

// Sign in with ChatGPT (token sharing for open-source apps): authorization code
// flow with PKCE, a loopback redirect on 127.0.0.1, ID token validation, local
// credential storage and refresh-token rotation, following
// https://developers.openai.com/siwc/token-sharing-open-source/sign-in

struct ChatGptCredentials
{
    QString email;
    QString issuer;
    QString subject;
    QString clientId;
    QString hostId;
    QString idToken;
    QString accessToken;
    QString refreshToken;
    QString tokenType;
    QStringList scopes;
    qint64 expiresAt = 0;
    qint64 earliestRefreshAt = 0;
    qint64 savedAt = 0;
    bool planAcknowledged = false;
    QStringList models;
    QStringList modelNames;

    bool hasTokens() const { return !accessToken.isEmpty(); }
    bool planEnabled() const;
    void clearTokens();
    QJsonObject toJson() const;
    static ChatGptCredentials fromJson(const QJsonObject &o);
    static ChatGptCredentials load(QString *error = nullptr);
    bool save(QString *error = nullptr) const;
};

namespace Oidc {
QByteArray base64Url(const QByteArray &raw);
QByteArray fromBase64Url(const QByteArray &text);
QByteArray randomToken(int bytes);
QByteArray pkceChallenge(const QByteArray &verifier);
QJsonObject decodeJwtPart(const QByteArray &jwt, int part);
// Verifies the RS256 signature of a JWT against a JWKS document.
bool verifyJwtSignature(const QByteArray &jwt, const QJsonObject &jwks, QString *error);
// Signature plus issuer, audience/azp, expiry, issued-at, subject and nonce.
bool validateIdToken(const QByteArray &jwt, const QJsonObject &jwks, const QString &issuer,
                     const QString &clientId, const QString &nonce, qint64 now, QJsonObject *claims, QString *error);
QString hostId();
QByteArray formEncode(const QList<QPair<QString, QString>> &fields);
QString oauthErrorCode(const QByteArray &body);
}

class ChatGptSignIn : public QObject
{
    Q_OBJECT
public:
    ChatGptSignIn(const ChatGptConfig &config, QNetworkAccessManager *nam, QObject *parent = nullptr);
    ~ChatGptSignIn() override;

    bool start(QString *error);
    void cancel();
    // id_token_hint skips the account picker; leave it out when the URL leaves the watch.
    void setSendIdTokenHint(bool send) { m_sendIdTokenHint = send; }
    QUrl authorizeUrl() const { return m_authorizeUrl; }
    quint16 port() const { return m_port; }
    bool isRegistration() const { return m_registration; }
    // Processes the query of a callback request (also used by tests).
    void handleCallback(const QUrlQuery &query);

signals:
    void callbackReceived();
    void succeeded(const QString &email, bool planEnabled);
    void failed(const QString &message);

private:
    void onConnection();
    void onSocketData(QTcpSocket *socket);
    void exchange(const QString &code);
    void onTokens(const QJsonObject &tokens);
    void finishWithJwks(const QJsonObject &tokens, const QJsonObject &jwks);
    void finishFail(const QString &message);

    ChatGptConfig m_config;
    QNetworkAccessManager *m_nam;
    QTcpServer *m_server = nullptr;
    ChatGptCredentials m_previous;
    QUrl m_authorizeUrl;
    QString m_redirectUri;
    QString m_clientId;
    QByteArray m_state;
    QByteArray m_nonce;
    QByteArray m_verifier;
    quint16 m_port = 0;
    bool m_registration = true;
    bool m_done = false;
    bool m_callbackSeen = false;
    bool m_sendIdTokenHint = true;
};

class ChatGptSession : public QObject, public TokenSource
{
    Q_OBJECT
public:
    ChatGptSession(const ChatGptConfig &config, QNetworkAccessManager *nam, QObject *parent = nullptr);

    void reload();
    const ChatGptCredentials &credentials() const { return m_creds; }
    bool signedIn() const { return m_creds.hasTokens(); }
    QString preferredModel(const QString &configured) const;
    void acknowledgePlan();

    void withToken(QObject *context, bool forceRefresh, Callback callback) override;
    void signOut(std::function<void(bool revoked)> done);
    void forget();
    void fetchModels(std::function<void(const ChatError &error)> done);

signals:
    void changed();

private:
    void startRefresh(bool force);
    void tryLockAndRefresh(bool force, int attempt);
    void deliver(const QString &token, const ChatError &error);
    void unlock();

    ChatGptConfig m_config;
    QNetworkAccessManager *m_nam;
    ChatGptCredentials m_creds;
    QList<QPair<QPointer<QObject>, Callback>> m_waiting;
    bool m_refreshing = false;
    int m_lockFd = -1;
};
