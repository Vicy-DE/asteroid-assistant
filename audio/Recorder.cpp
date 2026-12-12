/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Recorder.h"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QPointer>

#include <cmath>
#include <pulse/error.h>
#include <pulse/simple.h>

enum Control { Run = 0, Stop = 1, Cancel = 2 };

Recorder::Recorder(QObject *parent)
    : QObject(parent)
{
}

Recorder::~Recorder()
{
    if (m_control)
        m_control->store(Cancel);
    join();
}

void Recorder::join()
{
    if (m_thread.joinable())
        m_thread.join();
}

void Recorder::start(const QString &device, int maxMs)
{
    if (m_control)
        m_control->store(Cancel);
    join();
    m_control = std::make_shared<std::atomic<int>>(Run);
    m_thread = std::thread(&Recorder::run, this, device, maxMs, m_control);
}

void Recorder::stop()
{
    if (m_control)
        m_control->store(Stop);
}

void Recorder::cancel()
{
    if (m_control)
        m_control->store(Cancel);
    join();
}

void Recorder::run(QString device, int maxMs, std::shared_ptr<std::atomic<int>> control)
{
    QPointer<Recorder> self(this);
    // Results of an older recording that was replaced are dropped.
    auto post = [self, control](auto fn) {
        QMetaObject::invokeMethod(self.data(), [self, control, fn] {
            if (self && self->m_control == control)
                fn(self.data());
        }, Qt::QueuedConnection);
    };

    QElapsedTimer clock;
    clock.start();
    pa_sample_spec spec;
    spec.format = PA_SAMPLE_S16LE;
    spec.rate = sampleRate;
    spec.channels = 1;
    pa_buffer_attr attr;
    attr.maxlength = uint32_t(-1);
    attr.tlength = uint32_t(-1);
    attr.prebuf = uint32_t(-1);
    attr.minreq = uint32_t(-1);
    attr.fragsize = 640;
    int err = 0;
    const QByteArray dev = device.toUtf8();
    pa_simple *pa = pa_simple_new(nullptr, "Ask", PA_STREAM_RECORD, dev.isEmpty() ? nullptr : dev.constData(),
                                  "Voice question", &spec, nullptr, &attr, &err);
    if (!pa && !dev.isEmpty())
        pa = pa_simple_new(nullptr, "Ask", PA_STREAM_RECORD, nullptr, "Voice question", &spec, nullptr, &attr, &err);
    if (!pa) {
        const QString msg = QString::fromUtf8(pa_strerror(err));
        post([msg](Recorder *r) {
            r->join();
            emit r->failed(msg);
        });
        return;
    }

    QByteArray pcm;
    pcm.reserve(sampleRate * 2 * (maxMs / 1000 + 1));
    char frame[640];
    bool first = true;
    qint64 lastLevel = 0;
    bool readError = false;
    while (control->load() == Run) {
        if (pa_simple_read(pa, frame, sizeof frame, &err) < 0) {
            readError = true;
            break;
        }
        const qint64 now = clock.elapsed();
        if (first) {
            first = false;
            const int latency = int(now);
            post([latency](Recorder *r) { emit r->started(latency); });
        }
        pcm.append(frame, sizeof frame);
        if (now - lastLevel >= 66) {
            lastLevel = now;
            const qint16 *s = reinterpret_cast<const qint16 *>(frame);
            double sum = 0;
            for (int i = 0; i < 320; ++i)
                sum += double(s[i]) * s[i];
            const double rms = std::sqrt(sum / 320) / 32768.0;
            const double db = rms > 1e-5 ? 20.0 * std::log10(rms) : -100.0;
            const double value = qBound(0.0, (db + 60.0) / 60.0, 1.0);
            const int ms = int(pcm.size() / 32);
            post([value, ms](Recorder *r) {
                emit r->level(value);
                emit r->progress(ms);
            });
        }
        if (pcm.size() / 32 >= maxMs)
            break;
    }
    pa_simple_free(pa);
    const int state = control->load();
    if (readError && state == Run) {
        const QString msg = QString::fromUtf8(pa_strerror(err));
        post([msg](Recorder *r) {
            r->join();
            emit r->failed(msg);
        });
        return;
    }
    if (state == Cancel)
        return;
    post([pcm](Recorder *r) {
        r->join();
        emit r->finished(pcm);
    });
}
