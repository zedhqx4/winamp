#include "ffmpegplaybackbackend.h"
#include "ffmpegdecoder.h"

extern "C" {
#include <libavutil/samplefmt.h>
}

#include <QAudioDevice>
#include <QMediaDevices>
#include <QSettings>
#include <QMutexLocker>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <utility>

namespace {
AVSampleFormat ffmpegSampleFormat(QAudioFormat::SampleFormat format)
{
    switch (format) {
    case QAudioFormat::UInt8:
        return AV_SAMPLE_FMT_U8;
    case QAudioFormat::Int16:
        return AV_SAMPLE_FMT_S16;
    case QAudioFormat::Int32:
        return AV_SAMPLE_FMT_S32;
    case QAudioFormat::Float:
        return AV_SAMPLE_FMT_FLT;
    case QAudioFormat::Unknown:
    default:
        return AV_SAMPLE_FMT_NONE;
    }
}
}

PcmBufferDevice::PcmBufferDevice(QObject *parent)
    : QIODevice(parent)
{
    open(QIODevice::ReadOnly);
}

bool PcmBufferDevice::isSequential() const
{
    return true;
}

qint64 PcmBufferDevice::bytesAvailable() const
{
    QMutexLocker locker(&m_mutex);
    return (m_buffer.size() - m_readOffset) + QIODevice::bytesAvailable();
}

void PcmBufferDevice::clear()
{
    QMutexLocker locker(&m_mutex);
    m_buffer.clear();
    m_readOffset = 0;
    m_spaceAvailable.wakeAll();
}

void PcmBufferDevice::wakeAll()
{
    QMutexLocker locker(&m_mutex);
    m_spaceAvailable.wakeAll();
}

bool PcmBufferDevice::writePcm(const QByteArray &pcm,
                               const std::atomic_bool &stopRequested,
                               const std::atomic_bool &paused,
                               const std::atomic_uint64_t &generation,
                               uint64_t writerGeneration)
{
    qsizetype offset = 0;
    while (offset < pcm.size()) {
        m_mutex.lock();

        qsizetype available = m_buffer.size() - m_readOffset;
        while ((available >= MaximumBufferedBytes || paused.load(std::memory_order_relaxed))
               && !stopRequested.load(std::memory_order_relaxed)) {
            m_spaceAvailable.wait(&m_mutex, 25);
            available = m_buffer.size() - m_readOffset;
        }

        if (stopRequested.load(std::memory_order_relaxed)
            || generation.load(std::memory_order_relaxed) != writerGeneration) {
            m_mutex.unlock();
            return false;
        }

        if (m_readOffset > 0) {
            m_buffer.remove(0, m_readOffset);
            m_readOffset = 0;
            available = m_buffer.size();
        }

        const qsizetype room = MaximumBufferedBytes - available;
        const qsizetype amount = std::min(room, pcm.size() - offset);
        if (amount > 0) {
            m_buffer.append(pcm.constData() + offset, amount);
            offset += amount;
        }

        m_mutex.unlock();
        if (amount > 0)
            emit readyRead();
    }

    return true;
}

qint64 PcmBufferDevice::readData(char *data, qint64 maxSize)
{
    if (maxSize <= 0)
        return 0;

    QMutexLocker locker(&m_mutex);
    const qsizetype available = m_buffer.size() - m_readOffset;
    const qsizetype amount = std::min<qsizetype>(
        available, static_cast<qsizetype>(maxSize));

    if (amount <= 0)
        return 0;

    std::memcpy(data, m_buffer.constData() + m_readOffset,
                static_cast<size_t>(amount));
    m_readOffset += amount;

    if (m_readOffset == m_buffer.size()) {
        m_buffer.clear();
        m_readOffset = 0;
    }

    m_spaceAvailable.wakeAll();
    return amount;
}

qint64 PcmBufferDevice::writeData(const char *, qint64)
{
    return -1;
}

FfmpegPlaybackBackend::FfmpegPlaybackBackend(QObject *parent)
    : PlaybackBackend(parent)
{
    QSettings settings;
    m_outputDeviceId = settings.value(QStringLiteral("audio/outputDeviceId")).toByteArray();
    m_outputBufferMs = qBound(50,
        settings.value(QStringLiteral("audio/outputBufferMs"), 125).toInt(), 1000);
    configureAudioOutput();

    connect(&m_pollTimer, &QTimer::timeout,
            this, &FfmpegPlaybackBackend::pollPlayback);
    connect(&m_pcmDevice, &QIODevice::readyRead, this, [this] {
        if (m_sink
            && m_sink->state() == QAudio::IdleState
            && !m_paused.load(std::memory_order_relaxed)
            && !m_stopRequested.load(std::memory_order_relaxed)
            && m_pcmDevice.bytesAvailable() > 0) {
            startOutput();
        }
    });
    m_pollTimer.setInterval(50);
    m_pollTimer.start();
}

bool FfmpegPlaybackBackend::configureAudioOutput()
{
    if (m_sink) {
        m_sink->stop();
        delete m_sink;
        m_sink = nullptr;
    }

    QAudioDevice device;
    if (!m_outputDeviceId.isEmpty()) {
        for (const QAudioDevice &candidate : QMediaDevices::audioOutputs()) {
            if (candidate.id() == m_outputDeviceId) {
                device = candidate;
                break;
            }
        }
    }
    if (device.isNull()) {
        device = QMediaDevices::defaultAudioOutput();
        if (!m_outputDeviceId.isEmpty()) {
            m_outputDeviceId.clear();
            QSettings().setValue(QStringLiteral("audio/outputDeviceId"), QByteArray());
        }
    }
    if (device.isNull())
        return false;

    const QAudioFormat format = device.preferredFormat();
    const AVSampleFormat sampleFormat = ffmpegSampleFormat(format.sampleFormat());
    if (sampleFormat == AV_SAMPLE_FMT_NONE
        || format.sampleRate() <= 0 || format.channelCount() <= 0)
        return false;

    m_outputFormat = format;
    m_sink = new QAudioSink(device, m_outputFormat, this);
    m_bytesPerFrame = m_outputFormat.channelCount()
        * av_get_bytes_per_sample(sampleFormat);
    m_bytesPerSecond = m_bytesPerFrame * m_outputFormat.sampleRate();
    const int requestedBytes = m_bytesPerSecond * m_outputBufferMs / 1000;
    m_sink->setBufferSize(std::max(requestedBytes, m_bytesPerFrame * 256));
    m_sink->setVolume(m_volume);
    return true;
}

void FfmpegPlaybackBackend::reconfigureAudioOutput()
{
    const State previousState = m_state.load(std::memory_order_relaxed);
    const bool restart = previousState != State::Stopped && !m_source.isEmpty();
    const bool wasPaused = previousState == State::Paused;
    const qint64 previousPosition = m_positionMs.load(std::memory_order_relaxed);
    const QUrl source = m_source;

    if (restart)
        stop();

    if (!configureAudioOutput()) {
        emit errorOccurred(QStringLiteral("The selected audio output is unavailable or unsupported."));
        return;
    }

    if (restart) {
        setSource(source);
        play();
        if (previousPosition > 0)
            seek(previousPosition);
        if (wasPaused)
            pause();
    }
}

FfmpegPlaybackBackend::~FfmpegPlaybackBackend()
{
    stop();
    if (m_sink)
        m_sink->stop();
    m_pcmDevice.close();
}

void FfmpegPlaybackBackend::setSource(const QUrl &source)
{
    stop();
    m_source = source;
    m_durationMs.store(-1, std::memory_order_relaxed);
    m_seekBaseMs.store(0, std::memory_order_relaxed);
    m_positionMs.store(0, std::memory_order_relaxed);

    {
        QMutexLocker locker(&m_metadataMutex);
        m_metadata = {};
    }

    {
        std::lock_guard<std::mutex> lock(m_controlMutex);
        m_seekRequested = false;
        m_pendingSeekMs = 0;
    }

    emit durationChanged(-1);
    emit positionChanged(0);
    emit metadataChanged(TrackMetadata{});
}

void FfmpegPlaybackBackend::play()
{
    if (m_source.isEmpty())
        return;

    if (!m_sink) {
        emit errorOccurred(QStringLiteral("No supported audio output device is available."));
        return;
    }

    if (m_paused.exchange(false, std::memory_order_relaxed)) {
        m_sink->resume();
        m_pcmDevice.wakeAll();
        m_controlChanged.notify_all();
        setState(State::Playing);
        return;
    }

    if (m_workerRunning.load(std::memory_order_relaxed))
        return;

    if (m_decodeFinished.load(std::memory_order_relaxed) && !m_endEmitted) {
        // Decoding has reached EOF, but the last PCM buffers are still playing.
        startOutput();
        return;
    }

    if (m_worker.joinable())
        m_worker.join();

    const bool restartingFinishedTrack = m_decodeFinished.load(std::memory_order_relaxed);
    m_stopRequested.store(false, std::memory_order_relaxed);
    m_decodeFinished.store(false, std::memory_order_relaxed);
    m_decodeFailed.store(false, std::memory_order_relaxed);
    m_framesDecoded.store(0, std::memory_order_relaxed);
    m_endEmitted = false;

    if (restartingFinishedTrack) {
        m_seekBaseMs.store(0, std::memory_order_relaxed);
        m_positionMs.store(0, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(m_controlMutex);
        m_seekRequested = false;
        m_pendingSeekMs = 0;
        emit positionChanged(0);
    }

    m_paused.store(false, std::memory_order_relaxed);
    m_pcmDevice.clear();
    m_sink->reset();
    m_sink->setVolume(m_volume);
    m_workerRunning.store(true, std::memory_order_relaxed);
    setState(State::Playing);

    const QUrl source = m_source;
    m_worker = std::thread(&FfmpegPlaybackBackend::decodeLoop, this, source);
}

void FfmpegPlaybackBackend::pause()
{
    if (m_state.load(std::memory_order_relaxed) != State::Playing)
        return;

    if (!m_paused.exchange(true, std::memory_order_relaxed)) {
        if (m_sink)
            m_sink->suspend();
        m_pcmDevice.wakeAll();
        m_controlChanged.notify_all();
        setState(State::Paused);
    }
}

void FfmpegPlaybackBackend::stop()
{
    m_stopRequested.store(true, std::memory_order_relaxed);
    m_decodeGeneration.fetch_add(1, std::memory_order_relaxed);
    m_paused.store(false, std::memory_order_relaxed);
    m_controlChanged.notify_all();
    m_pcmDevice.wakeAll();

    if (m_worker.joinable())
        m_worker.join();

    m_workerRunning.store(false, std::memory_order_relaxed);
    m_decodeFinished.store(false, std::memory_order_relaxed);
    m_decodeFailed.store(false, std::memory_order_relaxed);
    m_framesDecoded.store(0, std::memory_order_relaxed);

    if (m_sink)
        m_sink->stop();
    m_pcmDevice.clear();

    m_seekBaseMs.store(0, std::memory_order_relaxed);
    m_positionMs.store(0, std::memory_order_relaxed);
    setState(State::Stopped);
    emit positionChanged(0);
}

void FfmpegPlaybackBackend::seek(qint64 position)
{
    const qint64 target = std::max<qint64>(0, position);
    const qint64 duration = m_durationMs.load(std::memory_order_relaxed);
    const qint64 clamped = duration >= 0 ? std::min(target, duration) : target;

    m_seekBaseMs.store(clamped, std::memory_order_relaxed);
    m_positionMs.store(clamped, std::memory_order_relaxed);
    m_framesDecoded.store(0, std::memory_order_relaxed);
    m_decodeGeneration.fetch_add(1, std::memory_order_relaxed);
    m_pcmDevice.clear();

    {
        std::lock_guard<std::mutex> lock(m_controlMutex);
        m_pendingSeekMs = clamped;
        m_seekRequested = true;
    }
    m_controlChanged.notify_all();

    const bool restartDecoder = !m_workerRunning.load(std::memory_order_relaxed)
        && m_decodeFinished.load(std::memory_order_relaxed)
        && !m_source.isEmpty();

    if (restartDecoder) {
        if (m_worker.joinable())
            m_worker.join();
        m_stopRequested.store(false, std::memory_order_relaxed);
        m_decodeFinished.store(false, std::memory_order_relaxed);
        m_decodeFailed.store(false, std::memory_order_relaxed);
        m_framesDecoded.store(0, std::memory_order_relaxed);
        m_endEmitted = false;
        m_pcmDevice.clear();
        m_workerRunning.store(true, std::memory_order_relaxed);
        const QUrl source = m_source;
        m_worker = std::thread(&FfmpegPlaybackBackend::decodeLoop, this, source);
    }

    if (m_sink && (m_workerRunning.load(std::memory_order_relaxed)
                   || m_decodeFinished.load(std::memory_order_relaxed))) {
        m_sink->reset();
        m_sink->start(&m_pcmDevice);
        if (m_paused.load(std::memory_order_relaxed))
            m_sink->suspend();
        else
            setState(State::Playing);
    }

    emit positionChanged(clamped);
}

void FfmpegPlaybackBackend::setVolume(float volume)
{
    m_volume = qBound(0.0f, volume, 1.0f);
    if (m_sink)
        m_sink->setVolume(m_volume);
}

void FfmpegPlaybackBackend::setEqualizerSettings(const EqualizerSettings &settings)
{
    m_equalizer.setSettings(settings);
}

EqualizerSettings FfmpegPlaybackBackend::equalizerSettings() const
{
    return m_equalizer.settings();
}

QByteArray FfmpegPlaybackBackend::outputDeviceId() const
{
    return m_outputDeviceId;
}

void FfmpegPlaybackBackend::setOutputDeviceId(const QByteArray &id)
{
    if (m_outputDeviceId == id)
        return;
    m_outputDeviceId = id;
    QSettings().setValue(QStringLiteral("audio/outputDeviceId"), id);
    reconfigureAudioOutput();
}

int FfmpegPlaybackBackend::outputBufferMs() const
{
    return m_outputBufferMs;
}

void FfmpegPlaybackBackend::setOutputBufferMs(int durationMs)
{
    const int bounded = qBound(50, durationMs, 1000);
    if (m_outputBufferMs == bounded)
        return;
    m_outputBufferMs = bounded;
    QSettings().setValue(QStringLiteral("audio/outputBufferMs"), bounded);
    reconfigureAudioOutput();
}


PlaybackBackend::State FfmpegPlaybackBackend::state() const
{
    return m_state.load(std::memory_order_relaxed);
}

qint64 FfmpegPlaybackBackend::position() const
{
    return m_positionMs.load(std::memory_order_relaxed);
}

qint64 FfmpegPlaybackBackend::duration() const
{
    return m_durationMs.load(std::memory_order_relaxed);
}

TrackMetadata FfmpegPlaybackBackend::metadata() const
{
    QMutexLocker locker(&m_metadataMutex);
    return m_metadata;
}

void FfmpegPlaybackBackend::startOutput()
{
    if (!m_sink || m_stopRequested.load(std::memory_order_relaxed))
        return;

    if (m_sink->state() == QAudio::StoppedState
        || m_sink->state() == QAudio::IdleState) {
        m_sink->start(&m_pcmDevice);
        m_sink->setVolume(m_volume);
    }

    if (m_paused.load(std::memory_order_relaxed)) {
        m_sink->suspend();
        setState(State::Paused);
    } else {
        setState(State::Playing);
    }
}

void FfmpegPlaybackBackend::pollPlayback()
{
    if (m_sink && m_state.load(std::memory_order_relaxed) == State::Playing) {
        qint64 position = m_seekBaseMs.load(std::memory_order_relaxed)
            + m_sink->processedUSecs() / 1000;
        const qint64 duration = m_durationMs.load(std::memory_order_relaxed);
        if (duration >= 0)
            position = std::min(position, duration);

        if (position != m_positionMs.exchange(position, std::memory_order_relaxed))
            emit positionChanged(position);
    }

    if (!m_decodeFinished.load(std::memory_order_relaxed) || m_endEmitted)
        return;

    if (m_decodeFailed.load(std::memory_order_relaxed)) {
        m_endEmitted = true;
        if (m_sink)
            m_sink->stop();
        setState(State::Stopped);
        return;
    }

    if (m_state.load(std::memory_order_relaxed) == State::Paused)
        return;

    if (!m_sink || m_bytesPerSecond <= 0) {
        m_endEmitted = true;
        setState(State::Stopped);
        emit endOfMedia();
        return;
    }

    if (m_pcmDevice.bytesAvailable() != 0)
        return;

    const qint64 decodedFrames = m_framesDecoded.load(std::memory_order_relaxed);
    if (decodedFrames == 0) {
        m_endEmitted = true;
        m_sink->stop();
        setState(State::Stopped);
        emit errorOccurred(QStringLiteral("The source contained no decodable audio."));
        return;
    }
    const qint64 expectedUsecs = decodedFrames * 1000000 / m_outputFormat.sampleRate();
    if (m_sink->processedUSecs() + 20000 < expectedUsecs)
        return;

    m_endEmitted = true;
    m_sink->stop();

    if (m_worker.joinable())
        m_worker.join();

    m_workerRunning.store(false, std::memory_order_relaxed);
    const qint64 duration = m_durationMs.load(std::memory_order_relaxed);
    if (duration >= 0) {
        m_positionMs.store(duration, std::memory_order_relaxed);
        emit positionChanged(duration);
    }
    setState(State::Stopped);
    emit endOfMedia();
}

void FfmpegPlaybackBackend::decodeLoop(QUrl source)
{
    FfmpegDecoder decoder;
    const AVSampleFormat sampleFormat =
        ffmpegSampleFormat(m_outputFormat.sampleFormat());

    TrackMetadata metadata;
    QString error;
    qint64 durationMs = -1;
    if (!decoder.open(source,
                      m_outputFormat.sampleRate(),
                      m_outputFormat.channelCount(),
                      sampleFormat,
                      &m_stopRequested,
                      &metadata,
                      &durationMs,
                      &error)) {
        if (!m_stopRequested.load(std::memory_order_relaxed)) {
            emit errorOccurred(error);
            m_decodeFailed.store(true, std::memory_order_relaxed);
        }
        m_decodeFinished.store(true, std::memory_order_relaxed);
        m_workerRunning.store(false, std::memory_order_relaxed);
        return;
    }

    {
        QMutexLocker locker(&m_metadataMutex);
        m_metadata = metadata;
    }
    m_equalizer.configure(m_outputFormat.sampleRate(),
                          m_outputFormat.channelCount(),
                          m_outputFormat.sampleFormat());
    m_spectrumAnalyzer.configure(m_outputFormat.sampleRate(),
                                 m_outputFormat.channelCount(),
                                 m_outputFormat.sampleFormat());
    m_durationMs.store(durationMs, std::memory_order_relaxed);
    emit metadataChanged(metadata);
    emit durationChanged(durationMs);
    bool outputStartQueued = false;

    for (;;) {
        if (m_stopRequested.load(std::memory_order_relaxed))
            break;

        waitForControl();
        if (m_stopRequested.load(std::memory_order_relaxed))
            break;

        qint64 seekPosition = 0;
        if (takeSeekRequest(&seekPosition)) {
            if (!decoder.seek(seekPosition, &error)) {
                emit errorOccurred(error);
                m_decodeFailed.store(true, std::memory_order_relaxed);
                break;
            }
            m_spectrumAnalyzer.reset();
            if (m_paused.load(std::memory_order_relaxed))
                continue;
        }

        const uint64_t frameGeneration =
            m_decodeGeneration.load(std::memory_order_relaxed);
        QByteArray pcm;
        qint64 timestampMs = 0;
        const FfmpegDecoder::Result result = decoder.read(&pcm, &timestampMs, &error);

        if (result == FfmpegDecoder::Result::Frame) {
            if (pcm.isEmpty())
                continue;

            m_equalizer.process(pcm);

            QVector<float> spectrumLevels;
            if (m_spectrumAnalyzer.process(pcm, &spectrumLevels))
                emit spectrumChanged(spectrumLevels);

            if (!m_pcmDevice.writePcm(pcm, m_stopRequested, m_paused,
                                      m_decodeGeneration, frameGeneration)) {
                if (!m_stopRequested.load(std::memory_order_relaxed)
                    && m_decodeGeneration.load(std::memory_order_relaxed) != frameGeneration)
                    continue;
                break;
            }

            if (m_bytesPerFrame > 0)
                m_framesDecoded.fetch_add(pcm.size() / m_bytesPerFrame,
                                          std::memory_order_relaxed);
            if (!outputStartQueued) {
                outputStartQueued = true;
                QMetaObject::invokeMethod(this, "startOutput", Qt::QueuedConnection);
            }
            continue;
        }

        if (result == FfmpegDecoder::Result::End)
            break;

        emit errorOccurred(error);
        m_decodeFailed.store(true, std::memory_order_relaxed);
        break;
    }

    decoder.close();
    m_decodeFinished.store(true, std::memory_order_relaxed);
    m_workerRunning.store(false, std::memory_order_relaxed);
}

void FfmpegPlaybackBackend::setState(State state)
{
    if (m_state.exchange(state, std::memory_order_relaxed) != state)
        emit stateChanged(state);
}

void FfmpegPlaybackBackend::waitForControl()
{
    std::unique_lock<std::mutex> lock(m_controlMutex);
    m_controlChanged.wait(lock, [this] {
        return m_stopRequested.load(std::memory_order_relaxed)
            || !m_paused.load(std::memory_order_relaxed)
            || m_seekRequested;
    });
}

bool FfmpegPlaybackBackend::takeSeekRequest(qint64 *positionMs)
{
    std::lock_guard<std::mutex> lock(m_controlMutex);
    if (!m_seekRequested)
        return false;

    *positionMs = m_pendingSeekMs;
    m_seekRequested = false;
    return true;
}


