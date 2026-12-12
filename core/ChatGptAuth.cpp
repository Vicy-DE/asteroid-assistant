/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "ChatGptAuth.h"
#include "Paths.h"
#include "SecureFile.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QTimeZone>
#include <QUuid>

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

static const char kScopes[] = "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct";
static const char kResource[] = "https://api.openai.com/v1";
static const char kPlanScope[] = "chatgpt.tokens.use.direct";
static const char kRegistrationClient[] = "dynamic_agent_client";

static qint64 nowSecs()
{
    return QDateTime::currentSecsSinceEpoch();
}

// ---------------------------------------------------------------- credentials

bool ChatGptCredentials::planEnabled() const
{
    return scopes.contains(QLatin1String(kPlanScope));
}

void ChatGptCredentials::clearTokens()
{
    accessToken.clear();
    refreshToken.clear();
    expiresAt = 0;
    earliestRefreshAt = 0;
}

QJsonObject ChatGptCredentials::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("email"), email);
    o.insert(QStringLiteral("issuer"), issuer);
    o.insert(QStringLiteral("subject"), subject);
    o.insert(QStringLiteral("client_id"), clientId);
    o.insert(QStringLiteral("ext_agent_host_id"), hostId);
    o.insert(QStringLiteral("id_token"), idToken);
    o.insert(QStringLiteral("access_token"), accessToken);
    o.insert(QStringLiteral("refresh_token"), refreshToken);
    o.insert(QStringLiteral("token_type"), tokenType);
    o.insert(QStringLiteral("scopes"), QJsonArray::fromStringList(scopes));
    o.insert(QStringLiteral("expires_at"), expiresAt);
    o.insert(QStringLiteral("earliest_refresh_at"), earliestRefreshAt);
    o.insert(QStringLiteral("saved_at"), QDateTime::fromSecsSinceEpoch(savedAt, QTimeZone::UTC).toString(Qt::ISODate));
    o.insert(QStringLiteral("plan_acknowledged"), planAcknowledged);
    o.insert(QStringLiteral("models"), QJsonArray::fromStringList(models));
    o.insert(QStringLiteral("model_names"), QJsonArray::fromStringList(modelNames));
    return o;
}

ChatGptCredentials ChatGptCredentials::fromJson(const QJsonObject &o)
{
    ChatGptCredentials c;
    c.email = o.value(QStringLiteral("email")).toString();
    c.issuer = o.value(QStringLiteral("issuer")).toString();
    c.subject = o.value(QStringLiteral("subject")).toString();
    c.clientId = o.value(QStringLiteral("client_id")).toString();
    c.hostId = o.value(QStringLiteral("ext_agent_host_id")).toString();
    c.idToken = o.value(QStringLiteral("id_token")).toString();
    c.accessToken = o.value(QStringLiteral("access_token")).toString();
    c.refreshToken = o.value(QStringLiteral("refresh_token")).toString();
    c.tokenType = o.value(QStringLiteral("token_type")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("scopes")).toArray())
        c.scopes << v.toString();
    c.expiresAt = qint64(o.value(QStringLiteral("expires_at")).toDouble());
    c.earliestRefreshAt = qint64(o.value(QStringLiteral("earliest_refresh_at")).toDouble());
    c.savedAt = QDateTime::fromString(o.value(QStringLiteral("saved_at")).toString(), Qt::ISODate).toSecsSinceEpoch();
    c.planAcknowledged = o.value(QStringLiteral("plan_acknowledged")).toBool();
    for (const QJsonValue &v : o.value(QStringLiteral("models")).toArray())
        c.models << v.toString();
    for (const QJsonValue &v : o.value(QStringLiteral("model_names")).toArray())
        c.modelNames << v.toString();
    return c;
}

ChatGptCredentials ChatGptCredentials::load(QString *error)
{
    const QString path = Paths::chatgptFile();
    if (!QFile::exists(path))
        return ChatGptCredentials();
    QByteArray data;
    if (!SecureFile::readPrivate(path, &data, error))
        return ChatGptCredentials();
    return fromJson(QJsonDocument::fromJson(data).object());
}

bool ChatGptCredentials::save(QString *error) const
{
    if (!Paths::ensurePrivateDir(Paths::configDir())) {
        if (error) *error = QStringLiteral("cannot create the config directory");
        return false;
    }
    return SecureFile::writeAtomic(Paths::chatgptFile(), QJsonDocument(toJson()).toJson(QJsonDocument::Indented), error);
}

// ----------------------------------------------------------------------- OIDC

namespace Oidc {

QByteArray base64Url(const QByteArray &raw)
{
    return raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray fromBase64Url(const QByteArray &text)
{
    return QByteArray::fromBase64(text, QByteArray::Base64UrlEncoding);
}

QByteArray randomToken(int bytes)
{
    QByteArray raw(bytes, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(raw.data()),
                                         reinterpret_cast<quint32 *>(raw.data()) + bytes / 4);
    for (int i = bytes - bytes % 4; i < bytes; ++i)
        raw[i] = char(QRandomGenerator::system()->bounded(256));
    return base64Url(raw);
}

QByteArray pkceChallenge(const QByteArray &verifier)
{
    return base64Url(QCryptographicHash::hash(verifier, QCryptographicHash::Sha256));
}

QJsonObject decodeJwtPart(const QByteArray &jwt, int part)
{
    const QList<QByteArray> parts = jwt.split('.');
    if (parts.size() != 3 || part < 0 || part > 1)
        return QJsonObject();
    return QJsonDocument::fromJson(fromBase64Url(parts.at(part))).object();
}

static EVP_PKEY *rsaKeyFromJwk(const QJsonObject &jwk)
{
    const QByteArray n = fromBase64Url(jwk.value(QStringLiteral("n")).toString().toLatin1());
    const QByteArray e = fromBase64Url(jwk.value(QStringLiteral("e")).toString().toLatin1());
    if (n.isEmpty() || e.isEmpty())
        return nullptr;
    BIGNUM *bn = BN_bin2bn(reinterpret_cast<const unsigned char *>(n.constData()), int(n.size()), nullptr);
    BIGNUM *be = BN_bin2bn(reinterpret_cast<const unsigned char *>(e.constData()), int(e.size()), nullptr);
    OSSL_PARAM_BLD *bld = OSSL_PARAM_BLD_new();
    OSSL_PARAM *params = nullptr;
    EVP_PKEY_CTX *ctx = nullptr;
    EVP_PKEY *key = nullptr;
    if (bn && be && bld && OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_N, bn)
        && OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_E, be)) {
        params = OSSL_PARAM_BLD_to_param(bld);
        ctx = EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr);
        if (params && ctx && EVP_PKEY_fromdata_init(ctx) == 1)
            EVP_PKEY_fromdata(ctx, &key, EVP_PKEY_PUBLIC_KEY, params);
    }
    EVP_PKEY_CTX_free(ctx);
    OSSL_PARAM_free(params);
    OSSL_PARAM_BLD_free(bld);
    BN_free(bn);
    BN_free(be);
    return key;
}

bool verifyJwtSignature(const QByteArray &jwt, const QJsonObject &jwks, QString *error)
{
    const QList<QByteArray> parts = jwt.split('.');
    if (parts.size() != 3) {
        if (error) *error = QStringLiteral("malformed ID token");
        return false;
    }
    const QJsonObject header = decodeJwtPart(jwt, 0);
    if (header.value(QStringLiteral("alg")).toString() != QLatin1String("RS256")) {
        if (error) *error = QStringLiteral("unexpected ID token algorithm");
        return false;
    }
    const QString kid = header.value(QStringLiteral("kid")).toString();
    const QByteArray signedPart = parts.at(0) + '.' + parts.at(1);
    const QByteArray signature = fromBase64Url(parts.at(2));
    for (const QJsonValue &v : jwks.value(QStringLiteral("keys")).toArray()) {
        const QJsonObject jwk = v.toObject();
        if (jwk.value(QStringLiteral("kty")).toString() != QLatin1String("RSA"))
            continue;
        if (!kid.isEmpty() && jwk.value(QStringLiteral("kid")).toString() != kid)
            continue;
        EVP_PKEY *key = rsaKeyFromJwk(jwk);
        if (!key)
            continue;
        EVP_MD_CTX *md = EVP_MD_CTX_new();
        bool ok = md && EVP_DigestVerifyInit(md, nullptr, EVP_sha256(), nullptr, key) == 1
                  && EVP_DigestVerify(md, reinterpret_cast<const unsigned char *>(signature.constData()), size_t(signature.size()),
                                      reinterpret_cast<const unsigned char *>(signedPart.constData()), size_t(signedPart.size())) == 1;
        EVP_MD_CTX_free(md);
        EVP_PKEY_free(key);
        if (ok)
            return true;
    }
    if (error) *error = QStringLiteral("ID token signature not valid");
    return false;
}

bool validateIdToken(const QByteArray &jwt, const QJsonObject &jwks, const QString &issuer, const QString &clientId,
                     const QString &nonce, qint64 now, QJsonObject *claims, QString *error)
{
    if (!verifyJwtSignature(jwt, jwks, error))
        return false;
    const QJsonObject c = decodeJwtPart(jwt, 1);
    auto bad = [error](const QString &why) {
        if (error) *error = why;
        return false;
    };
    if (c.value(QStringLiteral("iss")).toString() != issuer)
        return bad(QStringLiteral("ID token issuer mismatch"));
    const QJsonValue aud = c.value(QStringLiteral("aud"));
    bool audOk = aud.toString() == clientId;
    if (aud.isArray()) {
        for (const QJsonValue &a : aud.toArray())
            audOk = audOk || a.toString() == clientId;
    }
    if (!audOk)
        return bad(QStringLiteral("ID token audience mismatch"));
    if (c.contains(QStringLiteral("azp")) && c.value(QStringLiteral("azp")).toString() != clientId)
        return bad(QStringLiteral("ID token azp mismatch"));
    const qint64 exp = qint64(c.value(QStringLiteral("exp")).toDouble());
    if (exp <= 0 || exp < now - 60)
        return bad(QStringLiteral("ID token expired (check date and time)"));
    if (!c.contains(QStringLiteral("iat")))
        return bad(QStringLiteral("ID token without iat"));
    if (c.value(QStringLiteral("nonce")).toString() != nonce)
        return bad(QStringLiteral("ID token nonce mismatch"));
    if (c.value(QStringLiteral("sub")).toString().isEmpty())
        return bad(QStringLiteral("ID token without subject"));
    if (claims)
        *claims = c;
    return true;
}

QString hostId()
{
    const QString path = Paths::hostIdFile();
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        const QString id = QString::fromLatin1(f.readAll()).trimmed();
        if (id.startsWith(QLatin1String("urn:")))
            return id;
    }
    const QString id = QStringLiteral("urn:uuid:") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    Paths::ensurePrivateDir(Paths::configDir());
    SecureFile::writeAtomic(path, id.toLatin1() + '\n');
    return id;
}

QByteArray formEncode(const QList<QPair<QString, QString>> &fields)
{
    QByteArray out;
    for (const auto &f : fields) {
        if (!out.isEmpty())
            out += '&';
        out += QUrl::toPercentEncoding(f.first) + '=' + QUrl::toPercentEncoding(f.second);
    }
    return out;
}

QString oauthErrorCode(const QByteArray &body)
{
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    const QJsonValue err = o.value(QStringLiteral("error"));
    if (err.isString())
        return err.toString();
    if (err.isObject()) {
        const QJsonObject e = err.toObject();
        const QString code = e.value(QStringLiteral("code")).toString();
        return code.isEmpty() ? e.value(QStringLiteral("type")).toString() : code;
    }
    return o.value(QStringLiteral("code")).toString();
}

}

// -------------------------------------------------------------------- sign-in

static const char kCallbackPage[] =
    "<!DOCTYPE html><html><head><meta name=\"viewport\" content=\"width=device-width\">"
    "<title>Ask</title></head><body style=\"font-family:sans-serif;text-align:center;background:#000;color:#fff\">"
    "<h2>%1</h2><p>%2</p></body></html>";

ChatGptSignIn::ChatGptSignIn(const ChatGptConfig &config, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_nam(nam)
{
}

ChatGptSignIn::~ChatGptSignIn()
{
    cancel();
}

bool ChatGptSignIn::start(QString *error)
{
    m_previous = ChatGptCredentials::load();
    m_registration = m_previous.clientId.isEmpty() || m_previous.subject.isEmpty();
    m_clientId = m_registration ? QString::fromLatin1(kRegistrationClient) : m_previous.clientId;
    m_state = Oidc::randomToken(32);
    m_nonce = Oidc::randomToken(32);
    m_verifier = Oidc::randomToken(64);
    m_done = false;
    m_callbackSeen = false;

    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::LocalHost, quint16(m_config.port)) && !m_server->listen(QHostAddress::LocalHost, 0)) {
        if (error) *error = m_server->errorString();
        delete m_server;
        m_server = nullptr;
        return false;
    }
    m_port = m_server->serverPort();
    connect(m_server, &QTcpServer::newConnection, this, &ChatGptSignIn::onConnection);
    m_redirectUri = QStringLiteral("http://127.0.0.1:%1/auth/callback").arg(m_port);

    QUrlQuery q;
    auto add = [&q](const QString &k, const QString &v) {
        q.addQueryItem(k, QString::fromLatin1(QUrl::toPercentEncoding(v)));
    };
    add(QStringLiteral("response_type"), QStringLiteral("code"));
    add(QStringLiteral("client_id"), m_clientId);
    add(QStringLiteral("redirect_uri"), m_redirectUri);
    add(QStringLiteral("scope"), QString::fromLatin1(kScopes));
    add(QStringLiteral("resource"), QString::fromLatin1(kResource));
    add(QStringLiteral("state"), QString::fromLatin1(m_state));
    add(QStringLiteral("nonce"), QString::fromLatin1(m_nonce));
    add(QStringLiteral("code_challenge"), QString::fromLatin1(Oidc::pkceChallenge(m_verifier)));
    add(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    add(QStringLiteral("ext_agent_host_id"), Oidc::hostId());
    if (m_registration) {
        add(QStringLiteral("agent_name_hint"), m_config.appName);
    } else {
        if (m_sendIdTokenHint && !m_previous.idToken.isEmpty())
            add(QStringLiteral("id_token_hint"), m_previous.idToken);
        if (!m_previous.email.isEmpty())
            add(QStringLiteral("login_hint"), m_previous.email);
    }
    m_authorizeUrl = QUrl(m_config.authBaseUrl + QStringLiteral("/api/accounts/authorize"));
    m_authorizeUrl.setQuery(q.query(QUrl::FullyEncoded), QUrl::StrictMode);
    return true;
}

void ChatGptSignIn::cancel()
{
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
}

void ChatGptSignIn::onConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket *s = m_server->nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, this, [this, s] { onSocketData(s); });
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        QTimer::singleShot(10000, s, [s] { s->abort(); });
    }
}

void ChatGptSignIn::onSocketData(QTcpSocket *socket)
{
    QByteArray buf = socket->property("buf").toByteArray() + socket->readAll();
    if (buf.size() > 16384) {
        socket->abort();
        return;
    }
    socket->setProperty("buf", buf);
    const int end = buf.indexOf("\r\n\r\n");
    if (end < 0)
        return;
    const QList<QByteArray> requestLine = buf.left(buf.indexOf("\r\n")).split(' ');
    QByteArray status = "404 Not Found";
    QString title = QStringLiteral("Not found");
    QString text;
    if (requestLine.size() >= 2 && requestLine.at(0) == "GET") {
        const QUrl url(QString::fromLatin1(requestLine.at(1)));
        if (url.path() == QLatin1String("/auth/callback")) {
            const QUrlQuery query(url);
            status = "200 OK";
            if (m_done || m_callbackSeen) {
                title = QStringLiteral("Ask");
                text = QStringLiteral("This sign-in was already handled.");
            } else if (query.queryItemValue(QStringLiteral("state")).toLatin1() != m_state) {
                title = QStringLiteral("Sign-in failed");
                text = QStringLiteral("The response did not match this sign-in. Start again on the watch.");
            } else if (query.hasQueryItem(QStringLiteral("error"))) {
                title = QStringLiteral("Sign-in cancelled");
                text = QStringLiteral("You can close this page.");
            } else {
                title = QStringLiteral("Signed in");
                text = QStringLiteral("Return to the watch. You can close this page.");
            }
            const QString html = QString::fromLatin1(kCallbackPage).arg(title, text);
            const QByteArray body = html.toUtf8();
            socket->write("HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
                          "Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
            if (!m_done && !m_callbackSeen)
                handleCallback(query);
            return;
        }
    }
    socket->write("HTTP/1.1 " + status + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
}

void ChatGptSignIn::handleCallback(const QUrlQuery &query)
{
    if (m_done)
        return;
    if (query.queryItemValue(QStringLiteral("state")).toLatin1() != m_state) {
        finishFail(QStringLiteral("The sign-in response did not match (state). Try again."));
        return;
    }
    m_callbackSeen = true;
    const QString err = query.queryItemValue(QStringLiteral("error"));
    if (!err.isEmpty()) {
        finishFail(err == QLatin1String("access_denied") ? QStringLiteral("Sign-in was cancelled or access was denied.")
                                                          : QStringLiteral("Sign-in failed: %1").arg(err));
        return;
    }
    const QString issued = query.queryItemValue(QStringLiteral("client_id"));
    if (m_registration) {
        if (issued.isEmpty() || issued == QLatin1String(kRegistrationClient)) {
            finishFail(QStringLiteral("Registration incomplete: no client ID came back. Try again."));
            return;
        }
        m_clientId = issued;
    } else if (!issued.isEmpty() && issued != m_clientId) {
        finishFail(QStringLiteral("The sign-in returned a different client. Nothing was changed."));
        return;
    }
    const QString code = query.queryItemValue(QStringLiteral("code"));
    if (code.isEmpty()) {
        finishFail(QStringLiteral("No authorization code came back."));
        return;
    }
    if (m_server)
        m_server->close();
    emit callbackReceived();
    exchange(code);
}

void ChatGptSignIn::exchange(const QString &code)
{
    QNetworkRequest req(QUrl(m_config.authBaseUrl + QStringLiteral("/api/accounts/oauth/token")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader("accept", "application/json");
    req.setTransferTimeout(30000);
    const QByteArray body = Oidc::formEncode({
        {QStringLiteral("grant_type"), QStringLiteral("authorization_code")},
        {QStringLiteral("client_id"), m_clientId},
        {QStringLiteral("code"), code},
        {QStringLiteral("code_verifier"), QString::fromLatin1(m_verifier)},
        {QStringLiteral("redirect_uri"), m_redirectUri},
        {QStringLiteral("resource"), QString::fromLatin1(kResource)},
    });
    QNetworkReply *reply = m_nam->post(req, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        if (status != 200) {
            const QString code = Oidc::oauthErrorCode(data);
            if (code == QLatin1String("invalid_grant"))
                finishFail(QStringLiteral("The sign-in code was not accepted. Start again."));
            else if (status == 0)
                finishFail(QStringLiteral("No connection to the sign-in server: %1").arg(reply->errorString()));
            else
                finishFail(QStringLiteral("Token exchange failed (HTTP %1 %2)").arg(status).arg(code));
            return;
        }
        onTokens(QJsonDocument::fromJson(data).object());
    });
}

void ChatGptSignIn::onTokens(const QJsonObject &tokens)
{
    if (tokens.value(QStringLiteral("access_token")).toString().isEmpty()
        || tokens.value(QStringLiteral("id_token")).toString().isEmpty()) {
        finishFail(QStringLiteral("The token response is incomplete."));
        return;
    }
    QNetworkRequest req(QUrl(m_config.authBaseUrl + QStringLiteral("/.well-known/jwks.json")));
    req.setTransferTimeout(30000);
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, tokens] {
        reply->deleteLater();
        const QJsonObject jwks = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError || jwks.isEmpty()) {
            finishFail(QStringLiteral("Could not load the sign-in keys to check the ID token."));
            return;
        }
        finishWithJwks(tokens, jwks);
    });
}

static qint64 parseTime(const QJsonValue &v)
{
    if (v.isDouble())
        return qint64(v.toDouble());
    if (v.isString()) {
        bool ok = false;
        const qint64 n = v.toString().toLongLong(&ok);
        if (ok)
            return n;
        const QDateTime dt = QDateTime::fromString(v.toString(), Qt::ISODateWithMs);
        if (dt.isValid())
            return dt.toSecsSinceEpoch();
    }
    return 0;
}

void ChatGptSignIn::finishWithJwks(const QJsonObject &tokens, const QJsonObject &jwks)
{
    const QByteArray idToken = tokens.value(QStringLiteral("id_token")).toString().toLatin1();
    QJsonObject claims;
    QString why;
    const qint64 now = nowSecs();
    if (!Oidc::validateIdToken(idToken, jwks, m_config.authBaseUrl, m_clientId, QString::fromLatin1(m_nonce), now, &claims, &why)) {
        finishFail(QStringLiteral("Sign-in rejected: %1").arg(why));
        return;
    }
    const QString subject = claims.value(QStringLiteral("sub")).toString();
    if (!m_registration && subject != m_previous.subject) {
        finishFail(QStringLiteral("That is a different ChatGPT account. Use \"Forget account\" first to switch."));
        return;
    }
    ChatGptCredentials c = m_registration ? ChatGptCredentials() : m_previous;
    if (m_registration)
        c.planAcknowledged = false;
    c.email = claims.value(QStringLiteral("email")).toString(c.email);
    c.issuer = m_config.authBaseUrl;
    c.subject = subject;
    c.clientId = m_clientId;
    c.hostId = Oidc::hostId();
    c.idToken = QString::fromLatin1(idToken);
    c.accessToken = tokens.value(QStringLiteral("access_token")).toString();
    c.refreshToken = tokens.value(QStringLiteral("refresh_token")).toString();
    c.tokenType = tokens.value(QStringLiteral("token_type")).toString(QStringLiteral("Bearer"));
    c.scopes = tokens.value(QStringLiteral("scope")).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const int expiresIn = tokens.value(QStringLiteral("expires_in")).toInt(3600);
    c.expiresAt = now + expiresIn;
    c.earliestRefreshAt = parseTime(tokens.value(QStringLiteral("earliest_refresh_at")));
    c.savedAt = now;
    QString err;
    if (!c.save(&err)) {
        finishFail(QStringLiteral("Could not store the sign-in: %1").arg(err));
        return;
    }
    m_done = true;
    cancel();
    emit succeeded(c.email, c.planEnabled());
}

void ChatGptSignIn::finishFail(const QString &message)
{
    if (m_done)
        return;
    m_done = true;
    cancel();
    emit failed(message);
}

// -------------------------------------------------------------------- session

ChatGptSession::ChatGptSession(const ChatGptConfig &config, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_nam(nam)
{
    reload();
}

void ChatGptSession::reload()
{
    m_creds = ChatGptCredentials::load();
}

QString ChatGptSession::preferredModel(const QString &configured) const
{
    if (m_creds.models.isEmpty() || m_creds.models.contains(configured))
        return configured;
    return m_creds.models.first();
}

void ChatGptSession::acknowledgePlan()
{
    reload();
    if (m_creds.planAcknowledged)
        return;
    m_creds.planAcknowledged = true;
    m_creds.save();
    emit changed();
}

void ChatGptSession::withToken(QObject *context, bool forceRefresh, Callback callback)
{
    reload();
    ChatError e;
    if (!m_creds.hasTokens()) {
        e.kind = ErrorKind::SignInRequired;
        e.message = QStringLiteral("Not signed in with ChatGPT");
        QTimer::singleShot(0, context, [callback, e] { callback(QString(), e); });
        return;
    }
    if (!m_creds.planEnabled()) {
        e.kind = ErrorKind::PlanDisabled;
        e.message = QStringLiteral("ChatGPT plan usage is not enabled for this sign-in");
        QTimer::singleShot(0, context, [callback, e] { callback(QString(), e); });
        return;
    }
    const qint64 now = nowSecs();
    const bool fresh = m_creds.expiresAt - now > 60;
    const bool mayRefresh = now >= m_creds.earliestRefreshAt;
    if (!forceRefresh && (fresh || (!mayRefresh && m_creds.expiresAt > now))) {
        const QString token = m_creds.accessToken;
        QTimer::singleShot(0, context, [callback, token] { callback(token, ChatError()); });
        return;
    }
    m_waiting.append({QPointer<QObject>(context), callback});
    if (!m_refreshing)
        startRefresh(forceRefresh);
}

void ChatGptSession::startRefresh(bool force)
{
    m_refreshing = true;
    tryLockAndRefresh(force, 0);
}

void ChatGptSession::tryLockAndRefresh(bool force, int attempt)
{
    const QByteArray lockPath = QFile::encodeName(Paths::chatgptFile() + QStringLiteral(".lock"));
    if (m_lockFd < 0)
        m_lockFd = ::open(lockPath.constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (m_lockFd >= 0 && ::flock(m_lockFd, LOCK_EX | LOCK_NB) != 0) {
        if (attempt < 40) {
            QTimer::singleShot(250, this, [this, force, attempt] { tryLockAndRefresh(force, attempt + 1); });
            return;
        }
    }
    const QString before = m_creds.accessToken;
    reload();
    const qint64 now = nowSecs();
    if (m_creds.hasTokens() && m_creds.accessToken != before && m_creds.expiresAt - now > 60) {
        deliver(m_creds.accessToken, ChatError());
        return;
    }
    if (!force && m_creds.hasTokens() && m_creds.expiresAt - now > 60) {
        deliver(m_creds.accessToken, ChatError());
        return;
    }
    if (m_creds.refreshToken.isEmpty()) {
        ChatError e;
        e.kind = ErrorKind::SignInRequired;
        deliver(QString(), e);
        return;
    }
    QNetworkRequest req(QUrl(m_config.authBaseUrl + QStringLiteral("/api/accounts/oauth/token")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader("accept", "application/json");
    req.setTransferTimeout(30000);
    const QByteArray body = Oidc::formEncode({
        {QStringLiteral("grant_type"), QStringLiteral("refresh_token")},
        {QStringLiteral("client_id"), m_creds.clientId},
        {QStringLiteral("refresh_token"), m_creds.refreshToken},
        {QStringLiteral("resource"), QString::fromLatin1(kResource)},
    });
    QNetworkReply *reply = m_nam->post(req, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        ChatError e;
        if (status == 200) {
            const QJsonObject t = QJsonDocument::fromJson(data).object();
            const QString access = t.value(QStringLiteral("access_token")).toString();
            if (!access.isEmpty()) {
                const qint64 now = nowSecs();
                m_creds.accessToken = access;
                const QString rotated = t.value(QStringLiteral("refresh_token")).toString();
                if (!rotated.isEmpty())
                    m_creds.refreshToken = rotated;
                if (t.contains(QStringLiteral("id_token")))
                    m_creds.idToken = t.value(QStringLiteral("id_token")).toString();
                if (t.contains(QStringLiteral("scope")))
                    m_creds.scopes = t.value(QStringLiteral("scope")).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                m_creds.expiresAt = now + t.value(QStringLiteral("expires_in")).toInt(3600);
                m_creds.earliestRefreshAt = parseTime(t.value(QStringLiteral("earliest_refresh_at")));
                m_creds.savedAt = now;
                m_creds.save();
                deliver(access, ChatError());
                return;
            }
        }
        const QString code = Oidc::oauthErrorCode(data);
        static const QStringList terminal = {
            QStringLiteral("invalid_grant"), QStringLiteral("invalid_refresh_token"), QStringLiteral("token_expired"),
            QStringLiteral("refresh_token_expired"), QStringLiteral("refresh_token_invalidated"), QStringLiteral("refresh_token_reused"),
        };
        if (terminal.contains(code) || code == QLatin1String("invalid_client")) {
            m_creds.clearTokens();
            if (code == QLatin1String("invalid_client")) {
                m_creds.clientId.clear();
                m_creds.subject.clear();
            }
            m_creds.save();
            e.kind = ErrorKind::SignInRequired;
            e.code = code;
            e.message = QStringLiteral("The ChatGPT sign-in has expired. Sign in again.");
        } else if (status == 0) {
            e.kind = ErrorKind::Network;
            e.message = reply->errorString();
        } else {
            e.kind = status >= 500 ? ErrorKind::Server : ErrorKind::Unknown;
            e.httpStatus = status;
            e.code = code;
            e.message = QStringLiteral("Token refresh failed (HTTP %1)").arg(status);
        }
        deliver(QString(), e);
    });
}

void ChatGptSession::unlock()
{
    if (m_lockFd >= 0) {
        ::flock(m_lockFd, LOCK_UN);
        ::close(m_lockFd);
        m_lockFd = -1;
    }
}

void ChatGptSession::deliver(const QString &token, const ChatError &error)
{
    unlock();
    m_refreshing = false;
    const auto waiting = m_waiting;
    m_waiting.clear();
    for (const auto &w : waiting) {
        if (w.first)
            w.second(token, error);
    }
    emit changed();
}

void ChatGptSession::signOut(std::function<void(bool)> done)
{
    reload();
    const QString refresh = m_creds.refreshToken;
    const QString client = m_creds.clientId;
    auto finish = [this, done](bool revoked) {
        reload();
        m_creds.clearTokens();
        m_creds.save();
        emit changed();
        if (done)
            done(revoked);
    };
    if (refresh.isEmpty() || client.isEmpty()) {
        finish(true);
        return;
    }
    QNetworkRequest req(QUrl(m_config.authBaseUrl + QStringLiteral("/api/accounts/oauth/revoke")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setTransferTimeout(20000);
    const QByteArray body = Oidc::formEncode({
        {QStringLiteral("token"), refresh},
        {QStringLiteral("token_type_hint"), QStringLiteral("refresh_token")},
        {QStringLiteral("client_id"), client},
    });
    QNetworkReply *reply = m_nam->post(req, body);
    connect(reply, &QNetworkReply::finished, this, [reply, finish] {
        reply->deleteLater();
        finish(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200);
    });
}

void ChatGptSession::forget()
{
    QFile::remove(Paths::chatgptFile());
    reload();
    emit changed();
}

void ChatGptSession::fetchModels(std::function<void(const ChatError &)> done)
{
    withToken(this, false, [this, done](const QString &token, const ChatError &error) {
        if (token.isEmpty()) {
            if (done) done(error);
            return;
        }
        QNetworkRequest req(QUrl(m_config.apiBaseUrl + QStringLiteral("/models")));
        req.setRawHeader("authorization", "Bearer " + token.toUtf8());
        req.setTransferTimeout(20000);
        QNetworkReply *reply = m_nam->get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray data = reply->readAll();
            if (status != 200) {
                ChatError e = ChatErrors::fromHttp(status, data, {});
                if (!status)
                    e.kind = ErrorKind::Network;
                if (done) done(e);
                return;
            }
            const QJsonObject o = QJsonDocument::fromJson(data).object();
            QStringList slugs, names;
            for (const QJsonValue &v : o.value(QStringLiteral("models")).toArray()) {
                const QJsonObject m = v.toObject();
                if (m.value(QStringLiteral("visibility")).toString() != QLatin1String("list"))
                    continue;
                slugs << m.value(QStringLiteral("slug")).toString();
                names << m.value(QStringLiteral("display_name")).toString(slugs.last());
            }
            for (const QJsonValue &v : o.value(QStringLiteral("data")).toArray()) {
                slugs << v.toObject().value(QStringLiteral("id")).toString();
                names << slugs.last();
            }
            reload();
            m_creds.models = slugs;
            m_creds.modelNames = names;
            m_creds.save();
            emit changed();
            if (done) done(ChatError());
        });
    });
}
