/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "AudioUtil.h"

#include <QStringList>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <vector>

namespace AudioUtil {

double frameDb(const qint16 *samples, int count)
{
    if (count <= 0)
        return -96;
    double sum = 0;
    for (int i = 0; i < count; ++i)
        sum += double(samples[i]) * samples[i];
    const double rms = std::sqrt(sum / count) / 32768.0;
    return rms > 1e-5 ? 20.0 * std::log10(rms) : -100.0;
}

Analysis analyze(const QByteArray &pcm, int rate)
{
    Analysis a;
    const qint16 *s = reinterpret_cast<const qint16 *>(pcm.constData());
    const int total = int(pcm.size() / 2);
    const int frame = rate / 50;
    const int frames = frame > 0 ? total / frame : 0;
    if (frames < 3)
        return a;

    std::vector<double> db(static_cast<size_t>(frames));
    int peak = 0;
    for (int i = 0; i < total; ++i)
        peak = std::max(peak, std::abs(int(s[i])));
    a.peakDb = peak > 0 ? 20.0 * std::log10(peak / 32768.0) : -96;
    for (int f = 0; f < frames; ++f)
        db[size_t(f)] = frameDb(s + f * frame, frame);

    std::vector<double> sorted = db;
    std::sort(sorted.begin(), sorted.end());
    const double p10 = sorted[size_t(frames / 10)];
    const double p90 = sorted[size_t(frames * 9 / 10)];
    a.floorDb = p10;

    double threshold = p10 + 9.0;
    if (p90 - p10 < 9.0) {
        // No dynamics: the clip is either all speech or all background.
        threshold = p90 > -45.0 ? p10 - 1.0 : 1000.0;
    }
    threshold = std::max(threshold, -65.0);

    int first = -1, last = -1, run = 0, speechFrames = 0;
    double speechSum = 0;
    for (int f = 0; f < frames; ++f) {
        if (db[size_t(f)] > threshold) {
            ++run;
            if (run >= 3 && first < 0)
                first = f - 2;
            if (first >= 0)
                last = f;
        } else {
            run = 0;
        }
    }
    if (first < 0)
        return a;
    for (int f = first; f <= last; ++f) {
        if (db[size_t(f)] > threshold) {
            ++speechFrames;
            speechSum += db[size_t(f)];
        }
    }
    const int margin = rate * 150 / 1000;
    a.startSample = std::max(0, first * frame - margin);
    a.endSample = std::min(total, (last + 1) * frame + margin);
    a.speechMs = (last - first + 1) * 20;
    a.speechDb = speechFrames ? speechSum / speechFrames : -96;
    return a;
}

QByteArray trimmed(const QByteArray &pcm, const Analysis &a)
{
    if (a.endSample <= a.startSample)
        return QByteArray();
    return pcm.mid(qsizetype(a.startSample) * 2, qsizetype(a.endSample - a.startSample) * 2);
}

void normalize(QByteArray &pcm, double targetDb, double maxGainDb)
{
    qint16 *s = reinterpret_cast<qint16 *>(pcm.data());
    const qsizetype n = pcm.size() / 2;
    int peak = 0;
    for (qsizetype i = 0; i < n; ++i)
        peak = std::max(peak, std::abs(int(s[i])));
    if (peak <= 0)
        return;
    const double peakDb = 20.0 * std::log10(peak / 32768.0);
    const double gainDb = std::min(maxGainDb, targetDb - peakDb);
    if (gainDb <= 0.5)
        return;
    const double g = std::pow(10.0, gainDb / 20.0);
    for (qsizetype i = 0; i < n; ++i)
        s[i] = qint16(std::clamp(int(std::lround(s[i] * g)), -32768, 32767));
}

QByteArray wav(const QByteArray &pcm, int rate)
{
    QByteArray out;
    out.reserve(44 + pcm.size());
    auto u32 = [&out](quint32 v) { char b[4]; qToLittleEndian(v, b); out.append(b, 4); };
    auto u16 = [&out](quint16 v) { char b[2]; qToLittleEndian(v, b); out.append(b, 2); };
    out.append("RIFF");
    u32(quint32(36 + pcm.size()));
    out.append("WAVEfmt ");
    u32(16);
    u16(1);
    u16(1);
    u32(quint32(rate));
    u32(quint32(rate * 2));
    u16(2);
    u16(16);
    out.append("data");
    u32(quint32(pcm.size()));
    out.append(pcm);
    return out;
}

bool isLikelyHallucination(const QString &text, const Analysis &a)
{
    static const QStringList phrases = {
        QStringLiteral("untertitel im auftrag des zdf"), QStringLiteral("untertitel der amara.org-community"),
        QStringLiteral("untertitelung des zdf"), QStringLiteral("vielen dank fürs zuschauen"),
        QStringLiteral("danke fürs zuschauen"), QStringLiteral("thank you for watching"),
        QStringLiteral("thanks for watching"), QStringLiteral("subtitles by the amara.org community"),
        QStringLiteral("please subscribe"), QStringLiteral("bis zum nächsten mal"),
    };
    const QString t = text.toLower().simplified();
    if (t.isEmpty())
        return true;
    const bool weak = a.speechMs < 1200 || a.speechDb < -45.0;
    if (!weak)
        return false;
    for (const QString &p : phrases) {
        if (t.contains(p))
            return true;
    }
    return false;
}

}
