#include "ffmpegdecoder.h"

#include <QFile>
#include <QFileInfo>
#include <QStringList>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/mathematics.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
}

#include <algorithm>
#include <initializer_list>
#include <vector>

namespace {
constexpr AVRational MillisecondsTimeBase{1, 1000};

QString readTag(const AVDictionary *preferred,
                const AVDictionary *fallback,
                std::initializer_list<const char *> keys)
{
    for (const char *key : keys) {
        AVDictionaryEntry *entry = preferred
            ? av_dict_get(preferred, key, nullptr, 0) : nullptr;
        if (!entry && fallback)
            entry = av_dict_get(fallback, key, nullptr, 0);
        if (entry && entry->value && *entry->value)
            return QString::fromUtf8(entry->value).trimmed();
    }
    return {};
}

void parseIndexTag(const QString &value, int *number, int *total)
{
    if (value.isEmpty())
        return;
    const QStringList parts = value.split(QLatin1Char('/'));
    bool ok = false;
    const int parsed = parts.value(0).trimmed().toInt(&ok);
    if (ok && parsed > 0)
        *number = parsed;
    if (parts.size() > 1) {
        const int parsedTotal = parts.at(1).trimmed().toInt(&ok);
        if (ok && parsedTotal > 0)
            *total = parsedTotal;
    }
}



QByteArray sourceName(const QUrl &source)
{
    if (source.isLocalFile())
        return QFile::encodeName(source.toLocalFile());
    return source.toString(QUrl::FullyEncoded).toUtf8();
}
}

FfmpegDecoder::~FfmpegDecoder()
{
    close();
}

int FfmpegDecoder::interruptCallback(void *opaque)
{
    const auto *cancel = static_cast<const std::atomic_bool *>(opaque);
    return cancel && cancel->load(std::memory_order_relaxed) ? 1 : 0;
}

bool FfmpegDecoder::open(const QUrl &source,
                         int outputSampleRate,
                         int outputChannels,
                         AVSampleFormat outputSampleFormat,
                         std::atomic_bool *cancel,
                         TrackMetadata *metadata,
                         qint64 *durationMs,
                         QString *error)
{
    close();

    if (outputSampleRate <= 0 || outputChannels <= 0
        || outputSampleFormat == AV_SAMPLE_FMT_NONE) {
        if (error)
            *error = QStringLiteral("Invalid PCM output format.");
        return false;
    }

    m_cancel = cancel;
    m_outputSampleRate = outputSampleRate;
    m_outputChannels = outputChannels;
    m_outputSampleFormat = outputSampleFormat;

    m_format = avformat_alloc_context();
    if (!m_format) {
        if (error)
            *error = QStringLiteral("FFmpeg could not allocate an input context.");
        close();
        return false;
    }

    m_format->interrupt_callback.callback = &FfmpegDecoder::interruptCallback;
    m_format->interrupt_callback.opaque = m_cancel;

    AVDictionary *options = nullptr;
    av_dict_set(&options, "rw_timeout", "5000000", 0);
    const QByteArray name = sourceName(source);
    int result = avformat_open_input(&m_format, name.constData(), nullptr, &options);
    av_dict_free(&options);
    if (result < 0) {
        if (error)
            *error = QStringLiteral("Cannot open audio source: %1").arg(ffmpegError(result));
        close();
        return false;
    }

    result = avformat_find_stream_info(m_format, nullptr);
    if (result < 0) {
        if (error)
            *error = QStringLiteral("Cannot read media stream information: %1")
                         .arg(ffmpegError(result));
        close();
        return false;
    }

    const AVCodec *decoder = nullptr;
    result = av_find_best_stream(m_format, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (result < 0 || !decoder) {
        if (error)
            *error = QStringLiteral("The source does not contain a decodable audio stream.");
        close();
        return false;
    }

    m_streamIndex = result;
    m_stream = m_format->streams[m_streamIndex];
    m_codec = avcodec_alloc_context3(decoder);
    if (!m_codec) {
        if (error)
            *error = QStringLiteral("FFmpeg could not allocate an audio decoder.");
        close();
        return false;
    }

    result = avcodec_parameters_to_context(m_codec, m_stream->codecpar);
    if (result < 0) {
        if (error)
            *error = QStringLiteral("Cannot configure the audio decoder: %1")
                         .arg(ffmpegError(result));
        close();
        return false;
    }

    result = avcodec_open2(m_codec, decoder, nullptr);
    if (result < 0) {
        if (error)
            *error = QStringLiteral("Cannot initialize the audio decoder: %1")
                         .arg(ffmpegError(result));
        close();
        return false;
    }

    if (m_codec->sample_rate <= 0 || m_codec->sample_fmt == AV_SAMPLE_FMT_NONE
        || m_codec->ch_layout.nb_channels <= 0) {
        if (error)
            *error = QStringLiteral("The audio stream has an unsupported format.");
        close();
        return false;
    }

    if (!initializeResampler(error)) {
        close();
        return false;
    }

    m_packet = av_packet_alloc();
    m_frame = av_frame_alloc();
    if (!m_packet || !m_frame) {
        if (error)
            *error = QStringLiteral("FFmpeg could not allocate decode buffers.");
        close();
        return false;
    }

    if (metadata) {
        *metadata = {};
        const AVDictionary *streamTags = m_stream->metadata;
        const AVDictionary *formatTags = m_format->metadata;
        metadata->title = readTag(streamTags, formatTags, {"title", "TIT2", "INAM"});
        metadata->artist = readTag(streamTags, formatTags, {"artist", "author", "TPE1", "IART"});
        metadata->album = readTag(streamTags, formatTags, {"album", "TALB", "IPRD"});
        metadata->albumArtist = readTag(streamTags, formatTags, {"album_artist", "albumartist", "TPE2"});
        metadata->genre = readTag(streamTags, formatTags, {"genre", "TCON", "IGNR"});
        metadata->date = readTag(streamTags, formatTags, {"date", "year", "originaldate", "TDRC", "TYER", "ICRD"});
        metadata->comment = readTag(streamTags, formatTags, {"comment", "description"});
        metadata->codec = decoder->long_name
            ? QString::fromUtf8(decoder->long_name) : QString::fromUtf8(decoder->name);
        metadata->container = m_format->iformat && m_format->iformat->long_name
            ? QString::fromUtf8(m_format->iformat->long_name) : QString();
        parseIndexTag(readTag(streamTags, formatTags, {"track", "tracknumber", "TRCK"}),
                      &metadata->trackNumber, &metadata->trackTotal);
        parseIndexTag(readTag(streamTags, formatTags, {"disc", "discnumber", "TPOS"}),
                      &metadata->discNumber, &metadata->discTotal);

        int64_t bitRate = m_stream->codecpar->bit_rate;
        if (bitRate <= 0)
            bitRate = m_codec->bit_rate;
        if (bitRate <= 0)
            bitRate = m_format->bit_rate;
        metadata->bitRateKbps = bitRate > 0 ? static_cast<int>((bitRate + 500) / 1000) : 0;
        metadata->sampleRate = m_codec->sample_rate;
        metadata->channelCount = m_codec->ch_layout.nb_channels;

        int bitDepth = m_stream->codecpar->bits_per_raw_sample;
        if (bitDepth <= 0)
            bitDepth = m_stream->codecpar->bits_per_coded_sample;
        if (bitDepth <= 0)
            bitDepth = av_get_bits_per_sample(m_codec->codec_id);
        metadata->bitDepth = std::max(0, bitDepth);
    }

    if (durationMs) {
        qint64 duration = -1;
        if (m_format->duration != AV_NOPTS_VALUE) {
            duration = av_rescale_q(m_format->duration,
                                    AVRational{1, AV_TIME_BASE},
                                    MillisecondsTimeBase);
        } else if (m_stream->duration != AV_NOPTS_VALUE) {
            duration = av_rescale_q(m_stream->duration,
                                    m_stream->time_base,
                                    MillisecondsTimeBase);
        }
        *durationMs = duration;
    }

    m_demuxEof = false;
    m_flushSent = false;
    m_resamplerFlushed = false;
    m_nextTimestampMs = 0;
    return true;
}

bool FfmpegDecoder::initializeResampler(QString *error)
{
    AVChannelLayout outputLayout{};
    av_channel_layout_default(&outputLayout, m_outputChannels);

    const int result = swr_alloc_set_opts2(
        &m_resampler,
        &outputLayout,
        m_outputSampleFormat,
        m_outputSampleRate,
        &m_codec->ch_layout,
        m_codec->sample_fmt,
        m_codec->sample_rate,
        0,
        nullptr);

    av_channel_layout_uninit(&outputLayout);

    if (result < 0 || !m_resampler) {
        if (error)
            *error = QStringLiteral("Cannot allocate the PCM resampler: %1")
                         .arg(ffmpegError(result < 0 ? result : AVERROR(ENOMEM)));
        return false;
    }

    const int initResult = swr_init(m_resampler);
    if (initResult < 0) {
        if (error)
            *error = QStringLiteral("Cannot initialize the PCM resampler: %1")
                         .arg(ffmpegError(initResult));
        return false;
    }
    return true;
}

FfmpegDecoder::Result FfmpegDecoder::read(QByteArray *pcm,
                                          qint64 *timestampMs,
                                          QString *error)
{
    if (!m_codec || !m_frame || !m_packet || !m_resampler) {
        if (error)
            *error = QStringLiteral("No audio source is open.");
        return Result::Error;
    }

    pcm->clear();

    for (;;) {
        if (m_cancel && m_cancel->load(std::memory_order_relaxed))
            return Result::End;

        int result = avcodec_receive_frame(m_codec, m_frame);
        if (result == 0) {
            const int outputCapacity = static_cast<int>(av_rescale_rnd(
                swr_get_delay(m_resampler, m_codec->sample_rate) + m_frame->nb_samples,
                m_outputSampleRate,
                m_codec->sample_rate,
                AV_ROUND_UP));

            const int bytesPerSample = av_get_bytes_per_sample(m_outputSampleFormat);
            if (outputCapacity <= 0 || bytesPerSample <= 0) {
                av_frame_unref(m_frame);
                if (error)
                    *error = QStringLiteral("The decoder produced an invalid PCM frame.");
                return Result::Error;
            }

            pcm->resize(outputCapacity * m_outputChannels * bytesPerSample);
            uint8_t *output[] = {
                reinterpret_cast<uint8_t *>(pcm->data())
            };

            std::vector<const uint8_t *> inputPlanes;
            const int inputPlaneCount = av_sample_fmt_is_planar(m_codec->sample_fmt)
                ? m_codec->ch_layout.nb_channels : 1;
            inputPlanes.reserve(inputPlaneCount);
            for (int plane = 0; plane < inputPlaneCount; ++plane)
                inputPlanes.push_back(m_frame->extended_data[plane]);

            const int converted = swr_convert(
                m_resampler,
                output,
                outputCapacity,
                inputPlanes.data(),
                m_frame->nb_samples);

            if (converted < 0) {
                av_frame_unref(m_frame);
                if (error)
                    *error = QStringLiteral("PCM conversion failed: %1")
                                 .arg(ffmpegError(converted));
                return Result::Error;
            }

            pcm->resize(converted * m_outputChannels * bytesPerSample);

            qint64 pts = m_nextTimestampMs;
            if (m_frame->best_effort_timestamp != AV_NOPTS_VALUE) {
                pts = av_rescale_q(m_frame->best_effort_timestamp,
                                   m_stream->time_base,
                                   MillisecondsTimeBase);
            }
            m_nextTimestampMs = pts + av_rescale_q(
                m_frame->nb_samples,
                AVRational{1, m_codec->sample_rate},
                MillisecondsTimeBase);

            if (timestampMs)
                *timestampMs = pts;

            av_frame_unref(m_frame);
            if (!pcm->isEmpty())
                return Result::Frame;
            continue;
        }

        if (result == AVERROR_EOF)
            return flushResampler(pcm, timestampMs, error);

        if (result != AVERROR(EAGAIN)) {
            if (error)
                *error = QStringLiteral("Audio decoding failed: %1").arg(ffmpegError(result));
            return Result::Error;
        }

        if (m_demuxEof) {
            if (!m_flushSent) {
                result = avcodec_send_packet(m_codec, nullptr);
                if (result < 0 && result != AVERROR_EOF) {
                    if (error)
                        *error = QStringLiteral("Cannot flush the audio decoder: %1")
                                     .arg(ffmpegError(result));
                    return Result::Error;
                }
                m_flushSent = true;
                continue;
            }
            return flushResampler(pcm, timestampMs, error);
        }

        for (;;) {
            result = av_read_frame(m_format, m_packet);
            if (result == AVERROR_EOF) {
                m_demuxEof = true;
                break;
            }
            if (result < 0) {
                if (m_cancel && m_cancel->load(std::memory_order_relaxed))
                    return Result::End;
                if (error)
                    *error = QStringLiteral("Cannot read audio data: %1")
                                 .arg(ffmpegError(result));
                return Result::Error;
            }

            if (m_packet->stream_index == m_streamIndex) {
                const int sendResult = avcodec_send_packet(m_codec, m_packet);
                av_packet_unref(m_packet);
                if (sendResult < 0 && sendResult != AVERROR(EAGAIN)) {
                    if (error)
                        *error = QStringLiteral("Cannot submit audio packet: %1")
                                     .arg(ffmpegError(sendResult));
                    return Result::Error;
                }
                break;
            }

            av_packet_unref(m_packet);
        }
    }
}

FfmpegDecoder::Result FfmpegDecoder::flushResampler(QByteArray *pcm,
                                                    qint64 *timestampMs,
                                                    QString *error)
{
    if (m_resamplerFlushed)
        return Result::End;

    m_resamplerFlushed = true;
    const int delayed = static_cast<int>(swr_get_delay(m_resampler, m_codec->sample_rate));
    if (delayed <= 0)
        return Result::End;

    const int outputCapacity = static_cast<int>(av_rescale_rnd(
        delayed, m_outputSampleRate, m_codec->sample_rate, AV_ROUND_UP));
    const int bytesPerSample = av_get_bytes_per_sample(m_outputSampleFormat);
    if (outputCapacity <= 0 || bytesPerSample <= 0)
        return Result::End;

    pcm->resize(outputCapacity * m_outputChannels * bytesPerSample);
    uint8_t *output[] = {reinterpret_cast<uint8_t *>(pcm->data())};
    const int converted = swr_convert(m_resampler, output, outputCapacity, nullptr, 0);
    if (converted < 0) {
        if (error)
            *error = QStringLiteral("Cannot flush PCM conversion: %1")
                         .arg(ffmpegError(converted));
        return Result::Error;
    }

    pcm->resize(converted * m_outputChannels * bytesPerSample);
    if (timestampMs)
        *timestampMs = m_nextTimestampMs;
    return pcm->isEmpty() ? Result::End : Result::Frame;
}

bool FfmpegDecoder::seek(qint64 positionMs, QString *error)
{
    if (!m_format || !m_codec || !m_stream)
        return false;

    const int64_t target = av_rescale_q(
        std::max<qint64>(0, positionMs),
        MillisecondsTimeBase,
        m_stream->time_base);
    const int result = av_seek_frame(m_format, m_streamIndex, target, AVSEEK_FLAG_BACKWARD);
    if (result < 0) {
        if (error)
            *error = QStringLiteral("Cannot seek in audio source: %1").arg(ffmpegError(result));
        return false;
    }

    avcodec_flush_buffers(m_codec);
    swr_close(m_resampler);
    const int initResult = swr_init(m_resampler);
    if (initResult < 0) {
        if (error)
            *error = QStringLiteral("Cannot reset PCM conversion after seeking: %1")
                         .arg(ffmpegError(initResult));
        return false;
    }

    m_demuxEof = false;
    m_flushSent = false;
    m_resamplerFlushed = false;
    m_nextTimestampMs = std::max<qint64>(0, positionMs);
    return true;
}

QString FfmpegDecoder::ffmpegError(int errorCode) const
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(errorCode, buffer, sizeof(buffer));
    return QString::fromUtf8(buffer);
}

void FfmpegDecoder::close()
{
    av_packet_free(&m_packet);
    av_frame_free(&m_frame);
    swr_free(&m_resampler);
    avcodec_free_context(&m_codec);
    if (m_format)
        avformat_close_input(&m_format);

    m_stream = nullptr;
    m_streamIndex = -1;
    m_cancel = nullptr;
    m_outputSampleRate = 0;
    m_outputChannels = 0;
    m_outputSampleFormat = AV_SAMPLE_FMT_NONE;
    m_demuxEof = false;
    m_flushSent = false;
    m_resamplerFlushed = false;
    m_nextTimestampMs = 0;
}
