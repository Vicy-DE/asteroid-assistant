/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "FlacEncoder.h"

#include <FLAC/stream_encoder.h>

#include <vector>

namespace {
struct Sink {
    QByteArray data;
    qsizetype pos = 0;
};

FLAC__StreamEncoderWriteStatus writeCb(const FLAC__StreamEncoder *, const FLAC__byte buffer[], size_t bytes, uint32_t, uint32_t, void *client)
{
    Sink *s = static_cast<Sink *>(client);
    const qsizetype end = s->pos + qsizetype(bytes);
    if (end > s->data.size())
        s->data.resize(end);
    memcpy(s->data.data() + s->pos, buffer, bytes);
    s->pos = end;
    return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
}

FLAC__StreamEncoderSeekStatus seekCb(const FLAC__StreamEncoder *, FLAC__uint64 offset, void *client)
{
    Sink *s = static_cast<Sink *>(client);
    s->pos = qsizetype(offset);
    return FLAC__STREAM_ENCODER_SEEK_STATUS_OK;
}

FLAC__StreamEncoderTellStatus tellCb(const FLAC__StreamEncoder *, FLAC__uint64 *offset, void *client)
{
    *offset = FLAC__uint64(static_cast<Sink *>(client)->pos);
    return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}
}

namespace FlacEncoder {

QByteArray encode(const QByteArray &pcm, int rate, QString *error)
{
    FLAC__StreamEncoder *enc = FLAC__stream_encoder_new();
    if (!enc) {
        if (error) *error = QStringLiteral("FLAC encoder unavailable");
        return QByteArray();
    }
    const qsizetype samples = pcm.size() / 2;
    FLAC__stream_encoder_set_channels(enc, 1);
    FLAC__stream_encoder_set_bits_per_sample(enc, 16);
    FLAC__stream_encoder_set_sample_rate(enc, uint32_t(rate));
    FLAC__stream_encoder_set_compression_level(enc, 5);
    FLAC__stream_encoder_set_total_samples_estimate(enc, FLAC__uint64(samples));
    Sink sink;
    sink.data.reserve(pcm.size() / 2 + 4096);
    if (FLAC__stream_encoder_init_stream(enc, writeCb, seekCb, tellCb, nullptr, &sink) != FLAC__STREAM_ENCODER_INIT_STATUS_OK) {
        if (error) *error = QStringLiteral("FLAC init failed");
        FLAC__stream_encoder_delete(enc);
        return QByteArray();
    }
    const qint16 *s = reinterpret_cast<const qint16 *>(pcm.constData());
    std::vector<FLAC__int32> block(4096);
    bool ok = true;
    for (qsizetype off = 0; off < samples && ok; off += qsizetype(block.size())) {
        const qsizetype n = std::min<qsizetype>(qsizetype(block.size()), samples - off);
        for (qsizetype i = 0; i < n; ++i)
            block[size_t(i)] = s[off + i];
        ok = FLAC__stream_encoder_process_interleaved(enc, block.data(), uint32_t(n));
    }
    ok = FLAC__stream_encoder_finish(enc) && ok;
    FLAC__stream_encoder_delete(enc);
    if (!ok) {
        if (error) *error = QStringLiteral("FLAC encoding failed");
        return QByteArray();
    }
    sink.data.resize(sink.pos > sink.data.size() ? sink.pos : sink.data.size());
    return sink.data;
}

}
