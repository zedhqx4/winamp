#pragma once

#include "playbackbackend.h"
#include "spectrumanalyzer.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QByteArray>
#include <QIODevice>
#include <QMutex>
#include <QTimer>
#include <QWaitCondition>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

class PcmBufferDevice final : public QIODevice
{
public:
    explicit PcmBufferDevice(QObject *parent = nullptr);

    bool isSequential() const override;
    qint64 bytesAvailable() const override;
    void clear();
    void wakeAll();
    bool writePcm(const QByteArray &pcm,
                  const std::atomic_bool &stopRequested,
                  const std::atomic_bool &paused,
                  const std::atomic_uint64_t &generation,
                  uint64_t writerGeneration);

protected:
    qint64 readData(char *data, qint64 maxSize) override;
    qint64 writeData(const char *data, qint64 size) override;

private:
    static constexpr qsizetype MaximumBufferedBytes = 256 * 1024;

    mutable QMutex m_mutex;
    QWaitCondition m_spaceAvailable;
    QByteArray m_buffer;
    qsizetype m_readOffset = 0;
};

class FfmpegPlaybackBackend final : public PlaybackBackend
{
    Q_OBJECT

public:
    explicit FfmpegPlaybackBackend(QObject *parent = nullptr);
    ~FfmpegPlaybackBackend() override;

    void setSource(const QUrl &source) override;
    void play() override;
    void pause() override;
    void stop() override;
    void seek(qint64 position) override;
    void setVolume(float volume) override;
    void setEqualizerSettings(const EqualizerSettings &settings) override;
    EqualizerSettings equalizerSettings() const override;
    QByteArray outputDeviceId() const override;
    void setOutputDeviceId(const QByteArray &id) override;
    int outputBufferMs() const override;
    void setOutputBufferMs(int durationMs) override;

    State state() const override;
    qint64 position() const override;
    qint64 duration() const override;
    TrackMetadata metadata() const override;

private slots:
    void startOutput();
    void pollPlayback();

private:
    bool configureAudioOutput();
    void reconfigureAudioOutput();
    void decodeLoop(QUrl source);
    void setState(State state);
    void waitForControl();
    bool takeSeekRequest(qint64 *positionMs);

    PcmBufferDevice m_pcmDevice;
    QAudioSink *m_sink = nullptr;
    QAudioFormat m_outputFormat;
    QByteArray m_outputDeviceId;
    int m_outputBufferMs = 125;
    PcmEqualizer m_equalizer;
    SpectrumAnalyzer m_spectrumAnalyzer;
    QTimer m_pollTimer;

    std::thread m_worker;
    std::atomic_bool m_stopRequested{false};
    std::atomic_bool m_paused{false};
    std::atomic_bool m_workerRunning{false};
    std::atomic_bool m_decodeFinished{false};
    std::atomic_bool m_decodeFailed{false};
    std::atomic_uint64_t m_decodeGeneration{0};
    std::atomic<qint64> m_framesDecoded{0};
    std::atomic<qint64> m_durationMs{-1};
    std::atomic<qint64> m_seekBaseMs{0};
    std::atomic<qint64> m_positionMs{0};
    std::atomic<State> m_state{State::Stopped};

    mutable QMutex m_metadataMutex;
    TrackMetadata m_metadata;
    QUrl m_source;
    float m_volume = 0.70f;

    std::mutex m_controlMutex;
    std::condition_variable m_controlChanged;
    bool m_seekRequested = false;
    qint64 m_pendingSeekMs = 0;

    int m_bytesPerFrame = 0;
    int m_bytesPerSecond = 0;
    bool m_endEmitted = false;
};
