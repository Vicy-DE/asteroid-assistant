/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QByteArray>
#include <QObject>

#include <atomic>
#include <memory>
#include <thread>

// Records 16 kHz mono S16LE from a PulseAudio source in a worker thread.
class Recorder : public QObject
{
    Q_OBJECT
public:
    static const int sampleRate = 16000;

    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override;

    void start(const QString &device, int maxMs);
    void stop();
    void cancel();
    bool isRecording() const { return m_thread.joinable(); }

signals:
    void started(int latencyMs);
    void level(double value);
    void progress(int ms);
    void finished(const QByteArray &pcm);
    void failed(const QString &message);

private:
    void run(QString device, int maxMs, std::shared_ptr<std::atomic<int>> control);
    void join();

    std::thread m_thread;
    std::shared_ptr<std::atomic<int>> m_control;
};
