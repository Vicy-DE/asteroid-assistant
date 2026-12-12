/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Assistant.h"

#include "AnthropicProvider.h"
#include "AudioUtil.h"
#include "ChatGptAuth.h"
#include "FlacEncoder.h"
#include "OpenAiProvider.h"
#include "Paths.h"
#include "Recorder.h"
#include "SetupServer.h"
#include "SttClient.h"
#include "TextCleanup.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QTimeZone>
#include <QUrl>

static const char kSignInHelper[] = "/usr/bin/asteroid-assistant-signin";

Assistant::Assistant(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_recorder(new Recorder(this))
    , m_setup(new SetupServer(this))
{
    m_config = Config::load();
    m_chatgpt = new ChatGptSession(m_config.chatgpt, m_nam, this);
    connect(m_chatgpt, &ChatGptSession::changed, this, &Assistant::chatgptChanged);
    connect(m_chatgpt, &ChatGptSession::changed, this, &Assistant::configChanged);

    connect(m_recorder, &Recorder::started, this, [this](int latencyMs) {
        Q_UNUSED(latencyMs)
        if (m_state == State::Arming) {
            setState(State::Recording);
            emit listening();
        }
    });
    connect(m_recorder, &Recorder::level, this, [this](double v) {
        m_level = v;
        emit levelChanged();
    });
    connect(m_recorder, &Recorder::progress, this, [this](int ms) {
        m_recordMs = ms;
        emit recordMsChanged();
        if (!m_almostFullSent && ms >= maxRecordMs() - 5000) {
            m_almostFullSent = true;
            emit recordingAlmostFull();
        }
    });
    connect(m_recorder, &Recorder::finished, this, &Assistant::onRecorded);
    connect(m_recorder, &Recorder::failed, this, [this](const QString &msg) {
        setError(QStringLiteral("mic"), tr("Microphone not available"), msg, QStringLiteral("none"));
    });

    m_watchdog.setSingleShot(true);
    m_watchdog.setInterval(90000);
    connect(&m_watchdog, &QTimer::timeout, this, [this] {
        m_recorder->cancel();
        if (m_stt)
            m_stt->cancel();
        if (m_provider)
            m_provider->cancel();
        setError(QStringLiteral("watchdog"), tr("Took too long"), tr("The request was stopped after 90 seconds."),
                 QStringLiteral("retry"));
    });

    m_retryTimer.setInterval(1000);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        if (--m_retryIn <= 0) {
            m_retryTimer.stop();
            m_retryIn = 0;
            emit retryInChanged();
            retry();
            return;
        }
        emit retryInChanged();
    });

    m_answerFlush.setSingleShot(true);
    m_answerFlush.setInterval(100);
    connect(&m_answerFlush, &QTimer::timeout, this, &Assistant::answerChanged);

    m_setupTick.setInterval(1000);
    connect(&m_setupTick, &QTimer::timeout, this, &Assistant::setupChanged);
    connect(m_setup, &SetupServer::saved, this, [this](const QStringList &items) {
        m_setupStatus = tr("Saved: %1").arg(items.join(QStringLiteral(", ")));
        reloadConfig();
        emit setupSaved();
    });
    connect(m_setup, &SetupServer::stopped, this, [this](const QString &reason) {
        m_setupTick.stop();
        if (reason == QLatin1String("timeout"))
            m_setupStatus = tr("Stopped after 5 minutes.");
        else if (reason == QLatin1String("locked"))
            m_setupStatus = tr("Stopped after %1 wrong PINs.").arg(SetupServer::maxFailures);
        emit setupChanged();
    });
    connect(m_setup, &SetupServer::attempted, this, [this](bool ok) {
        if (!ok)
            m_setupStatus = tr("Wrong PIN entered (%1 left)").arg(SetupServer::maxFailures - m_setup->failedAttempts());
        emit setupChanged();
    });

    QString err;
    if (m_store.open(Paths::historyDb(), &err))
        m_store.applyRetention(m_config.historyKeepDays, m_config.historyKeepCount);
    loadHistory();
    if (m_chatgpt->signedIn() && m_chatgpt->credentials().models.isEmpty())
        m_chatgpt->fetchModels(nullptr);
}

Assistant::~Assistant()
{
    m_recorder->cancel();
}

QString Assistant::state() const
{
    switch (m_state) {
    case State::Idle: return QStringLiteral("idle");
    case State::Arming: return QStringLiteral("arming");
    case State::Recording: return QStringLiteral("recording");
    case State::Transcribing: return QStringLiteral("transcribing");
    case State::Confirm: return QStringLiteral("confirm");
    case State::Requesting: return QStringLiteral("requesting");
    case State::Streaming: return QStringLiteral("streaming");
    case State::Done: return QStringLiteral("done");
    case State::Error: return QStringLiteral("error");
    }
    return QString();
}

bool Assistant::busy() const
{
    switch (m_state) {
    case State::Arming:
    case State::Recording:
    case State::Transcribing:
    case State::Requesting:
    case State::Streaming:
        return true;
    default:
        return false;
    }
}

bool Assistant::holdsQuit() const
{
    return busy() || m_retryTimer.isActive();
}

void Assistant::noteQuitRefused()
{
    m_quitRefused = true;
}

void Assistant::setState(State s)
{
    if (m_state == s)
        return;
    const bool wasBusy = busy();
    m_state = s;
    if (busy() && !wasBusy)
        m_watchdog.start();
    else if (!busy())
        m_watchdog.stop();
    emit stateChanged();
}

QString Assistant::answer() const
{
    return TextCleanup::forDisplay(m_answer);
}

void Assistant::setTranscript(const QString &text)
{
    if (m_transcript == text)
        return;
    m_transcript = text;
    emit transcriptChanged();
}

void Assistant::setError(const QString &kind, const QString &title, const QString &text, const QString &action)
{
    m_errorKind = kind;
    m_errorTitle = title;
    m_errorText = text;
    m_errorAction = action;
    emit errorChanged();
    setState(State::Error);
}

// ------------------------------------------------------------------ recording

void Assistant::startRecording()
{
    if (busy())
        return;
    m_retryTimer.stop();
    m_appendMode = false;
    m_almostFullSent = false;
    m_recordMs = 0;
    m_level = 0;
    emit recordMsChanged();
    emit levelChanged();
    setState(State::Arming);
    m_recorder->start(m_config.micDevice, maxRecordMs());
    prewarm();
}

void Assistant::appendRecording()
{
    if (m_state != State::Confirm)
        return;
    startRecording();
    m_appendMode = true;
    emit stateChanged();
}

void Assistant::stopRecording()
{
    if (m_state == State::Arming || m_state == State::Recording)
        m_recorder->stop();
}

void Assistant::cancelRecording()
{
    if (m_state != State::Arming && m_state != State::Recording)
        return;
    m_recorder->cancel();
    const bool append = m_appendMode;
    m_appendMode = false;
    if (append)
        setState(State::Confirm);
    else
        setState(m_conversation ? State::Done : State::Idle);
}

void Assistant::onRecorded(const QByteArray &pcm)
{
    if (m_state != State::Arming && m_state != State::Recording)
        return;
    const AudioUtil::Analysis a = AudioUtil::analyze(pcm, Recorder::sampleRate);
    if (qEnvironmentVariableIsSet("ASTEROID_ASSISTANT_DEBUG"))
        qDebug("recorded %lld ms: peak %.1f dB, floor %.1f dB, speech %d ms at %.1f dB",
               qint64(pcm.size() / 32), a.peakDb, a.floorDb, a.speechMs, a.speechDb);
    if (!a.hasSpeech()) {
        setError(QStringLiteral("nospeech"), tr("Didn't catch that"), tr("Hold the button while you speak."),
                 QStringLiteral("none"));
        return;
    }
    QByteArray clip = AudioUtil::trimmed(pcm, a);
    AudioUtil::normalize(clip);
    m_clipSpeechDb = a.speechDb;
    m_clipSpeechMs = a.speechMs;
    QString err;
    if (m_config.stt.format == QLatin1String("wav")) {
        m_clip = AudioUtil::wav(clip, Recorder::sampleRate);
    } else {
        m_clip = FlacEncoder::encode(clip, Recorder::sampleRate, &err);
        if (m_clip.isEmpty())
            m_clip = AudioUtil::wav(clip, Recorder::sampleRate);
    }
    const bool flac = m_clip.startsWith("fLaC");
    m_clipMime = flac ? QStringLiteral("audio/flac") : QStringLiteral("audio/wav");
    m_clipName = flac ? QStringLiteral("speech.flac") : QStringLiteral("speech.wav");
    if (m_config.keepLastAudio) {
        QDir().mkpath(Paths::cacheDir());
        QFile f(Paths::cacheDir() + (flac ? QStringLiteral("/last.flac") : QStringLiteral("/last.wav")));
        if (f.open(QIODevice::WriteOnly))
            f.write(m_clip);
    }
    transcribe();
}

void Assistant::transcribe()
{
    if (!m_config.stt.usable()) {
        setError(QStringLiteral("stt_setup"), tr("Speech to text not set up"),
                 tr("Add an OpenAI API key or a speech-to-text server (Settings, Set up from phone). "
                    "A ChatGPT sign-in cannot be used for speech to text."),
                 QStringLiteral("setup"));
        return;
    }
    if (!m_stt) {
        m_stt = new SttClient(m_config.stt, m_nam, this);
        connect(m_stt, &SttClient::finished, this, [this](const QString &text, const QString &) { onTranscript(text); });
        connect(m_stt, &SttClient::failed, this, [this](const ChatError &e) { applyChatError(e, true); });
    }
    m_retryStt = true;
    setState(State::Transcribing);
    m_sttClock.start();
    m_stt->transcribe(m_clip, m_clipMime, m_clipName);
}

void Assistant::onTranscript(const QString &text)
{
    if (m_state != State::Transcribing)
        return;
    m_sttMs = int(m_sttClock.elapsed());
    AudioUtil::Analysis a;
    a.speechDb = m_clipSpeechDb;
    a.speechMs = m_clipSpeechMs;
    if (text.trimmed().isEmpty() || AudioUtil::isLikelyHallucination(text, a)) {
        if (m_appendMode) {
            m_appendMode = false;
            setState(State::Confirm);
            return;
        }
        setError(QStringLiteral("nospeech"), tr("Didn't catch that"), tr("Try again a little closer to the watch."),
                 QStringLiteral("none"));
        return;
    }
    if (m_appendMode)
        setTranscript(m_transcript + QLatin1Char(' ') + text.trimmed());
    else
        setTranscript(text.trimmed());
    m_appendMode = false;
    if (m_config.confirm == QLatin1String("never"))
        send();
    else
        setState(State::Confirm);
}

// ------------------------------------------------------------------- requests

void Assistant::send()
{
    if (m_state != State::Confirm || m_transcript.trimmed().isEmpty())
        return;
    sendText(m_transcript.trimmed());
}

void Assistant::sendText(const QString &text)
{
    if (busy() || text.trimmed().isEmpty())
        return;
    if (!ready()) {
        setError(QStringLiteral("setup"), tr("Setup needed"), setupHint(),
                 provider() == QLatin1String("chatgpt") ? QStringLiteral("signin") : QStringLiteral("setup"));
        return;
    }
    // A conversation belongs to one provider and model, and history is never
    // edited: a full or foreign conversation continues as a new one.
    if (m_conversation) {
        const ConversationInfo info = m_store.conversation(m_conversation);
        if (info.protocol != currentProtocol() || info.model != model() || m_turns.size() >= m_config.historyTurns) {
            m_conversation = 0;
            m_turns.clear();
            emit conversationChanged();
        }
    }
    m_question = text.trimmed();
    emit questionChanged();
    const QDateTime now = QDateTime::currentDateTime();
    m_userContent = QStringLiteral("[%1 %2, %3]\n%4")
                        .arg(now.toString(QStringLiteral("yyyy-MM-dd HH:mm")), now.timeZoneAbbreviation(),
                             QLocale().name(), m_question);
    m_autoRetried = false;
    startRequest();
}

QString Assistant::currentProtocol() const
{
    return m_config.provider;
}

ChatProvider *Assistant::createProvider()
{
    if (m_config.provider == QLatin1String("openai"))
        return new OpenAiProvider(m_config.openai, OpenAiProvider::ApiKey, m_nam, this);
    if (m_config.provider == QLatin1String("chatgpt")) {
        ProviderConfig pc;
        pc.protocol = QStringLiteral("chatgpt");
        pc.baseUrl = m_config.chatgpt.apiBaseUrl;
        pc.model = model();
        pc.effort = m_config.chatgpt.effort;
        pc.verbosity = m_config.chatgpt.verbosity;
        pc.maxTokens = 0;
        auto *p = new OpenAiProvider(pc, OpenAiProvider::ChatGpt, m_nam, this);
        p->setTokenSource(m_chatgpt);
        return p;
    }
    return new AnthropicProvider(m_config.anthropic, m_nam, this);
}

void Assistant::startRequest()
{
    m_retryTimer.stop();
    if (m_provider) {
        m_provider->disconnect(this);
        m_provider->cancel();
        m_provider->deleteLater();
    }
    m_provider = createProvider();
    connect(m_provider, &ChatProvider::delta, this, &Assistant::onDelta);
    connect(m_provider, &ChatProvider::textReset, this, [this] {
        m_answer.clear();
        emit answerChanged();
    });
    connect(m_provider, &ChatProvider::finished, this, &Assistant::onResult);
    connect(m_provider, &ChatProvider::failed, this, &Assistant::onFailure);

    ChatRequest req;
    req.system = m_config.systemPrompt();
    for (ChatTurn t : std::as_const(m_turns)) {
        if (t.role == QLatin1String("user") && !t.raw.isEmpty())
            t.text = QString::fromUtf8(t.raw);
        req.history.append(t);
    }
    req.userText = m_userContent;
    resetAnswer();
    m_retryStt = false;
    m_ttftMs = 0;
    setState(State::Requesting);
    m_requestClock.start();
    m_provider->start(req);
}

void Assistant::resetAnswer()
{
    m_answer.clear();
    m_canContinue = false;
    emit answerChanged();
}

void Assistant::onDelta(const QString &text)
{
    if (m_state == State::Requesting) {
        m_ttftMs = int(m_requestClock.elapsed());
        setState(State::Streaming);
    }
    m_answer += text;
    if (!m_answerFlush.isActive())
        m_answerFlush.start();
}

void Assistant::onResult(const ChatResult &result)
{
    m_answerFlush.stop();
    if (result.stopReason == QLatin1String("refusal")) {
        m_answer.clear();
        emit answerChanged();
        setError(QStringLiteral("refusal"), tr("Declined"), tr("The model declined this request."), QStringLiteral("newchat"));
        return;
    }
    m_answer = result.text;
    m_canContinue = result.stopReason == QLatin1String("max_tokens");
    if (m_canContinue)
        m_answer += QChar(0x2026);

    if (m_store.isOpen()) {
        if (!m_conversation)
            m_conversation = m_store.createConversation(TextCleanup::shortTitle(m_question), currentProtocol(), model());
        TurnStats userStats;
        userStats.sttMs = m_sttMs;
        m_store.addTurn(m_conversation, QStringLiteral("user"), m_question, m_userContent.toUtf8(), userStats);
        TurnStats stats;
        stats.ttftMs = m_ttftMs;
        stats.totalMs = int(m_requestClock.elapsed());
        stats.inTokens = result.inputTokens;
        stats.outTokens = result.outputTokens;
        m_store.addTurn(m_conversation, QStringLiteral("assistant"), result.text, result.raw, stats);
    }
    ChatTurn u{QStringLiteral("user"), m_question, m_userContent.toUtf8()};
    ChatTurn a{QStringLiteral("assistant"), result.text, result.raw};
    m_turns << u << a;
    m_sttMs = 0;
    emit answerChanged();
    emit conversationChanged();
    setState(State::Done);
    loadHistory();
    emit answerReady();
}

void Assistant::onFailure(const ChatError &error)
{
    m_answerFlush.stop();
    if (!error.partialText.isEmpty())
        m_answer = error.partialText;
    emit answerChanged();
    applyChatError(error, false);
}

void Assistant::applyChatError(const ChatError &e, bool stt)
{
    m_retryStt = stt;
    const QString what = stt ? tr("speech to text") : providerLabel();
    QString title, text, action = QStringLiteral("retry");
    const QString detail = e.message.isEmpty() ? QString() : QStringLiteral("\n") + e.message.left(160);
    switch (e.kind) {
    case ErrorKind::Network:
        title = tr("No connection");
        text = tr("Wi-Fi or Bluetooth is not connected. Your question is kept.");
        break;
    case ErrorKind::Tls:
        title = tr("Secure connection failed");
        text = e.message;
        break;
    case ErrorKind::Clock:
        title = tr("Check date and time");
        text = tr("The server certificate does not fit the watch's clock.");
        break;
    case ErrorKind::Timeout:
    case ErrorKind::Stalled:
        title = tr("No response");
        text = tr("%1 did not answer in time.").arg(what);
        break;
    case ErrorKind::StreamBroken:
        title = tr("Connection lost");
        text = tr("The answer was cut off.");
        break;
    case ErrorKind::Auth:
        if (!stt && provider() == QLatin1String("chatgpt")) {
            title = tr("Sign in again");
            text = tr("ChatGPT did not accept the sign-in.");
            action = QStringLiteral("signin");
        } else {
            title = tr("API key rejected");
            text = tr("%1 did not accept the key. Enter it again in Settings.").arg(what);
            action = QStringLiteral("setup");
        }
        break;
    case ErrorKind::Permission:
        title = tr("Not allowed");
        text = e.message.isEmpty() ? tr("This key may not use this model or endpoint.") : e.message.left(200);
        action = QStringLiteral("none");
        break;
    case ErrorKind::Region:
        title = tr("Not available here");
        text = tr("The service is not available in this country or region.");
        action = QStringLiteral("none");
        break;
    case ErrorKind::NotFound:
        title = tr("Model not found");
        text = stt ? m_config.stt.model : model();
        action = QStringLiteral("none");
        break;
    case ErrorKind::BadRequest:
        title = tr("Request rejected");
        text = e.message.left(200);
        action = QStringLiteral("none");
        break;
    case ErrorKind::RateLimit:
        title = tr("Rate limit");
        if (e.retryAfter >= 0 && e.retryAfter <= 10) {
            text = tr("Trying again shortly.");
            setError(QStringLiteral("rate_limit"), title, text, QStringLiteral("retry"));
            scheduleRetry(qMax(1, e.retryAfter));
            return;
        }
        text = e.retryAfter > 0 ? tr("Try again in %1 s.").arg(e.retryAfter) : tr("Too many requests. Try again later.");
        break;
    case ErrorKind::UsageLimit:
        title = tr("Usage limit reached");
        text = tr("Your ChatGPT plan or this app's limit is used up.\nManage usage: chatgpt.com/settings/usage");
        action = QStringLiteral("usage");
        break;
    case ErrorKind::Billing:
        title = tr("Billing problem");
        text = tr("Check the credits or the spending limit for this key.");
        action = QStringLiteral("none");
        break;
    case ErrorKind::Overloaded:
    case ErrorKind::Server:
        title = e.kind == ErrorKind::Overloaded ? tr("Service busy") : tr("Server error");
        text = tr("%1 has a problem right now.").arg(what) + detail;
        if (!m_autoRetried) {
            m_autoRetried = true;
            setError(ChatErrors::kindName(e.kind), title, tr("Trying again shortly."), QStringLiteral("retry"));
            scheduleRetry(2);
            return;
        }
        break;
    case ErrorKind::NotConfigured:
        title = tr("Setup needed");
        text = stt ? tr("Add an OpenAI API key or a speech-to-text server.") : setupHint();
        action = QStringLiteral("setup");
        break;
    case ErrorKind::SignInRequired:
        title = tr("Sign in with ChatGPT");
        text = e.message.isEmpty() ? tr("The ChatGPT sign-in has ended.") : e.message;
        action = QStringLiteral("signin");
        break;
    case ErrorKind::PlanDisabled:
        title = tr("ChatGPT plan not enabled");
        text = tr("Plan usage is not available for this account. Sign in again and allow it, or use an API key.");
        action = QStringLiteral("signin");
        break;
    case ErrorKind::Cancelled:
        return;
    default:
        title = tr("Something went wrong");
        text = e.message.left(200);
        break;
    }
    setError(ChatErrors::kindName(e.kind), title, text, action);
}

void Assistant::scheduleRetry(int seconds)
{
    m_retryIn = seconds;
    emit retryInChanged();
    m_retryTimer.start();
}

void Assistant::retry()
{
    m_retryTimer.stop();
    m_retryIn = 0;
    emit retryInChanged();
    if (m_state != State::Error && m_state != State::Done)
        return;
    if (m_retryStt) {
        if (!m_clip.isEmpty())
            transcribe();
        return;
    }
    if (!m_userContent.isEmpty())
        startRequest();
}

void Assistant::dismiss()
{
    m_retryTimer.stop();
    m_retryIn = 0;
    emit retryInChanged();
    if (m_state == State::Transcribing || m_state == State::Requesting || m_state == State::Streaming) {
        if (m_stt)
            m_stt->cancel();
        if (m_provider)
            m_provider->cancel();
        m_answerFlush.stop();
        m_appendMode = false;
        setState(m_turns.isEmpty() ? State::Idle : State::Done);
        if (!m_turns.isEmpty()) {
            m_question = m_turns.at(m_turns.size() - 2).text;
            m_answer = m_turns.last().text;
        } else {
            m_answer.clear();
        }
        emit questionChanged();
        emit answerChanged();
        return;
    }
    if (m_state == State::Error && m_errorKind == QLatin1String("refusal")) {
        newChat();
        return;
    }
    if (m_state == State::Error || m_state == State::Confirm) {
        m_appendMode = false;
        setState(m_turns.isEmpty() ? State::Idle : State::Done);
        if (!m_turns.isEmpty()) {
            m_question = m_turns.at(m_turns.size() - 2).text;
            m_answer = m_turns.last().text;
            emit questionChanged();
            emit answerChanged();
        }
    }
}

void Assistant::continueAnswer()
{
    if (m_state == State::Done && m_canContinue)
        sendText(tr("Continue."));
}

void Assistant::newChat()
{
    if (busy())
        return;
    m_conversation = 0;
    m_turns.clear();
    m_question.clear();
    m_transcript.clear();
    m_clip.clear();
    m_userContent.clear();
    resetAnswer();
    emit questionChanged();
    emit transcriptChanged();
    emit conversationChanged();
    setState(State::Idle);
}

void Assistant::openConversation(qint64 id)
{
    if (busy() || !m_store.isOpen())
        return;
    const QList<ChatTurn> turns = m_store.turns(id);
    if (turns.isEmpty())
        return;
    m_conversation = id;
    m_turns = turns;
    m_question.clear();
    m_answer.clear();
    for (const ChatTurn &t : turns) {
        if (t.role == QLatin1String("user"))
            m_question = t.text;
        else
            m_answer = t.text;
    }
    m_canContinue = false;
    emit questionChanged();
    emit answerChanged();
    emit conversationChanged();
    setState(State::Done);
}

void Assistant::deleteConversation(qint64 id)
{
    m_store.deleteConversation(id);
    if (id == m_conversation && !busy())
        newChat();
    loadHistory();
}

void Assistant::deleteAllHistory()
{
    m_store.deleteAll();
    if (!busy())
        newChat();
    loadHistory();
}

QVariantList Assistant::turns() const
{
    QVariantList out;
    for (const ChatTurn &t : m_turns)
        out << QVariantMap{{QStringLiteral("role"), t.role}, {QStringLiteral("text"), TextCleanup::forDisplay(t.text)}};
    return out;
}

QVariantList Assistant::history() const
{
    return m_history;
}

void Assistant::loadHistory()
{
    m_history.clear();
    if (m_store.isOpen()) {
        for (const ConversationInfo &c : m_store.conversations(m_config.historyKeepCount)) {
            m_history << QVariantMap{{QStringLiteral("id"), c.id},
                                     {QStringLiteral("title"), c.title},
                                     {QStringLiteral("when"), formatTime(c.updated)},
                                     {QStringLiteral("turns"), c.turns}};
        }
    }
    emit historyChanged();
}

QString Assistant::lastQuestion() const
{
    return m_history.isEmpty() ? QString() : m_history.first().toMap().value(QStringLiteral("title")).toString();
}

QString Assistant::formatTime(qint64 secs) const
{
    const QDateTime t = QDateTime::fromSecsSinceEpoch(secs);
    const QDate today = QDate::currentDate();
    const QString hm = QLocale().toString(t.time(), QLocale::ShortFormat);
    if (t.date() == today)
        return hm;
    if (t.date() == today.addDays(-1))
        return tr("yesterday %1").arg(hm);
    if (t.date().daysTo(today) < 7)
        return QLocale().toString(t.date(), QStringLiteral("ddd")) + QLatin1Char(' ') + hm;
    return QLocale().toString(t.date(), QLocale::ShortFormat);
}

// ---------------------------------------------------------------- config etc.

void Assistant::prewarm()
{
    QList<QUrl> urls;
    if (m_config.stt.usable())
        urls << QUrl(m_config.stt.url());
    if (m_config.provider == QLatin1String("anthropic"))
        urls << QUrl(m_config.anthropic.baseUrl);
    else if (m_config.provider == QLatin1String("openai"))
        urls << QUrl(m_config.openai.baseUrl);
    else
        urls << QUrl(m_config.chatgpt.apiBaseUrl);
    for (const QUrl &u : std::as_const(urls)) {
        if (u.scheme() == QLatin1String("https"))
            m_nam->connectToHostEncrypted(u.host(), quint16(u.port(443)));
        else if (u.scheme() == QLatin1String("http"))
            m_nam->connectToHost(u.host(), quint16(u.port(80)));
    }
}

void Assistant::reloadConfig()
{
    m_config = Config::load();
    m_chatgpt->reload();
    delete m_stt;
    m_stt = nullptr;
    emit configChanged();
    emit chatgptChanged();
}

void Assistant::setConfirmMode(const QString &mode)
{
    Config::setValue(QStringLiteral("main/confirm"), mode);
    reloadConfig();
}

void Assistant::setProvider(const QString &provider)
{
    if (provider == m_config.provider)
        return;
    Config::setValue(QStringLiteral("main/provider"), provider);
    reloadConfig();
}

void Assistant::setLanguage(const QString &language)
{
    Config::setValue(QStringLiteral("main/language"), language);
    reloadConfig();
}

QString Assistant::providerLabel() const
{
    if (m_config.provider == QLatin1String("openai"))
        return QStringLiteral("OpenAI");
    if (m_config.provider == QLatin1String("chatgpt"))
        return QStringLiteral("ChatGPT");
    return QStringLiteral("Claude");
}

QString Assistant::model() const
{
    if (m_config.provider == QLatin1String("openai"))
        return m_config.openai.model;
    if (m_config.provider == QLatin1String("chatgpt"))
        return m_chatgpt->preferredModel(m_config.chatgpt.model);
    return m_config.anthropic.model;
}

bool Assistant::usingChatGptPlan() const
{
    return m_config.provider == QLatin1String("chatgpt") && chatgptSignedIn();
}

bool Assistant::ready() const
{
    if (m_config.provider == QLatin1String("openai"))
        return !m_config.openai.key.isEmpty();
    if (m_config.provider == QLatin1String("chatgpt"))
        return chatgptSignedIn() && chatgptPlanEnabled();
    return !m_config.anthropic.key.isEmpty();
}

QString Assistant::setupHint() const
{
    if (!m_config.secretsError.isEmpty())
        return tr("secrets.conf: %1").arg(m_config.secretsError);
    if (!ready()) {
        if (m_config.provider == QLatin1String("openai"))
            return tr("Add an OpenAI API key: Settings, Set up from phone.");
        if (m_config.provider == QLatin1String("chatgpt"))
            return tr("Continue with ChatGPT in Settings.");
        return tr("Add a Claude API key: Settings, Set up from phone.");
    }
    if (!sttReady())
        return tr("Speech to text needs an OpenAI API key or a speech-to-text server.");
    return QString();
}

QString Assistant::sttServer() const
{
    return QUrl(m_config.stt.baseUrl).host();
}

bool Assistant::saveKey(const QString &name, const QString &value)
{
    static const QStringList names = {QStringLiteral("anthropic_key"), QStringLiteral("openai_key"), QStringLiteral("stt_key")};
    const QString v = value.trimmed();
    if (!names.contains(name) || (v != QLatin1String("-") && (v.size() < 8 || v.contains(QLatin1Char(' ')))))
        return false;
    QString err;
    const bool ok = Config::saveSecrets({{name, v}}, &err);
    reloadConfig();
    return ok;
}

// ---------------------------------------------------------------- phone setup

bool Assistant::setupActive() const { return m_setup->isRunning(); }
QString Assistant::setupPin() const { return m_setup->pin(); }
QStringList Assistant::setupUrls() const { return m_setup->urls(); }
int Assistant::setupRemaining() const { return m_setup->remainingSeconds(); }

void Assistant::startPhoneSetup()
{
    QString err;
    m_setupStatus.clear();
    if (!m_setup->start(quint16(m_config.setupPort), 300, &err) && !m_setup->start(0, 300, &err)) {
        m_setupStatus = tr("Could not start: %1").arg(err);
    } else {
        m_setupTick.start();
        if (m_setup->urls().isEmpty())
            m_setupStatus = tr("No network: connect Wi-Fi or Bluetooth first.");
    }
    emit setupChanged();
}

void Assistant::stopPhoneSetup()
{
    m_setup->stop(QString());
    m_setupTick.stop();
    emit setupChanged();
}

// -------------------------------------------------------------------- ChatGPT

bool Assistant::chatgptSignedIn() const { return m_chatgpt->signedIn(); }
bool Assistant::chatgptRegistered() const { return !m_chatgpt->credentials().clientId.isEmpty(); }
QString Assistant::chatgptEmail() const { return m_chatgpt->credentials().email; }
bool Assistant::chatgptPlanEnabled() const { return m_chatgpt->credentials().planEnabled(); }
bool Assistant::chatgptPlanAcknowledged() const { return m_chatgpt->credentials().planAcknowledged; }
bool Assistant::signInAvailable() const { return QFileInfo::exists(QString::fromLatin1(kSignInHelper)); }

void Assistant::startChatGptSignIn()
{
    if (!signInAvailable()) {
        m_chatgptStatus = tr("The sign-in page is not installed (package asteroid-assistant-signin).");
        emit chatgptChanged();
        return;
    }
    // The launcher replaces this window with the sign-in page, which opens Ask again when it is done.
    if (!QProcess::startDetached(QString::fromLatin1(kSignInHelper), {})) {
        m_chatgptStatus = tr("Could not open the sign-in page.");
        emit chatgptChanged();
    }
}

void Assistant::chatGptSignOut()
{
    m_chatgptStatus = tr("Signing out…");
    emit chatgptChanged();
    m_chatgpt->signOut([this](bool revoked) {
        m_chatgptStatus = revoked ? tr("Signed out.") : tr("Signed out on the watch; remote revocation was not confirmed.");
        emit chatgptChanged();
        emit configChanged();
    });
}

void Assistant::chatGptForget()
{
    m_chatgpt->forget();
    m_chatgptStatus.clear();
    emit chatgptChanged();
    emit configChanged();
}

void Assistant::acknowledgeChatGptPlan()
{
    m_chatgpt->acknowledgePlan();
}
