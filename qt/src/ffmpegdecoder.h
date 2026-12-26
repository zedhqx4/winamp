#pragma once

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

#include <QByteArray>
#include <QString>
#include <QUrl>

#include "trackmetadata.h"

#include <atomic>

class FfmpegDecoder final
{
public:
    enum class Result {
        Frame,
        End,
        Error
    };

    FfmpegDecoder() = default;
    ~FfmpegDecoder();

    FfmpegDecoder(const FfmpegDecoder &) = delete;
    FfmpegDecoder &operator=(const FfmpegDecoder &) = delete;

    bool open(const QUrl &source,
              int outputSampleRate,
              int outputChannels,
              AVSampleFormat outputSampleFormat,
              std::atomic_bool *cancel,
              TrackMetadata *metadata,
              qint64 *durationMs,
              QString *error);

    Result read(QByteArray *pcm, qint64 *timestampMs, QString *error);
    bool seek(qint64 positionMs, QString *error);
    void close();

    int outputSampleRate() const { return m_outputSampleRate; }
    int outputChannels() const { return m_outputChannels; }
    AVSampleFormat outputSampleFormat() const { return m_outputSampleFormat; }

private:
    static int interruptCallback(void *opaque);
    bool initializeResampler(QString *error);
    Result flushResampler(QByteArray *pcm, qint64 *timestampMs, QString *error);
    QString ffmpegError(int errorCode) const;

    AVFormatContext *m_format = nullptr;
    AVCodecContext *m_codec = nullptr;
    SwrContext *m_resampler = nullptr;
    AVPacket *m_packet = nullptr;
    AVFrame *m_frame = nullptr;
    AVStream *m_stream = nullptr;
    std::atomic_bool *m_cancel = nullptr;

    int m_streamIndex = -1;
    int m_outputSampleRate = 0;
    int m_outputChannels = 0;
    AVSampleFormat m_outputSampleFormat = AV_SAMPLE_FMT_NONE;
    bool m_demuxEof = false;
    bool m_flushSent = false;
    bool m_resamplerFlushed = false;
    qint64 m_nextTimestampMs = 0;
};
