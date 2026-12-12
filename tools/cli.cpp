/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
// Command line front end to the Ask backend, for tests over SSH.

#include "AnthropicProvider.h"
#include "AudioUtil.h"
#include "ChatGptAuth.h"
#include "Config.h"
#include "FlacEncoder.h"
#include "OpenAiProvider.h"
#include "Paths.h"
#include "Recorder.h"
#include "SetupServer.h"
#include "Store.h"
#include "SttClient.h"
#include "TextCleanup.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QTimer>

#include <cstdio>

static QTextStream out(stdout);
static QTextStream err(stderr);

static int usage()
{
    err << "usage: asteroid-assistant-cli <command>\n"
           "  health                      show the configuration (never the keys)\n"
           "  record [seconds] [file]     record from the microphone, write FLAC (default /tmp/ask.flac)\n"
           "  stt <file.flac|file.wav>    transcribe a file\n"
           "  ask [--provider P] <text>   ask a question, stream the answer\n"
           "  voice [seconds]             record, transcribe and ask\n"
           "  replay <anthropic|openai> <file.sse>   parse a recorded stream\n"
           "  chatgpt-signin [--port N]   Sign in with ChatGPT; prints the URL to open\n"
           "  chatgpt-status | chatgpt-models | chatgpt-signout\n"
           "  setup-server [seconds]      run the phone setup page\n";
    err.flush();
    return 2;
}

static ProviderConfig providerFor(const Config &c, const QString &name, ChatGptSession *session)
{
    if (name == QLatin1String("openai"))
        return c.openai;
    if (name == QLatin1String("chatgpt")) {
        ProviderConfig pc;
        pc.protocol = QStringLiteral("chatgpt");
        pc.baseUrl = c.chatgpt.apiBaseUrl;
        pc.model = session->preferredModel(c.chatgpt.model);
        pc.effort = c.chatgpt.effort;
        pc.verbosity = c.chatgpt.verbosity;
        pc.maxTokens = 0;
        return pc;
    }
    return c.anthropic;
}

static void printError(const char *what, const ChatError &e)
{
    err << what << " failed: kind=" << ChatErrors::kindName(e.kind) << " http=" << e.httpStatus;
    if (!e.code.isEmpty())
        err << " code=" << e.code;
    if (!e.type.isEmpty())
        err << " type=" << e.type;
    if (e.retryAfter >= 0)
        err << " retry_after=" << e.retryAfter;
    if (!e.requestId.isEmpty())
        err << " request_id=" << e.requestId;
    err << "\n  " << e.message << "\n";
    if (!e.partialText.isEmpty())
        err << "  partial: " << e.partialText.left(200) << "\n";
    err.flush();
}

static int ask(const Config &c, const QString &providerName, const QString &text, QNetworkAccessManager *nam, ChatGptSession *session)
{
    const ProviderConfig pc = providerFor(c, providerName, session);
    ChatProvider *p;
    if (providerName == QLatin1String("anthropic"))
        p = new AnthropicProvider(pc, nam);
    else
        p = new OpenAiProvider(pc, providerName == QLatin1String("chatgpt") ? OpenAiProvider::ChatGpt : OpenAiProvider::ApiKey, nam);
    if (auto *o = qobject_cast<OpenAiProvider *>(p))
        o->setTokenSource(session);
    QElapsedTimer clock;
    qint64 ttft = -1;
    int rc = 1;
    QObject::connect(p, &ChatProvider::delta, [&](const QString &d) {
        if (ttft < 0)
            ttft = clock.elapsed();
        out << d;
        out.flush();
    });
    QObject::connect(p, &ChatProvider::textReset, [&] {
        out << "\n[fallback: answer restarted]\n";
        out.flush();
    });
    QObject::connect(p, &ChatProvider::finished, [&](const ChatResult &r) {
        out << "\n";
        out.flush();
        err << "provider=" << providerName << " model=" << (r.model.isEmpty() ? pc.model : r.model) << " stop=" << r.stopReason
            << " ttft_ms=" << ttft << " total_ms=" << clock.elapsed() << " in=" << r.inputTokens << " out=" << r.outputTokens
            << " fallback=" << (r.fallbackUsed ? "yes" : "no") << " raw_bytes=" << r.raw.size() << "\n";
        if (r.stopReason == QLatin1String("refusal"))
            err << "refusal category=" << r.refusalCategory << "\n";
        err.flush();
        rc = 0;
        QCoreApplication::quit();
    });
    QObject::connect(p, &ChatProvider::failed, [&](const ChatError &e) {
        out << "\n";
        printError("ask", e);
        QCoreApplication::quit();
    });
    ChatRequest req;
    req.system = c.systemPrompt();
    const QDateTime now = QDateTime::currentDateTime();
    req.userText = QStringLiteral("[%1 %2, %3]\n%4").arg(now.toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                                                        now.timeZoneAbbreviation(), QLocale().name(), text);
    clock.start();
    p->start(req);
    QCoreApplication::exec();
    delete p;
    return rc;
}

static bool transcribe(const Config &c, const QByteArray &audio, const QString &name, QNetworkAccessManager *nam, QString *text)
{
    SttClient stt(c.stt, nam);
    QElapsedTimer clock;
    bool ok = false;
    QObject::connect(&stt, &SttClient::finished, [&](const QString &t, const QString &lang) {
        *text = t;
        err << "stt_ms=" << clock.elapsed() << " language=" << lang << " bytes=" << audio.size() << "\n";
        err.flush();
        ok = true;
        QCoreApplication::quit();
    });
    QObject::connect(&stt, &SttClient::failed, [&](const ChatError &e) {
        printError("stt", e);
        QCoreApplication::quit();
    });
    clock.start();
    const bool flac = audio.startsWith("fLaC");
    stt.transcribe(audio, flac ? QStringLiteral("audio/flac") : QStringLiteral("audio/wav"), name);
    QCoreApplication::exec();
    return ok;
}

static QByteArray record(const Config &c, int seconds, AudioUtil::Analysis *analysis)
{
    Recorder rec;
    QByteArray pcm;
    QObject::connect(&rec, &Recorder::started, [](int latency) {
        err << "recording (first buffer after " << latency << " ms)\n";
        err.flush();
    });
    QObject::connect(&rec, &Recorder::finished, [&](const QByteArray &data) {
        pcm = data;
        QCoreApplication::quit();
    });
    QObject::connect(&rec, &Recorder::failed, [](const QString &msg) {
        err << "microphone failed: " << msg << "\n";
        err.flush();
        QCoreApplication::quit();
    });
    rec.start(c.micDevice, seconds * 1000);
    QCoreApplication::exec();
    if (pcm.isEmpty())
        return QByteArray();
    *analysis = AudioUtil::analyze(pcm, Recorder::sampleRate);
    err << "recorded_ms=" << pcm.size() / 32 << " peak_db=" << analysis->peakDb << " floor_db=" << analysis->floorDb
        << " speech_ms=" << analysis->speechMs << " speech_db=" << analysis->speechDb << "\n";
    err.flush();
    return pcm;
}

static int health(const Config &c)
{
    auto yn = [](const QString &s) { return s.isEmpty() ? "missing" : "set"; };
    out << "config: " << Paths::configFile() << "\n";
    out << "secrets: " << Paths::secretsFile() << (c.secretsError.isEmpty() ? QString() : QStringLiteral(" (") + c.secretsError + ')') << "\n";
    out << "provider: " << c.provider << "\n";
    out << "  anthropic: " << c.anthropic.baseUrl << " model=" << c.anthropic.model << " effort=" << c.anthropic.effort
        << " fallbacks=" << (AnthropicProvider::useFallbacks(c.anthropic) ? "default" : "off") << " key=" << yn(c.secrets.anthropicKey) << "\n";
    out << "  openai: " << c.openai.baseUrl << " model=" << c.openai.model << " key=" << yn(c.secrets.openaiKey) << "\n";
    const ChatGptCredentials g = ChatGptCredentials::load();
    out << "  chatgpt: " << (g.hasTokens() ? "signed in" : g.clientId.isEmpty() ? "not registered" : "signed out")
        << (g.email.isEmpty() ? QString() : QStringLiteral(" as ") + g.email)
        << " plan=" << (g.planEnabled() ? "enabled" : "no")
        << (g.hasTokens() ? QStringLiteral(" access_expires_in=%1s").arg(g.expiresAt - QDateTime::currentSecsSinceEpoch()) : QString())
        << " model=" << c.chatgpt.model << "\n";
    out << "stt: " << c.stt.url() << " model=" << c.stt.model << " language=" << c.stt.language
        << " field=" << SttClient::languageField(c.stt) << " key=" << (c.stt.key.isEmpty() ? (c.stt.keyRequired ? "missing" : "none") : "set")
        << " usable=" << (c.stt.usable() ? "yes" : "no") << "\n";
    Store s;
    if (s.open(Paths::historyDb()))
        out << "history: " << s.conversations(1000).size() << " conversations in " << Paths::historyDb() << "\n";
    out.flush();
    return 0;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("asteroid-assistant-cli"));
    QStringList args = app.arguments().mid(1);
    if (args.isEmpty())
        return usage();
    const QString cmd = args.takeFirst();
    const Config c = Config::load();
    QNetworkAccessManager nam;
    ChatGptSession session(c.chatgpt, &nam);

    if (cmd == QLatin1String("health"))
        return health(c);

    if (cmd == QLatin1String("ask")) {
        QString provider = c.provider;
        if (args.size() >= 2 && args.first() == QLatin1String("--provider")) {
            args.takeFirst();
            provider = args.takeFirst();
        }
        if (args.isEmpty())
            return usage();
        return ask(c, provider, args.join(QLatin1Char(' ')), &nam, &session);
    }

    if (cmd == QLatin1String("stt")) {
        if (args.isEmpty())
            return usage();
        QFile f(args.first());
        if (!f.open(QIODevice::ReadOnly)) {
            err << "cannot read " << args.first() << "\n";
            return 1;
        }
        QString text;
        if (!transcribe(c, f.readAll(), QFileInfo(args.first()).fileName(), &nam, &text))
            return 1;
        out << text << "\n";
        return 0;
    }

    if (cmd == QLatin1String("record") || cmd == QLatin1String("voice")) {
        const int seconds = args.isEmpty() ? 5 : qBound(1, args.takeFirst().toInt(), 120);
        AudioUtil::Analysis a;
        const QByteArray pcm = record(c, seconds, &a);
        if (pcm.isEmpty())
            return 1;
        QByteArray clip = a.hasSpeech() ? AudioUtil::trimmed(pcm, a) : pcm;
        AudioUtil::normalize(clip);
        QString why;
        const QByteArray flac = FlacEncoder::encode(clip, Recorder::sampleRate, &why);
        err << "flac_bytes=" << flac.size() << " speech=" << (a.hasSpeech() ? "yes" : "no") << "\n";
        err.flush();
        if (cmd == QLatin1String("record")) {
            const QString path = args.isEmpty() ? QStringLiteral("/tmp/ask.flac") : args.first();
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly))
                return 1;
            f.write(flac);
            out << path << "\n";
            return 0;
        }
        if (!a.hasSpeech()) {
            err << "no speech detected\n";
            return 1;
        }
        QString text;
        if (!transcribe(c, flac, QStringLiteral("speech.flac"), &nam, &text))
            return 1;
        out << "Q: " << text << "\n";
        out.flush();
        if (AudioUtil::isLikelyHallucination(text, a)) {
            err << "dropped as a likely hallucination\n";
            return 1;
        }
        return ask(c, c.provider, text, &nam, &session);
    }

    if (cmd == QLatin1String("replay")) {
        if (args.size() < 2)
            return usage();
        QFile f(args.at(1));
        if (!f.open(QIODevice::ReadOnly))
            return 1;
        ChatProvider *p = args.first() == QLatin1String("anthropic")
                              ? static_cast<ChatProvider *>(new AnthropicProvider(c.anthropic, &nam))
                              : new OpenAiProvider(c.openai, OpenAiProvider::ApiKey, &nam);
        int rc = 1;
        QObject::connect(p, &ChatProvider::finished, [&](const ChatResult &r) {
            out << TextCleanup::forDisplay(r.text) << "\nstop=" << r.stopReason << " raw=" << r.raw << "\n";
            rc = 0;
        });
        QObject::connect(p, &ChatProvider::failed, [&](const ChatError &e) { printError("replay", e); });
        p->beginOffline();
        p->feed(f.readAll());
        p->endOfStream();
        out.flush();
        delete p;
        return rc;
    }

    if (cmd == QLatin1String("chatgpt-signin")) {
        ChatGptConfig gc = c.chatgpt;
        if (args.size() >= 2 && args.first() == QLatin1String("--port"))
            gc.port = args.at(1).toInt();
        ChatGptSignIn flow(gc, &nam);
        flow.setSendIdTokenHint(false);
        QString why;
        if (!flow.start(&why)) {
            err << "cannot listen: " << why << "\n";
            return 1;
        }
        int rc = 1;
        QObject::connect(&flow, &ChatGptSignIn::callbackReceived, [] {
            err << "callback received, exchanging the code\n";
            err.flush();
        });
        QObject::connect(&flow, &ChatGptSignIn::succeeded, [&](const QString &email, bool plan) {
            out << "SIGNED_IN " << email << " plan=" << (plan ? "enabled" : "not-enabled") << "\n";
            out.flush();
            rc = plan ? 0 : 3;
            session.reload();
            session.fetchModels([](const ChatError &) { QCoreApplication::quit(); });
        });
        QObject::connect(&flow, &ChatGptSignIn::failed, [&](const QString &msg) {
            err << "sign-in failed: " << msg << "\n";
            err.flush();
            QCoreApplication::quit();
        });
        QTimer::singleShot(10 * 60 * 1000, [] {
            err << "timed out\n";
            QCoreApplication::quit();
        });
        out << "PORT " << flow.port() << "\n";
        out << "URL " << flow.authorizeUrl().toString(QUrl::FullyEncoded) << "\n";
        out.flush();
        QCoreApplication::exec();
        return rc;
    }

    if (cmd == QLatin1String("chatgpt-status")) {
        const ChatGptCredentials g = ChatGptCredentials::load();
        out << "registered=" << (g.clientId.isEmpty() ? "no" : "yes") << " signed_in=" << (g.hasTokens() ? "yes" : "no")
            << " email=" << g.email << " plan=" << (g.planEnabled() ? "enabled" : "no")
            << " scopes=" << g.scopes.join(QLatin1Char(' ')) << " models=" << g.models.join(QLatin1Char(',')) << "\n";
        return 0;
    }

    if (cmd == QLatin1String("chatgpt-models")) {
        int rc = 1;
        session.fetchModels([&](const ChatError &e) {
            if (e.kind == ErrorKind::None) {
                session.reload();
                for (int i = 0; i < session.credentials().models.size(); ++i)
                    out << session.credentials().models.at(i) << "\t" << session.credentials().modelNames.value(i) << "\n";
                rc = 0;
            } else {
                printError("models", e);
            }
            QCoreApplication::quit();
        });
        QCoreApplication::exec();
        return rc;
    }

    if (cmd == QLatin1String("chatgpt-signout")) {
        session.signOut([](bool revoked) {
            out << (revoked ? "signed out, session revoked\n" : "signed out locally, revocation not confirmed\n");
            QCoreApplication::quit();
        });
        QCoreApplication::exec();
        out.flush();
        return 0;
    }

    if (cmd == QLatin1String("setup-server")) {
        const int seconds = args.isEmpty() ? 300 : args.first().toInt();
        SetupServer server;
        QString why;
        if (!server.start(quint16(c.setupPort), seconds, &why)) {
            err << "cannot listen: " << why << "\n";
            return 1;
        }
        out << "PIN " << server.pin() << "\n";
        for (const QString &u : server.urls())
            out << "URL " << u << "\n";
        out.flush();
        QObject::connect(&server, &SetupServer::saved, [](const QStringList &items) {
            out << "SAVED " << items.join(QStringLiteral(", ")) << "\n";
            out.flush();
        });
        QObject::connect(&server, &SetupServer::attempted, [](bool ok) {
            out << (ok ? "PIN ok\n" : "PIN wrong\n");
            out.flush();
        });
        QObject::connect(&server, &SetupServer::stopped, [](const QString &reason) {
            out << "STOPPED " << reason << "\n";
            out.flush();
            QCoreApplication::quit();
        });
        QCoreApplication::exec();
        return 0;
    }

    return usage();
}
