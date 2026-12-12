/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatTypes.h"
#include "Config.h"
#include "Store.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

class ChatGptSession;
class ChatProvider;
class QNetworkAccessManager;
class Recorder;
class SetupServer;
class SttClient;

class Assistant : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool appending READ appending NOTIFY stateChanged)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)
    Q_PROPERTY(int recordMs READ recordMs NOTIFY recordMsChanged)
    Q_PROPERTY(int maxRecordMs READ maxRecordMs NOTIFY configChanged)
    Q_PROPERTY(QString transcript READ transcript WRITE setTranscript NOTIFY transcriptChanged)
    Q_PROPERTY(QString question READ question NOTIFY questionChanged)
    Q_PROPERTY(QString answer READ answer NOTIFY answerChanged)
    Q_PROPERTY(bool canContinue READ canContinue NOTIFY answerChanged)
    Q_PROPERTY(QString errorTitle READ errorTitle NOTIFY errorChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorChanged)
    Q_PROPERTY(QString errorKind READ errorKind NOTIFY errorChanged)
    Q_PROPERTY(QString errorAction READ errorAction NOTIFY errorChanged)
    Q_PROPERTY(int retryIn READ retryIn NOTIFY retryInChanged)
    Q_PROPERTY(QString confirmMode READ confirmMode WRITE setConfirmMode NOTIFY configChanged)
    Q_PROPERTY(int countdownMs READ countdownMs NOTIFY configChanged)
    Q_PROPERTY(QString provider READ provider WRITE setProvider NOTIFY configChanged)
    Q_PROPERTY(QString providerLabel READ providerLabel NOTIFY configChanged)
    Q_PROPERTY(QString model READ model NOTIFY configChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY configChanged)
    Q_PROPERTY(bool usingChatGptPlan READ usingChatGptPlan NOTIFY configChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY configChanged)
    Q_PROPERTY(bool sttReady READ sttReady NOTIFY configChanged)
    Q_PROPERTY(QString setupHint READ setupHint NOTIFY configChanged)
    Q_PROPERTY(bool anthropicKeySet READ anthropicKeySet NOTIFY configChanged)
    Q_PROPERTY(bool openaiKeySet READ openaiKeySet NOTIFY configChanged)
    Q_PROPERTY(bool sttKeySet READ sttKeySet NOTIFY configChanged)
    Q_PROPERTY(QString sttServer READ sttServer NOTIFY configChanged)
    Q_PROPERTY(QString secretsProblem READ secretsProblem NOTIFY configChanged)
    Q_PROPERTY(qint64 conversationId READ conversationId NOTIFY conversationChanged)
    Q_PROPERTY(QVariantList turns READ turns NOTIFY conversationChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QString lastQuestion READ lastQuestion NOTIFY historyChanged)
    Q_PROPERTY(bool chatgptSignedIn READ chatgptSignedIn NOTIFY chatgptChanged)
    Q_PROPERTY(bool chatgptRegistered READ chatgptRegistered NOTIFY chatgptChanged)
    Q_PROPERTY(QString chatgptEmail READ chatgptEmail NOTIFY chatgptChanged)
    Q_PROPERTY(bool chatgptPlanEnabled READ chatgptPlanEnabled NOTIFY chatgptChanged)
    Q_PROPERTY(bool chatgptPlanAcknowledged READ chatgptPlanAcknowledged NOTIFY chatgptChanged)
    Q_PROPERTY(bool signInAvailable READ signInAvailable CONSTANT)
    Q_PROPERTY(QString chatgptStatus READ chatgptStatus NOTIFY chatgptChanged)
    Q_PROPERTY(bool setupActive READ setupActive NOTIFY setupChanged)
    Q_PROPERTY(QString setupPin READ setupPin NOTIFY setupChanged)
    Q_PROPERTY(QStringList setupUrls READ setupUrls NOTIFY setupChanged)
    Q_PROPERTY(int setupRemaining READ setupRemaining NOTIFY setupChanged)
    Q_PROPERTY(QString setupStatus READ setupStatus NOTIFY setupChanged)

public:
    enum class State { Idle, Arming, Recording, Transcribing, Confirm, Requesting, Streaming, Done, Error };

    explicit Assistant(QObject *parent = nullptr);
    ~Assistant() override;

    QString state() const;
    State stateValue() const { return m_state; }
    bool busy() const;
    bool appending() const { return m_appendMode; }
    double level() const { return m_level; }
    int recordMs() const { return m_recordMs; }
    int maxRecordMs() const { return m_config.maxRecordS * 1000; }
    QString transcript() const { return m_transcript; }
    void setTranscript(const QString &text);
    QString question() const { return m_question; }
    QString answer() const;
    bool canContinue() const { return m_canContinue; }
    QString errorTitle() const { return m_errorTitle; }
    QString errorText() const { return m_errorText; }
    QString errorKind() const { return m_errorKind; }
    QString errorAction() const { return m_errorAction; }
    int retryIn() const { return m_retryIn; }
    QString confirmMode() const { return m_config.confirm; }
    void setConfirmMode(const QString &mode);
    int countdownMs() const { return m_config.countdownMs; }
    QString provider() const { return m_config.provider; }
    void setProvider(const QString &provider);
    QString providerLabel() const;
    QString model() const;
    QString language() const { return m_config.language; }
    void setLanguage(const QString &language);
    bool usingChatGptPlan() const;
    bool ready() const;
    bool sttReady() const { return m_config.stt.usable(); }
    QString setupHint() const;
    bool anthropicKeySet() const { return !m_config.secrets.anthropicKey.isEmpty(); }
    bool openaiKeySet() const { return !m_config.secrets.openaiKey.isEmpty(); }
    bool sttKeySet() const { return !m_config.secrets.sttKey.isEmpty(); }
    QString sttServer() const;
    QString secretsProblem() const { return m_config.secretsError; }
    qint64 conversationId() const { return m_conversation; }
    QVariantList turns() const;
    QVariantList history() const;
    QString lastQuestion() const;
    bool chatgptSignedIn() const;
    bool chatgptRegistered() const;
    QString chatgptEmail() const;
    bool chatgptPlanEnabled() const;
    bool chatgptPlanAcknowledged() const;
    bool signInAvailable() const;
    QString chatgptStatus() const { return m_chatgptStatus; }
    bool setupActive() const;
    QString setupPin() const;
    QStringList setupUrls() const;
    int setupRemaining() const;
    QString setupStatus() const { return m_setupStatus; }

    // True while a request runs: the window close and quit requests the
    // launcher sends after the screen goes off are refused until then.
    bool holdsQuit() const;
    void noteQuitRefused();

    Q_INVOKABLE void startRecording();
    Q_INVOKABLE void appendRecording();
    Q_INVOKABLE void stopRecording();
    Q_INVOKABLE void cancelRecording();
    Q_INVOKABLE void send();
    Q_INVOKABLE void sendText(const QString &text);
    Q_INVOKABLE void retry();
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void continueAnswer();
    Q_INVOKABLE void newChat();
    Q_INVOKABLE void openConversation(qint64 id);
    Q_INVOKABLE void deleteConversation(qint64 id);
    Q_INVOKABLE void deleteAllHistory();
    Q_INVOKABLE void reloadConfig();
    Q_INVOKABLE bool saveKey(const QString &name, const QString &value);
    Q_INVOKABLE void startPhoneSetup();
    Q_INVOKABLE void stopPhoneSetup();
    Q_INVOKABLE void startChatGptSignIn();
    Q_INVOKABLE void chatGptSignOut();
    Q_INVOKABLE void chatGptForget();
    Q_INVOKABLE void acknowledgeChatGptPlan();
    Q_INVOKABLE QString formatTime(qint64 secs) const;

signals:
    void stateChanged();
    void levelChanged();
    void recordMsChanged();
    void transcriptChanged();
    void questionChanged();
    void answerChanged();
    void errorChanged();
    void retryInChanged();
    void configChanged();
    void conversationChanged();
    void historyChanged();
    void chatgptChanged();
    void setupChanged();
    void listening();
    void recordingAlmostFull();
    void answerReady();
    void setupSaved();

private:
    void setState(State s);
    void setError(const QString &kind, const QString &title, const QString &text, const QString &action);
    void applyChatError(const ChatError &e, bool stt);
    void onRecorded(const QByteArray &pcm);
    void transcribe();
    void onTranscript(const QString &text);
    void startRequest();
    void onDelta(const QString &text);
    void onResult(const ChatResult &result);
    void onFailure(const ChatError &error);
    void scheduleRetry(int seconds);
    void prewarm();
    void resetAnswer();
    ChatProvider *createProvider();
    QString currentProtocol() const;
    void loadHistory();

    Config m_config;
    QNetworkAccessManager *m_nam;
    Recorder *m_recorder;
    SttClient *m_stt = nullptr;
    ChatProvider *m_provider = nullptr;
    ChatGptSession *m_chatgpt;
    SetupServer *m_setup;
    Store m_store;

    State m_state = State::Idle;
    double m_level = 0;
    int m_recordMs = 0;
    bool m_appendMode = false;
    QString m_transcript;
    QString m_question;
    QString m_answer;
    QString m_userContent;
    bool m_canContinue = false;
    QByteArray m_clip;
    QString m_clipMime;
    QString m_clipName;
    double m_clipSpeechDb = -96;
    int m_clipSpeechMs = 0;
    qint64 m_conversation = 0;
    QList<ChatTurn> m_turns;
    QVariantList m_history;

    QString m_errorTitle, m_errorText, m_errorKind, m_errorAction;
    bool m_retryStt = false;
    bool m_autoRetried = false;
    int m_retryIn = 0;
    QTimer m_retryTimer;
    QTimer m_watchdog;
    QTimer m_answerFlush;
    QTimer m_setupTick;
    bool m_almostFullSent = false;
    bool m_quitRefused = false;

    QElapsedTimer m_sttClock, m_requestClock;
    int m_sttMs = 0, m_ttftMs = 0;
    QString m_chatgptStatus;
    QString m_setupStatus;
};
