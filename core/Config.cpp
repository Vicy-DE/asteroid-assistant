/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Config.h"
#include "Paths.h"
#include "SecureFile.h"

#include <QFile>
#include <QSettings>
#include <QUrl>

static const char kDefaultConfig[] = R"(; Ask (asteroid-assistant) settings. API keys live in secrets.conf, not here.

[main]
; anthropic (Claude API key), openai (OpenAI API key) or chatgpt (Sign in with ChatGPT)
provider=anthropic
; Speech language: auto, or an ISO-639-1 code such as de or en
language=auto
; countdown (send after countdown_ms), always (wait for Send) or never (send at once)
confirm=countdown
countdown_ms=2000
max_record_s=30
mic_device=source.droid
keep_last_audio=false
history_turns=8
history_keep_days=30
history_keep_count=50
setup_port=8080
; Empty: built-in prompt for short spoken answers
system_prompt_file=

[anthropic]
base_url=https://api.anthropic.com
model=claude-opus-5-5
effort=low
max_tokens=4096
api_version=2026-10-21
; default: on a refusal the API retries on Anthropic's fallback model; off: no fallback
fallbacks=default

[openai]
base_url=https://api.openai.com/v1
model=gpt-6.2-sol
effort=low
verbosity=low
max_output_tokens=4096

[chatgpt]
model=gpt-6.2-sol
effort=low
verbosity=low
api_base_url=https://api.openai.com/v1
auth_base_url=https://auth.openai.com
port=1455
app_name=Ask for AsteroidOS
web_flags=

[stt]
; Any OpenAI-compatible /audio/transcriptions endpoint, also a self-hosted server
base_url=https://api.openai.com/v1
path=/audio/transcriptions
model=gpt-transcribe
; auto: languages[] for gpt-transcribe, language for other models
language_field=auto
prompt=
keywords=
format=flac
; auto: stt_key if set, else openai_key for api.openai.com, else no key
key=auto
)";

static QString str(const QSettings &s, const char *key, const QString &def = QString())
{
    const QVariant v = s.value(QLatin1String(key));
    if (!v.isValid())
        return def;
    if (v.metaType().id() == QMetaType::QStringList)
        return v.toStringList().join(QStringLiteral(", ")).trimmed();
    return v.toString().trimmed();
}

static int num(const QSettings &s, const char *key, int def)
{
    bool ok = false;
    const int v = str(s, key).toInt(&ok);
    return ok ? v : def;
}

static bool flag(const QSettings &s, const char *key, bool def)
{
    const QString v = str(s, key).toLower();
    if (v.isEmpty())
        return def;
    return v == QLatin1String("true") || v == QLatin1String("1") || v == QLatin1String("on")
        || v == QLatin1String("yes") || v == QLatin1String("default");
}

static QString stripSlash(QString url)
{
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    return url;
}

QString SttConfig::url() const
{
    QString p = path.isEmpty() ? QStringLiteral("/audio/transcriptions") : path;
    if (!p.startsWith(QLatin1Char('/')))
        p.prepend(QLatin1Char('/'));
    return stripSlash(baseUrl) + p;
}

QString Config::defaultText()
{
    return QString::fromUtf8(kDefaultConfig);
}

Config Config::load()
{
    const QString file = Paths::configFile();
    if (!QFile::exists(file)) {
        Paths::ensurePrivateDir(Paths::configDir());
        // QSettings keeps no comments, so the file starts without them
        // (the commented version is assistant.conf.example in the sources).
        QByteArray plain;
        for (const QByteArray &line : QByteArray(kDefaultConfig).split('\n'))
            if (!line.startsWith(';'))
                plain += line + '\n';
        QFile f(file);
        if (f.open(QIODevice::WriteOnly))
            f.write(plain.trimmed() + '\n');
    }
    QSettings s(file, QSettings::IniFormat);
    Config c;

    s.beginGroup(QStringLiteral("main"));
    c.provider = str(s, "provider", QStringLiteral("anthropic")).toLower();
    c.language = str(s, "language", QStringLiteral("auto")).toLower();
    c.confirm = str(s, "confirm", QStringLiteral("countdown")).toLower();
    c.countdownMs = qBound(500, num(s, "countdown_ms", 2000), 10000);
    c.maxRecordS = qBound(3, num(s, "max_record_s", 30), 120);
    c.micDevice = str(s, "mic_device", QStringLiteral("source.droid"));
    c.keepLastAudio = flag(s, "keep_last_audio", false);
    c.historyTurns = qBound(2, num(s, "history_turns", 8), 40);
    c.historyKeepDays = qMax(1, num(s, "history_keep_days", 30));
    c.historyKeepCount = qMax(1, num(s, "history_keep_count", 50));
    c.setupPort = qBound(1024, num(s, "setup_port", 8080), 65535);
    c.systemPromptFile = str(s, "system_prompt_file");
    s.endGroup();

    s.beginGroup(QStringLiteral("anthropic"));
    c.anthropic.protocol = QStringLiteral("anthropic");
    c.anthropic.baseUrl = stripSlash(str(s, "base_url", QStringLiteral("https://api.anthropic.com")));
    c.anthropic.model = str(s, "model", QStringLiteral("claude-opus-5-5"));
    c.anthropic.effort = str(s, "effort", QStringLiteral("low"));
    c.anthropic.maxTokens = qBound(256, num(s, "max_tokens", 4096), 128000);
    c.anthropic.apiVersion = str(s, "api_version", QStringLiteral("2026-10-21"));
    c.anthropic.fallbacks = flag(s, "fallbacks", true);
    s.endGroup();

    s.beginGroup(QStringLiteral("openai"));
    c.openai.protocol = QStringLiteral("openai");
    c.openai.baseUrl = stripSlash(str(s, "base_url", QStringLiteral("https://api.openai.com/v1")));
    c.openai.model = str(s, "model", QStringLiteral("gpt-6.2-sol"));
    c.openai.effort = str(s, "effort", QStringLiteral("low"));
    c.openai.verbosity = str(s, "verbosity", QStringLiteral("low"));
    c.openai.maxTokens = qMax(0, num(s, "max_output_tokens", 4096));
    s.endGroup();

    s.beginGroup(QStringLiteral("chatgpt"));
    c.chatgpt.model = str(s, "model", QStringLiteral("gpt-6.2-sol"));
    c.chatgpt.effort = str(s, "effort", QStringLiteral("low"));
    c.chatgpt.verbosity = str(s, "verbosity", QStringLiteral("low"));
    c.chatgpt.apiBaseUrl = stripSlash(str(s, "api_base_url", QStringLiteral("https://api.openai.com/v1")));
    c.chatgpt.authBaseUrl = stripSlash(str(s, "auth_base_url", QStringLiteral("https://auth.openai.com")));
    c.chatgpt.port = qBound(1024, num(s, "port", 1455), 65535);
    c.chatgpt.appName = str(s, "app_name", QStringLiteral("Ask for AsteroidOS"));
    c.chatgpt.webFlags = str(s, "web_flags");
    s.endGroup();

    s.beginGroup(QStringLiteral("stt"));
    c.stt.baseUrl = stripSlash(str(s, "base_url", QStringLiteral("https://api.openai.com/v1")));
    c.stt.path = str(s, "path", QStringLiteral("/audio/transcriptions"));
    c.stt.model = str(s, "model", QStringLiteral("gpt-transcribe"));
    c.stt.languageField = str(s, "language_field", QStringLiteral("auto")).toLower();
    c.stt.prompt = str(s, "prompt");
    for (const QString &k : str(s, "keywords").split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (!k.trimmed().isEmpty())
            c.stt.keywords << k.trimmed();
    c.stt.format = str(s, "format", QStringLiteral("flac")).toLower();
    c.stt.keyChoice = str(s, "key", QStringLiteral("auto")).toLower();
    s.endGroup();
    c.stt.language = c.language;

    c.secrets = loadSecrets(&c.secretsError);
    c.anthropic.key = c.secrets.anthropicKey;
    c.openai.key = c.secrets.openaiKey;

    const bool openAiHost = QUrl(c.stt.baseUrl).host().compare(QLatin1String("api.openai.com"), Qt::CaseInsensitive) == 0;
    if (c.stt.keyChoice == QLatin1String("stt")) {
        c.stt.key = c.secrets.sttKey;
        c.stt.keyRequired = true;
    } else if (c.stt.keyChoice == QLatin1String("openai")) {
        c.stt.key = c.secrets.openaiKey;
        c.stt.keyRequired = true;
    } else if (c.stt.keyChoice == QLatin1String("none")) {
        c.stt.keyRequired = false;
    } else {
        c.stt.key = !c.secrets.sttKey.isEmpty() ? c.secrets.sttKey
                  : openAiHost ? c.secrets.openaiKey : QString();
        c.stt.keyRequired = openAiHost;
    }
    return c;
}

bool Config::setValue(const QString &key, const QVariant &value)
{
    Config::load();
    QSettings s(Paths::configFile(), QSettings::IniFormat);
    s.setValue(key, value);
    s.sync();
    return s.status() == QSettings::NoError;
}

QString Config::defaultSystemPrompt()
{
    return QStringLiteral(
        "You are a voice assistant on a smartwatch with a small round screen.\n"
        "The user's words come from speech recognition and may contain recognition errors; "
        "infer the intended meaning.\n"
        "Reply in the user's language. By default answer in at most three short sentences "
        "(about 50 words). Plain text only: no Markdown, no tables, no headings, no code "
        "blocks unless the user asks for them. If a complete answer needs more space, give "
        "the short version and offer to continue.");
}

QString Config::systemPrompt() const
{
    if (!systemPromptFile.isEmpty()) {
        QFile f(systemPromptFile);
        if (f.open(QIODevice::ReadOnly)) {
            const QString text = QString::fromUtf8(f.readAll()).trimmed();
            if (!text.isEmpty())
                return text;
        }
    }
    return defaultSystemPrompt();
}

static QMap<QString, QString> parseKeys(const QByteArray &data)
{
    QMap<QString, QString> out;
    bool inKeys = false;
    for (QByteArray line : data.split('\n')) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith(';'))
            continue;
        if (line.startsWith('[')) {
            inKeys = line == "[keys]";
            continue;
        }
        const int eq = line.indexOf('=');
        if (!inKeys || eq <= 0)
            continue;
        out.insert(QString::fromUtf8(line.left(eq).trimmed()), QString::fromUtf8(line.mid(eq + 1).trimmed()));
    }
    return out;
}

Secrets Config::loadSecrets(QString *error)
{
    Secrets s;
    const QString path = Paths::secretsFile();
    if (!QFile::exists(path))
        return s;
    QByteArray data;
    if (!SecureFile::readPrivate(path, &data, error))
        return s;
    const QMap<QString, QString> keys = parseKeys(data);
    s.anthropicKey = keys.value(QStringLiteral("anthropic_key"));
    s.openaiKey = keys.value(QStringLiteral("openai_key"));
    s.sttKey = keys.value(QStringLiteral("stt_key"));
    return s;
}

bool Config::saveSecrets(const QMap<QString, QString> &values, QString *error)
{
    if (!Paths::ensurePrivateDir(Paths::configDir())) {
        if (error) *error = QStringLiteral("cannot create the config directory");
        return false;
    }
    const QString path = Paths::secretsFile();
    QMap<QString, QString> keys;
    if (QFile::exists(path)) {
        QByteArray data;
        QString why;
        if (SecureFile::readPrivate(path, &data, &why))
            keys = parseKeys(data);
        else if (why != QLatin1String("permissions too open")) {
            if (error) *error = why;
            return false;
        }
    }
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (it.value() == QLatin1String("-"))
            keys.remove(it.key());
        else if (!it.value().isEmpty())
            keys.insert(it.key(), it.value());
    }
    QByteArray out = "# Ask API keys. Keep this file private (mode 0600).\n[keys]\n";
    for (auto it = keys.cbegin(); it != keys.cend(); ++it)
        out += it.key().toUtf8() + '=' + it.value().toUtf8() + '\n';
    return SecureFile::writeAtomic(path, out, error);
}
