/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "AudioUtil.h"
#include "TextCleanup.h"

#include <QRandomGenerator>
#include <QtTest>

#include <cmath>

static const int kRate = 16000;

// noiseDb background, plus a 220/440 Hz "voice" between from and to (seconds).
static QByteArray synth(double seconds, double noiseDb, double from = -1, double to = -1, double voiceDb = -20)
{
    const int n = int(seconds * kRate);
    QByteArray pcm(n * 2, Qt::Uninitialized);
    qint16 *s = reinterpret_cast<qint16 *>(pcm.data());
    QRandomGenerator rng(42);
    const double noiseAmp = 32768.0 * std::pow(10.0, noiseDb / 20.0) * 1.7;
    const double voiceAmp = 32768.0 * std::pow(10.0, voiceDb / 20.0) * 1.0;
    for (int i = 0; i < n; ++i) {
        const double t = double(i) / kRate;
        double v = (rng.generateDouble() * 2 - 1) * noiseAmp;
        if (t >= from && t < to)
            v += voiceAmp * (0.7 * std::sin(2 * M_PI * 220 * t) + 0.3 * std::sin(2 * M_PI * 440 * t));
        s[i] = qint16(qBound(-32768.0, v, 32767.0));
    }
    return pcm;
}

class TestAudio : public QObject
{
    Q_OBJECT
private slots:
    void silenceHasNoSpeech()
    {
        const AudioUtil::Analysis a = AudioUtil::analyze(synth(3, -60), kRate);
        QVERIFY(!a.hasSpeech());
    }

    void speechIsFoundAndTrimmed()
    {
        const QByteArray pcm = synth(4, -55, 1.0, 2.5);
        const AudioUtil::Analysis a = AudioUtil::analyze(pcm, kRate);
        QVERIFY(a.hasSpeech());
        QVERIFY2(qAbs(a.speechMs - 1500) <= 60, qPrintable(QString::number(a.speechMs)));
        const QByteArray t = AudioUtil::trimmed(pcm, a);
        const double ms = t.size() / 2.0 / kRate * 1000;
        QVERIFY2(ms > 1700 && ms < 1900, qPrintable(QString::number(ms)));
        QVERIFY(a.startSample >= int(0.8 * kRate) && a.startSample <= int(0.9 * kRate));
    }

    void shortBlipIsNotSpeech()
    {
        QVERIFY(!AudioUtil::analyze(synth(3, -55, 1.0, 1.2), kRate).hasSpeech());
    }

    void continuousSpeechWithoutPauses()
    {
        QVERIFY(AudioUtil::analyze(synth(2, -55, 0, 2, -18), kRate).hasSpeech());
    }

    void normalizeRaisesQuietClips()
    {
        QByteArray pcm = synth(1, -90, 0, 1, -30);
        AudioUtil::normalize(pcm, -3, 18);
        const qint16 *s = reinterpret_cast<const qint16 *>(pcm.constData());
        int peak = 0;
        for (int i = 0; i < pcm.size() / 2; ++i)
            peak = qMax(peak, qAbs(int(s[i])));
        const double peakDb = 20 * std::log10(peak / 32768.0);
        QVERIFY2(peakDb > -13.5 && peakDb < -11, qPrintable(QString::number(peakDb)));
    }

    void wavHeader()
    {
        const QByteArray w = AudioUtil::wav(QByteArray(3200, 0), kRate);
        QCOMPARE(w.size(), 44 + 3200);
        QVERIFY(w.startsWith("RIFF"));
        QCOMPARE(w.mid(8, 8), QByteArray("WAVEfmt "));
        QCOMPARE(w.mid(36, 4), QByteArray("data"));
    }

    void hallucinationFilter()
    {
        AudioUtil::Analysis weak;
        weak.speechMs = 600;
        weak.speechDb = -50;
        AudioUtil::Analysis strong;
        strong.speechMs = 3000;
        strong.speechDb = -20;
        QVERIFY(AudioUtil::isLikelyHallucination("Untertitel im Auftrag des ZDF, 2021", weak));
        QVERIFY(AudioUtil::isLikelyHallucination("Thanks for watching!", weak));
        QVERIFY(!AudioUtil::isLikelyHallucination("Thanks for watching!", strong));
        QVERIFY(!AudioUtil::isLikelyHallucination("Wie hoch ist der Feldberg?", weak));
        QVERIFY(AudioUtil::isLikelyHallucination("  ", strong));
    }

    void textCleanup()
    {
        QCOMPARE(TextCleanup::forDisplay("## Title\n**Bold** and `code`\n- one\n* two\n```\nx\n```"),
                 QStringLiteral("Title\nBold and code\n• one\n• two\nx"));
        QCOMPARE(TextCleanup::shortTitle(QString(60, 'a'), 10).size(), 10);
    }
};

QTEST_GUILESS_MAIN(TestAudio)
#include "tst_audio.moc"
