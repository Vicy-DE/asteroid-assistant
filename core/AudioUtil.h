/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include <QByteArray>
#include <QString>

// Helpers on 16-bit mono PCM: speech detection, trimming, gain and WAV.
namespace AudioUtil {

struct Analysis
{
    int startSample = 0;     // trimmed range, including margins
    int endSample = 0;
    int speechMs = 0;
    double floorDb = -96;
    double peakDb = -96;
    double speechDb = -96;   // mean level of the speech frames
    bool hasSpeech() const { return speechMs >= 400; }
};

double frameDb(const qint16 *samples, int count);
Analysis analyze(const QByteArray &pcm, int rate);
QByteArray trimmed(const QByteArray &pcm, const Analysis &a);
// Raises the level so the peak reaches targetDb, by at most maxGainDb.
void normalize(QByteArray &pcm, double targetDb = -3.0, double maxGainDb = 18.0);
QByteArray wav(const QByteArray &pcm, int rate);
// Known phrases speech recognizers produce from silence or noise.
bool isLikelyHallucination(const QString &text, const Analysis &a);

}
