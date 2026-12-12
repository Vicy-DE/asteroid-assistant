/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "SetupServer.h"
#include "Config.h"

#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

static const char kPage[] = R"(<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="referrer" content="no-referrer"><title>Ask setup</title>
<style>
body{font-family:sans-serif;background:#111;color:#eee;margin:0;padding:16px;max-width:560px}
h1{font-size:1.4em}label{display:block;margin:14px 0 4px}small{color:#aaa}
input,select{width:100%;box-sizing:border-box;padding:10px;font-size:1em;border-radius:6px;border:1px solid #555;background:#222;color:#eee}
button{margin-top:18px;width:100%;padding:12px;font-size:1.1em;border:0;border-radius:6px;background:#3a7bd5;color:#fff}
.msg{padding:10px;border-radius:6px;background:#442;margin:10px 0}.note{color:#bbb;font-size:.9em}
fieldset{border:1px solid #444;border-radius:6px;margin-top:16px}
</style></head><body>
<h1>Ask &ndash; set up the watch</h1>
%MSG%
<form method="post" action="/" autocomplete="off">
<label for="pin">PIN shown on the watch</label>
<input id="pin" name="pin" inputmode="numeric" pattern="[0-9]{6}" maxlength="6" required autofocus>
<label for="provider">Answer with</label>
<select id="provider" name="provider">
<option value="">keep the current setting</option>
<option value="anthropic">Claude (Claude API key)</option>
<option value="openai">OpenAI (OpenAI API key)</option>
<option value="chatgpt">ChatGPT plan (Continue with ChatGPT on the watch)</option>
</select>
<label for="ak">Claude API key</label>
<input id="ak" name="anthropic_key" type="password" placeholder="sk-ant-..." spellcheck="false">
<label for="ok">OpenAI API key</label>
<input id="ok" name="openai_key" type="password" placeholder="sk-..." spellcheck="false">
<small>Also used for speech to text at api.openai.com.</small>
<fieldset><legend>Speech to text (optional)</legend>
<label for="su">Server URL</label>
<input id="su" name="stt_base_url" placeholder="https://api.openai.com/v1" spellcheck="false">
<small>Any OpenAI-compatible /audio/transcriptions server, for example your own Whisper server.</small>
<label for="sk">Server API key</label>
<input id="sk" name="stt_key" type="password" spellcheck="false">
<label for="sm">Model</label>
<input id="sm" name="stt_model" placeholder="gpt-transcribe" spellcheck="false">
</fieldset>
<button type="submit">Save on the watch</button>
</form>
<p class="note">Empty fields keep their current value. The keys are stored only on the watch
(~/.config/asteroid-assistant/secrets.conf, readable only by the watch user).
This page uses plain HTTP inside your local network: use it only on a network you trust,
and use separate API keys with a spending limit for the watch.</p>
</body></html>)";

static const char kDonePage[] = R"(<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Ask setup</title>
<style>body{font-family:sans-serif;background:#111;color:#eee;padding:16px}</style></head>
<body><h1>%TITLE%</h1><p>%TEXT%</p></body></html>)";

static QString escapeHtml(const QString &s)
{
    return s.toHtmlEscaped();
}

SetupServer::SetupServer(QObject *parent)
    : QObject(parent)
{
    m_lifetime.setSingleShot(true);
    connect(&m_lifetime, &QTimer::timeout, this, [this] { stop(QStringLiteral("timeout")); });
}

SetupServer::~SetupServer()
{
    if (m_server) {
        m_server->close();
        delete m_server;
    }
}

bool SetupServer::start(quint16 port, int lifetimeSeconds, QString *error)
{
    stop(QString());
    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::AnyIPv4, port)) {
        if (error) *error = m_server->errorString();
        delete m_server;
        m_server = nullptr;
        return false;
    }
    m_port = m_server->serverPort();
    connect(m_server, &QTcpServer::newConnection, this, &SetupServer::onConnection);
    m_pin = QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(1000000), 6, 10, QLatin1Char('0'));
    m_failures = 0;
    m_lifetimeMs = lifetimeSeconds * 1000;
    m_started.start();
    m_lifetime.start(m_lifetimeMs);
    return true;
}

void SetupServer::stop(const QString &reason)
{
    m_lifetime.stop();
    if (!m_server)
        return;
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    m_pin.clear();
    if (!reason.isEmpty())
        emit stopped(reason);
}

QStringList SetupServer::urls() const
{
    QStringList out;
    if (!m_server)
        return out;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning) || (flags & QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry &e : iface.addressEntries()) {
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol)
                out << QStringLiteral("http://%1:%2/").arg(e.ip().toString()).arg(m_port);
        }
    }
    return out;
}

int SetupServer::remainingSeconds() const
{
    if (!m_server)
        return 0;
    return qMax<qint64>(0, (m_lifetimeMs - m_started.elapsed()) / 1000);
}

void SetupServer::onConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket *s = m_server->nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        QTimer::singleShot(15000, s, [s] { s->abort(); });
    }
}

void SetupServer::respond(QTcpSocket *socket, const QByteArray &status, const QString &html)
{
    const QByteArray body = html.toUtf8();
    socket->write("HTTP/1.1 " + status + "\r\n"
                  "Content-Type: text/html; charset=utf-8\r\n"
                  "Cache-Control: no-store\r\n"
                  "X-Frame-Options: DENY\r\n"
                  "Referrer-Policy: no-referrer\r\n"
                  "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'\r\n"
                  "Connection: close\r\n"
                  "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    socket->disconnectFromHost();
}

QString SetupServer::formPage(const QString &message) const
{
    QString page = QString::fromUtf8(kPage);
    page.replace(QStringLiteral("%MSG%"), message.isEmpty() ? QString()
                                                            : QStringLiteral("<div class=\"msg\">%1</div>").arg(escapeHtml(message)));
    return page;
}

void SetupServer::onData(QTcpSocket *socket)
{
    QByteArray buf = socket->property("buf").toByteArray() + socket->readAll();
    if (buf.size() > 32768) {
        respond(socket, "413 Payload Too Large", QString());
        return;
    }
    socket->setProperty("buf", buf);
    const int headerEnd = buf.indexOf("\r\n\r\n");
    if (headerEnd < 0)
        return;
    const QByteArray head = buf.left(headerEnd);
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
    const QByteArray method = request.value(0);
    const QByteArray path = request.value(1);
    int length = 0;
    for (const QByteArray &l : lines) {
        const int colon = l.indexOf(':');
        if (colon > 0 && l.left(colon).trimmed().toLower() == "content-length")
            length = l.mid(colon + 1).trimmed().toInt();
    }
    if (method == "GET" && (path == "/" || path.startsWith("/?"))) {
        respond(socket, "200 OK", formPage());
        return;
    }
    if (method != "POST" || !(path == "/" || path.startsWith("/?"))) {
        respond(socket, "404 Not Found", QString());
        return;
    }
    if (length < 0 || length > 16384) {
        respond(socket, "413 Payload Too Large", QString());
        return;
    }
    const QByteArray body = buf.mid(headerEnd + 4);
    if (body.size() < length)
        return;
    bool done = false;
    const QString message = handlePost(body.left(length), &done);
    if (done) {
        QString page = QString::fromUtf8(kDonePage);
        page.replace(QStringLiteral("%TITLE%"), QStringLiteral("Saved on the watch"));
        page.replace(QStringLiteral("%TEXT%"), escapeHtml(message));
        respond(socket, "200 OK", page);
        QTimer::singleShot(0, this, [this] { stop(QStringLiteral("saved")); });
        return;
    }
    if (m_failures >= maxFailures) {
        QString page = QString::fromUtf8(kDonePage);
        page.replace(QStringLiteral("%TITLE%"), QStringLiteral("Locked"));
        page.replace(QStringLiteral("%TEXT%"), QStringLiteral("Too many wrong PINs. Start the setup again on the watch."));
        respond(socket, "403 Forbidden", page);
        QTimer::singleShot(0, this, [this] { stop(QStringLiteral("locked")); });
        return;
    }
    respond(socket, "200 OK", formPage(message));
}

static bool validSecret(const QString &s)
{
    if (s.size() < 8 || s.size() > 512)
        return false;
    for (const QChar c : s) {
        if (c.unicode() <= 0x20 || c.unicode() >= 0x7f)
            return false;
    }
    return true;
}

static bool constantTimeEquals(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return diff == 0;
}

QString SetupServer::handlePost(const QByteArray &body, bool *done)
{
    *done = false;
    QByteArray form = body;
    form.replace('+', "%20");
    const QUrlQuery q(QString::fromLatin1(form));
    auto field = [&q](const char *name) {
        return q.queryItemValue(QLatin1String(name), QUrl::FullyDecoded).trimmed();
    };
    if (!constantTimeEquals(field("pin").toLatin1(), m_pin.toLatin1())) {
        ++m_failures;
        emit attempted(false);
        return QStringLiteral("Wrong PIN (%1 of %2 tries left).").arg(maxFailures - m_failures).arg(maxFailures);
    }
    emit attempted(true);

    QMap<QString, QString> secrets;
    QStringList items;
    const QString ak = field("anthropic_key");
    const QString ok = field("openai_key");
    const QString sk = field("stt_key");
    const QString provider = field("provider");
    const QString sttUrl = field("stt_base_url");
    const QString sttModel = field("stt_model");
    for (const auto &[name, value] : {std::pair{"anthropic_key", ak}, std::pair{"openai_key", ok}, std::pair{"stt_key", sk}}) {
        if (value.isEmpty())
            continue;
        if (!validSecret(value))
            return QStringLiteral("The %1 does not look like an API key (8 to 512 characters, no spaces).")
                .arg(QString::fromLatin1(name).replace(QLatin1Char('_'), QLatin1Char(' ')));
        secrets.insert(QString::fromLatin1(name), value);
    }
    if (!sttUrl.isEmpty()) {
        const QUrl u(sttUrl, QUrl::StrictMode);
        if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http")) || u.host().isEmpty())
            return QStringLiteral("The speech-to-text URL must start with http:// or https://.");
    }
    static const QStringList providers = {QStringLiteral("anthropic"), QStringLiteral("openai"), QStringLiteral("chatgpt")};
    if (!provider.isEmpty() && !providers.contains(provider))
        return QStringLiteral("Unknown provider.");
    if (secrets.isEmpty() && provider.isEmpty() && sttUrl.isEmpty() && sttModel.isEmpty())
        return QStringLiteral("Nothing to save: fill in at least one field.");

    QString err;
    if (!secrets.isEmpty() && !Config::saveSecrets(secrets, &err))
        return QStringLiteral("Could not store the keys: %1").arg(err);
    if (secrets.contains(QStringLiteral("anthropic_key"))) items << QStringLiteral("Claude API key");
    if (secrets.contains(QStringLiteral("openai_key"))) items << QStringLiteral("OpenAI API key");
    if (secrets.contains(QStringLiteral("stt_key"))) items << QStringLiteral("speech-to-text key");
    if (!provider.isEmpty()) {
        Config::setValue(QStringLiteral("main/provider"), provider);
        items << QStringLiteral("provider");
    }
    if (!sttUrl.isEmpty()) {
        QString url = sttUrl;
        while (url.endsWith(QLatin1Char('/')))
            url.chop(1);
        Config::setValue(QStringLiteral("stt/base_url"), url);
        items << QStringLiteral("speech-to-text server");
    }
    if (!sttModel.isEmpty()) {
        Config::setValue(QStringLiteral("stt/model"), sttModel);
        items << QStringLiteral("speech-to-text model");
    }
    *done = true;
    emit saved(items);
    return QStringLiteral("Saved: %1. You can close this page.").arg(items.join(QStringLiteral(", ")));
}
