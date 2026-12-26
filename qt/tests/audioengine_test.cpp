#include "audioengine.h"
#include "ffmpegdecoder.h"
#include "ffmpegplaybackbackend.h"
#include "pcmequalizer.h"
#include "spectrumanalyzer.h"

#include <QFile>
#include <QFileInfo>
#include <QMediaDevices>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

class FakePlaybackBackend final : public PlaybackBackend
{
    Q_OBJECT

public:
    explicit FakePlaybackBackend(QObject *parent = nullptr)
        : PlaybackBackend(parent)
    {
    }

    void setSource(const QUrl &source) override
    {
        m_source = source;
        m_position = 0;
        m_duration = 10000;
        emit durationChanged(m_duration);
    }

    void play() override
    {
        ++m_playCount;
        m_state = State::Playing;
        emit stateChanged(m_state);
    }

    void pause() override
    {
        m_state = State::Paused;
        emit stateChanged(m_state);
    }

    void stop() override
    {
        m_state = State::Stopped;
        m_position = 0;
        emit stateChanged(m_state);
        emit positionChanged(m_position);
    }

    void seek(qint64 position) override
    {
        m_position = qBound<qint64>(0, position, m_duration);
        emit positionChanged(m_position);
    }

    void setVolume(float volume) override
    {
        m_volume = qBound(0.0f, volume, 1.0f);
    }

    State state() const override { return m_state; }
    qint64 position() const override { return m_position; }
    qint64 duration() const override { return m_duration; }
    TrackMetadata metadata() const override { return m_metadata; }
    void setEqualizerSettings(const EqualizerSettings &settings) override
    {
        m_equalizerSettings = settings;
    }
    EqualizerSettings equalizerSettings() const override
    {
        return m_equalizerSettings;
    }
    QByteArray outputDeviceId() const override { return m_outputDeviceId; }
    void setOutputDeviceId(const QByteArray &id) override { m_outputDeviceId = id; }
    int outputBufferMs() const override { return m_outputBufferMs; }
    void setOutputBufferMs(int value) override { m_outputBufferMs = qBound(50, value, 1000); }
    void setMetadata(const TrackMetadata &metadata)
    {
        m_metadata = metadata;
        emit metadataChanged(metadata);
    }

    QUrl source() const { return m_source; }
    int playCount() const { return m_playCount; }
    float volume() const { return m_volume; }

    void finish() { emit endOfMedia(); }

private:
    QUrl m_source;
    State m_state = State::Stopped;
    qint64 m_position = 0;
    qint64 m_duration = 0;
    int m_playCount = 0;
    float m_volume = 1.0f;
    TrackMetadata m_metadata;
    EqualizerSettings m_equalizerSettings;
    QByteArray m_outputDeviceId;
    int m_outputBufferMs = 125;
};

class AudioEngineTest final : public QObject
{
    Q_OBJECT

private:
    static QString createFile(const QTemporaryDir &directory, const QString &name)
    {
        const QString path = directory.filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return QString();
        file.write("test audio placeholder");
        file.close();
        return path;
    }


    static QString createToneWave(const QTemporaryDir &directory,
                                  const QString &name,
                                  int durationMs)
    {
        const QString path = directory.filePath(name);
        constexpr int sampleRate = 44100;
        const int sampleCount = sampleRate * durationMs / 1000;
        const int dataBytes = sampleCount * 2;
        QByteArray wave(44 + dataBytes, '\0');
        auto writeU16 = [&wave](int offset, quint16 value) {
            qToLittleEndian(value, reinterpret_cast<uchar *>(wave.data() + offset));
        };
        auto writeU32 = [&wave](int offset, quint32 value) {
            qToLittleEndian(value, reinterpret_cast<uchar *>(wave.data() + offset));
        };

        wave.replace(0, 4, QByteArrayLiteral("RIFF"));
        writeU32(4, static_cast<quint32>(wave.size() - 8));
        wave.replace(8, 4, QByteArrayLiteral("WAVE"));
        wave.replace(12, 4, QByteArrayLiteral("fmt "));
        writeU32(16, 16);
        writeU16(20, 1);
        writeU16(22, 1);
        writeU32(24, sampleRate);
        writeU32(28, sampleRate * 2);
        writeU16(32, 2);
        writeU16(34, 16);
        wave.replace(36, 4, QByteArrayLiteral("data"));
        writeU32(40, dataBytes);

        for (int i = 0; i < sampleCount; ++i) {
            const double phase = 2.0 * 3.141592653589793 * 440.0 * i / sampleRate;
            const qint16 sample = static_cast<qint16>(std::sin(phase) * 12000.0);
            qToLittleEndian(static_cast<quint16>(sample),
                            reinterpret_cast<uchar *>(wave.data() + 44 + i * 2));
        }

        auto appendInfoTag = [](QByteArray &info, const char *tag, const QByteArray &value) {
            info.append(tag, 4);
            const quint32 valueSize = static_cast<quint32>(value.size() + 1);
            const int oldSize = info.size();
            info.resize(oldSize + 4);
            qToLittleEndian(valueSize, reinterpret_cast<uchar *>(info.data() + oldSize));
            info.append(value);
            info.append(char(0));
            if ((valueSize & 1U) != 0)
                info.append(char(0));
        };

        QByteArray info = QByteArrayLiteral("INFO");
        appendInfoTag(info, "INAM", QByteArrayLiteral("Test WAV Title"));
        appendInfoTag(info, "IART", QByteArrayLiteral("Linamp Test Artist"));
        appendInfoTag(info, "IPRD", QByteArrayLiteral("Test Album"));
        appendInfoTag(info, "IGNR", QByteArrayLiteral("Rock"));
        appendInfoTag(info, "ICRD", QByteArrayLiteral("2026"));

        QByteArray listChunk = QByteArrayLiteral("LIST");
        const quint32 listSize = static_cast<quint32>(info.size());
        const int listHeaderOffset = listChunk.size();
        listChunk.resize(listHeaderOffset + 4);
        qToLittleEndian(listSize,
                        reinterpret_cast<uchar *>(listChunk.data() + listHeaderOffset));
        listChunk.append(info);

        const QByteArray dataHeader = wave.mid(36, 8);
        const QByteArray audioData = wave.mid(44);
        wave = wave.left(36);
        wave.append(listChunk);
        wave.append(dataHeader);
        wave.append(audioData);
        writeU32(4, static_cast<quint32>(wave.size() - 8));

        auto appendInfoTag = [](QByteArray &info, const char *tag, const QByteArray &value) {
            info.append(tag, 4);
            const quint32 valueSize = static_cast<quint32>(value.size() + 1);
            const int oldSize = info.size();
            info.resize(oldSize + 4);
            qToLittleEndian(valueSize, reinterpret_cast<uchar *>(info.data() + oldSize));
            info.append(value);
            info.append(char(0));
            if ((valueSize & 1U) != 0)
                info.append(char(0));
        };

        QByteArray info = QByteArrayLiteral("INFO");
        appendInfoTag(info, "INAM", QByteArrayLiteral("Test WAV Title"));
        appendInfoTag(info, "IART", QByteArrayLiteral("Linamp Test Artist"));
        appendInfoTag(info, "IPRD", QByteArrayLiteral("Test Album"));
        appendInfoTag(info, "IGNR", QByteArrayLiteral("Rock"));
        appendInfoTag(info, "ICRD", QByteArrayLiteral("2026"));

        QByteArray listChunk = QByteArrayLiteral("LIST");
        const quint32 listSize = static_cast<quint32>(info.size());
        const int listHeaderOffset = listChunk.size();
        listChunk.resize(listHeaderOffset + 4);
        qToLittleEndian(listSize,
                        reinterpret_cast<uchar *>(listChunk.data() + listHeaderOffset));
        listChunk.append(info);

        const QByteArray dataHeader = wave.mid(36, 8);
        const QByteArray audioData = wave.mid(44);
        wave = wave.left(36);
        wave.append(listChunk);
        wave.append(dataHeader);
        wave.append(audioData);
        writeU32(4, static_cast<quint32>(wave.size() - 8));

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return QString();
        if (file.write(wave) != wave.size())
            return QString();
        return path;
    }

private slots:
    void addsExistingFilesOnlyOnce()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString first = createFile(directory, QStringLiteral("first.mp3"));
        const QString second = createFile(directory, QStringLiteral("second.flac"));
        QVERIFY(!first.isEmpty());
        QVERIFY(!second.isEmpty());

        AudioEngine engine(std::make_unique<FakePlaybackBackend>());
        engine.addFiles({first, first, directory.filePath(QStringLiteral("missing.mp3")), second});

        QCOMPARE(engine.trackCount(), 2);
        QCOMPARE(QFileInfo(engine.trackAt(0).toLocalFile()).fileName(),
                 QStringLiteral("first.mp3"));
        QCOMPARE(QFileInfo(engine.trackAt(1).toLocalFile()).fileName(),
                 QStringLiteral("second.flac"));
    }

    void updatesPlaylistNameFromEmbeddedMetadata()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = createFile(directory, QStringLiteral("untagged-file.mp3"));
        auto backend = std::make_unique<FakePlaybackBackend>();
        FakePlaybackBackend *backendView = backend.get();
        AudioEngine engine(std::move(backend));
        engine.addFiles({path});
        engine.play();

        TrackMetadata metadata;
        metadata.title = QStringLiteral("Embedded Track Title");
        metadata.artist = QStringLiteral("Linamp Test Artist");
        metadata.album = QStringLiteral("Test Album");
        metadata.genre = QStringLiteral("Rock");
        metadata.codec = QStringLiteral("PCM signed 16-bit little-endian");
        metadata.sampleRate = 44100;
        metadata.channelCount = 2;
        metadata.bitDepth = 16;
        metadata.bitRateKbps = 1411;
        backendView->setMetadata(metadata);

        QCOMPARE(engine.displayNameAt(0), QStringLiteral("Embedded Track Title"));
        QCOMPARE(engine.currentTitle(), QStringLiteral("Embedded Track Title"));
        QCOMPARE(engine.currentMetadata().artist, QStringLiteral("Linamp Test Artist"));
        QCOMPARE(engine.currentMetadata().album, QStringLiteral("Test Album"));
        QCOMPARE(engine.currentMetadata().genre, QStringLiteral("Rock"));
        QCOMPARE(engine.currentMetadata().sampleRate, 44100);
        QCOMPARE(engine.currentMetadata().channelCount, 2);
        QCOMPARE(engine.currentMetadata().bitDepth, 16);
        QCOMPARE(engine.currentMetadata().bitRateKbps, 1411);
    }

    void savesAndLoadsRelativeM3uPaths()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString first = createFile(directory, QStringLiteral("one.mp3"));
        const QString second = createFile(directory, QStringLiteral("two.ogg"));
        QVERIFY(!first.isEmpty());
        QVERIFY(!second.isEmpty());

        AudioEngine source(std::make_unique<FakePlaybackBackend>());
        source.addFiles({first, second});
        const QString playlistPath = directory.filePath(QStringLiteral("saved.m3u"));
        QVERIFY(source.savePlaylist(playlistPath));

        AudioEngine restored(std::make_unique<FakePlaybackBackend>());
        QVERIFY(restored.loadPlaylist(playlistPath));
        QCOMPARE(restored.trackCount(), 2);
        QCOMPARE(QFileInfo(restored.trackAt(0).toLocalFile()).fileName(),
                 QStringLiteral("one.mp3"));
        QCOMPARE(QFileInfo(restored.trackAt(1).toLocalFile()).fileName(),
                 QStringLiteral("two.ogg"));
    }

    void loadsHttpStreamEntriesFromM3u()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString playlistPath = directory.filePath(QStringLiteral("radio.m3u"));
        QFile playlist(playlistPath);
        QVERIFY(playlist.open(QIODevice::WriteOnly | QIODevice::Text));
        playlist.write("#EXTM3U\n#EXTINF:-1,Example Radio\nhttps://radio.example.test/live.mp3\n");
        playlist.close();

        AudioEngine engine(std::make_unique<FakePlaybackBackend>());
        QVERIFY(engine.loadPlaylist(playlistPath));
        QCOMPARE(engine.trackCount(), 1);
        QCOMPARE(engine.trackAt(0).scheme(), QStringLiteral("https"));
        QCOMPARE(engine.trackAt(0).host(), QStringLiteral("radio.example.test"));
        QCOMPARE(engine.displayNameAt(0), QStringLiteral("Example Radio"));
    }

    void movesTracksAndKeepsCurrentTrack()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString first = createFile(directory, QStringLiteral("first.mp3"));
        const QString second = createFile(directory, QStringLiteral("second.mp3"));
        const QString third = createFile(directory, QStringLiteral("third.mp3"));

        AudioEngine engine(std::make_unique<FakePlaybackBackend>());
        engine.addFiles({first, second, third});
        engine.playIndex(1);

        QVERIFY(engine.moveTrack(0, 2));
        QCOMPARE(engine.currentIndex(), 0);
        QCOMPARE(QFileInfo(engine.trackAt(0).toLocalFile()).fileName(),
                 QStringLiteral("second.mp3"));

        QVERIFY(engine.moveTrack(0, 2));
        QCOMPARE(engine.currentIndex(), 2);
        QCOMPARE(QFileInfo(engine.trackAt(2).toLocalFile()).fileName(),
                 QStringLiteral("second.mp3"));
        QVERIFY(!engine.moveTrack(-1, 0));
        QVERIFY(!engine.moveTrack(0, 3));
    }

    void navigatesAndSeeks()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString first = createFile(directory, QStringLiteral("first.mp3"));
        const QString second = createFile(directory, QStringLiteral("second.mp3"));
        auto backend = std::make_unique<FakePlaybackBackend>();
        FakePlaybackBackend *backendView = backend.get();
        AudioEngine engine(std::move(backend));
        engine.addFiles({first, second});

        engine.play();
        QCOMPARE(engine.currentIndex(), 0);
        QCOMPARE(backendView->source().toLocalFile(), QFileInfo(first).canonicalFilePath());
        QCOMPARE(backendView->state(), PlaybackBackend::State::Playing);

        engine.next();
        QCOMPARE(engine.currentIndex(), 1);
        engine.previous();
        QCOMPARE(engine.currentIndex(), 0);

        engine.seek(5000);
        engine.previous();
        QCOMPARE(engine.currentIndex(), 0);
        QCOMPARE(engine.position(), qint64(0));
    }

    void handlesRepeatModes()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString first = createFile(directory, QStringLiteral("first.mp3"));
        const QString second = createFile(directory, QStringLiteral("second.mp3"));
        auto backend = std::make_unique<FakePlaybackBackend>();
        FakePlaybackBackend *backendView = backend.get();
        AudioEngine engine(std::move(backend));
        engine.addFiles({first, second});

        engine.setRepeatMode(AudioEngine::RepeatMode::One);
        engine.play();
        backendView->finish();
        QCOMPARE(engine.currentIndex(), 0);
        QCOMPARE(backendView->playCount(), 2);

        engine.setRepeatMode(AudioEngine::RepeatMode::All);
        engine.playIndex(1);
        backendView->finish();
        QCOMPARE(engine.currentIndex(), 0);
    }

    void removesTracksWithoutLosingCurrentIndex()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString first = createFile(directory, QStringLiteral("first.mp3"));
        const QString second = createFile(directory, QStringLiteral("second.mp3"));
        const QString third = createFile(directory, QStringLiteral("third.mp3"));

        AudioEngine engine(std::make_unique<FakePlaybackBackend>());
        engine.addFiles({first, second, third});
        engine.playIndex(2);

        QVERIFY(engine.removeTrack(0));
        QCOMPARE(engine.currentIndex(), 1);
        QVERIFY(engine.removeTrack(1));
        QCOMPARE(engine.currentIndex(), -1);
        QCOMPARE(engine.trackCount(), 1);
        QVERIFY(!engine.removeTrack(8));
    }



    void pcmRingBufferTransfersAndRejectsStaleFrames()
    {
        PcmBufferDevice device;
        std::atomic_bool stopRequested{false};
        std::atomic_bool paused{false};
        std::atomic_uint64_t generation{7};

        const QByteArray source = QByteArray::fromHex(
            QByteArrayLiteral("00112233445566778899aabbccddeeff"));
        QVERIFY(device.writePcm(source, stopRequested, paused, generation, 7));
        QCOMPARE(device.bytesAvailable(), qint64(source.size()));
        QCOMPARE(device.read(source.size()), source);
        QCOMPARE(device.bytesAvailable(), qint64(0));

        generation.fetch_add(1, std::memory_order_relaxed);
        QVERIFY(!device.writePcm(source, stopRequested, paused, generation, 7));
        QCOMPARE(device.bytesAvailable(), qint64(0));
    }

    void decodesWavToPcmWithResampling()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("tone.wav"));

        constexpr int sampleRate = 44100;
        constexpr int sampleCount = sampleRate / 5;
        constexpr int dataBytes = sampleCount * 2;
        QByteArray wave(44 + dataBytes, '\0');
        auto writeU16 = [&wave](int offset, quint16 value) {
            qToLittleEndian(value, reinterpret_cast<uchar *>(wave.data() + offset));
        };
        auto writeU32 = [&wave](int offset, quint32 value) {
            qToLittleEndian(value, reinterpret_cast<uchar *>(wave.data() + offset));
        };

        wave.replace(0, 4, QByteArrayLiteral("RIFF"));
        writeU32(4, static_cast<quint32>(wave.size() - 8));
        wave.replace(8, 4, QByteArrayLiteral("WAVE"));
        wave.replace(12, 4, QByteArrayLiteral("fmt "));
        writeU32(16, 16);
        writeU16(20, 1);
        writeU16(22, 1);
        writeU32(24, sampleRate);
        writeU32(28, sampleRate * 2);
        writeU16(32, 2);
        writeU16(34, 16);
        wave.replace(36, 4, QByteArrayLiteral("data"));
        writeU32(40, dataBytes);

        for (int i = 0; i < sampleCount; ++i) {
            const double phase = 2.0 * 3.141592653589793 * 440.0 * i / sampleRate;
            const qint16 sample = static_cast<qint16>(std::sin(phase) * 12000.0);
            qToLittleEndian(static_cast<quint16>(sample),
                            reinterpret_cast<uchar *>(wave.data() + 44 + i * 2));
        }

        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(wave), qint64(wave.size()));
        file.close();

        FfmpegDecoder decoder;
        std::atomic_bool cancel{false};
        TrackMetadata metadata;
        QString error;
        qint64 duration = 0;
        QVERIFY2(decoder.open(QUrl::fromLocalFile(path), 48000, 2,
                              AV_SAMPLE_FMT_S16, &cancel,
                              &metadata, &duration, &error), qPrintable(error));
        QVERIFY(metadata.codec.contains(QStringLiteral("PCM"), Qt::CaseInsensitive));
        QCOMPARE(metadata.title, QStringLiteral("Test WAV Title"));
        QCOMPARE(metadata.artist, QStringLiteral("Linamp Test Artist"));
        QCOMPARE(metadata.album, QStringLiteral("Test Album"));
        QCOMPARE(metadata.genre, QStringLiteral("Rock"));
        QCOMPARE(metadata.date, QStringLiteral("2026"));
        QCOMPARE(metadata.sampleRate, 44100);
        QCOMPARE(metadata.channelCount, 1);
        QCOMPARE(metadata.bitDepth, 16);
        QVERIFY(metadata.bitRateKbps > 0);
        QVERIFY(duration >= 190);
        QVERIFY(duration <= 210);

        QByteArray pcm;
        qint64 timestamp = -1;
        const auto first = decoder.read(&pcm, &timestamp, &error);
        QVERIFY2(first == FfmpegDecoder::Result::Frame, qPrintable(error));
        QVERIFY(!pcm.isEmpty());
        QCOMPARE(pcm.size() % 4, 0);
        QVERIFY(timestamp >= 0);

        qint64 decodedBytes = pcm.size();
        for (;;) {
            const auto result = decoder.read(&pcm, &timestamp, &error);
            if (result == FfmpegDecoder::Result::End)
                break;
            QVERIFY2(result == FfmpegDecoder::Result::Frame, qPrintable(error));
            decodedBytes += pcm.size();
        }
        QVERIFY(decodedBytes >= 48000 * 2 * 2 * 19 / 100);

        QVERIFY2(decoder.seek(100, &error), qPrintable(error));
        const auto afterSeek = decoder.read(&pcm, &timestamp, &error);
        QVERIFY2(afterSeek == FfmpegDecoder::Result::Frame, qPrintable(error));
        QVERIFY(timestamp >= 95);
    }


    void playsWavThroughPlatformAudioOutput()
    {
        if (!qEnvironmentVariableIsSet("LINAMP_TEST_AUDIO"))
            QSKIP("Set LINAMP_TEST_AUDIO to enable the virtual-device integration test.");

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = createToneWave(directory, QStringLiteral("playback.wav"), 500);
        QVERIFY(!path.isEmpty());

        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        QVERIFY2(!device.isNull(), "CI virtual audio output device was not detected.");

        FfmpegPlaybackBackend backend;
        QSignalSpy endSpy(&backend, &PlaybackBackend::endOfMedia);
        QSignalSpy errorSpy(&backend, &PlaybackBackend::errorOccurred);

        EqualizerSettings equalizer;
        equalizer.enabled = true;
        equalizer.preampDb = -2.0f;
        equalizer.bandsDb[5] = 3.0f;
        backend.setEqualizerSettings(equalizer);
        QCOMPARE(backend.equalizerSettings(), equalizer);

        backend.setSource(QUrl::fromLocalFile(path));
        backend.play();

        QTRY_VERIFY_WITH_TIMEOUT(backend.position() > 0 || !errorSpy.isEmpty(), 3000);
        QVERIFY2(errorSpy.isEmpty(),
                 errorSpy.isEmpty() ? "" : qPrintable(errorSpy.constFirst().constFirst().toString()));

        backend.pause();
        QCOMPARE(backend.state(), PlaybackBackend::State::Paused);
        const qint64 pausedPosition = backend.position();
        QTest::qWait(100);
        QCOMPARE(backend.position(), pausedPosition);

        backend.seek(250);
        QCOMPARE(backend.position(), qint64(250));
        QCOMPARE(backend.state(), PlaybackBackend::State::Paused);
        backend.play();

        QTRY_VERIFY_WITH_TIMEOUT(endSpy.count() > 0 || !errorSpy.isEmpty(), 5000);
        QVERIFY2(errorSpy.isEmpty(),
                 errorSpy.isEmpty() ? "" : qPrintable(errorSpy.constFirst().constFirst().toString()));
        QCOMPARE(endSpy.count(), 1);
        QCOMPARE(backend.state(), PlaybackBackend::State::Stopped);
        QVERIFY(backend.position() >= 450);
    }


    void equalizerBypassLeavesPcmUnchanged()
    {
        PcmEqualizer equalizer;
        equalizer.configure(48000, 1, QAudioFormat::Int16);

        QByteArray pcm(4800 * 2, '\0');
        for (int i = 0; i < 4800; ++i) {
            const double phase = 2.0 * 3.141592653589793 * 1000.0 * i / 48000.0;
            const qint16 sample = static_cast<qint16>(std::sin(phase) * 7000.0);
            qToLittleEndian(static_cast<quint16>(sample),
                            reinterpret_cast<uchar *>(pcm.data() + i * 2));
        }

        const QByteArray original = pcm;
        equalizer.process(pcm);
        QCOMPARE(pcm, original);
    }

    void equalizerBoostsConfiguredBandAndClampsSettings()
    {
        PcmEqualizer equalizer;
        equalizer.configure(48000, 1, QAudioFormat::Int16);

        QByteArray pcm(4800 * 2, '\0');
        for (int i = 0; i < 4800; ++i) {
            const double phase = 2.0 * 3.141592653589793 * 1000.0 * i / 48000.0;
            const qint16 sample = static_cast<qint16>(std::sin(phase) * 7000.0);
            qToLittleEndian(static_cast<quint16>(sample),
                            reinterpret_cast<uchar *>(pcm.data() + i * 2));
        }

        auto rms = [](const QByteArray &data) {
            double sum = 0.0;
            const int sampleCount = data.size() / 2;
            for (int i = 0; i < sampleCount; ++i) {
                const qint16 sample = qFromLittleEndian<qint16>(
                    reinterpret_cast<const uchar *>(data.constData() + i * 2));
                const double normalized = static_cast<double>(sample) / 32768.0;
                sum += normalized * normalized;
            }
            return std::sqrt(sum / sampleCount);
        };

        const double inputRms = rms(pcm);
        EqualizerSettings settings;
        settings.enabled = true;
        settings.bandsDb[5] = 6.0f; // 1 kHz
        equalizer.setSettings(settings);
        equalizer.process(pcm);

        QVERIFY(rms(pcm) > inputRms * 1.7);

        settings.preampDb = 30.0f;
        settings.bandsDb[5] = -30.0f;
        equalizer.setSettings(settings);
        const EqualizerSettings clamped = equalizer.settings();
        QCOMPARE(clamped.preampDb, 12.0f);
        QCOMPARE(clamped.bandsDb[5], -12.0f);
    }


    void spectrumAnalyzerFindsOneKilohertzTone()
    {
        constexpr int SampleRate = 48000;
        constexpr int SampleCount = SpectrumAnalyzer::FftSize;
        QByteArray pcm(SampleCount * 2, '\0');

        for (int i = 0; i < SampleCount; ++i) {
            const double phase = 2.0 * 3.141592653589793 * 1000.0
                * static_cast<double>(i) / SampleRate;
            const qint16 sample = static_cast<qint16>(std::sin(phase) * 7000.0);
            qToLittleEndian(static_cast<quint16>(sample),
                            reinterpret_cast<uchar *>(pcm.data() + i * 2));
        }

        SpectrumAnalyzer analyzer;
        analyzer.configure(SampleRate, 1, QAudioFormat::Int16);
        QVector<float> levels;
        QVERIFY(analyzer.process(pcm, &levels));
        QCOMPARE(levels.size(), SpectrumAnalyzer::BandCount);

        const auto peak = std::max_element(levels.cbegin(), levels.cend());
        QVERIFY(peak != levels.cend());
        QVERIFY(*peak > 0.65f);
        const int peakBand = static_cast<int>(std::distance(levels.cbegin(), peak));
        QVERIFY(peakBand >= 15 && peakBand <= 20);
    }

    void forwardsOutputPreferences()
    {
        auto backend = std::make_unique<FakePlaybackBackend>();
        FakePlaybackBackend *backendView = backend.get();
        AudioEngine engine(std::move(backend));

        const QByteArray deviceId = QByteArrayLiteral("test-output-device");
        engine.setOutputDeviceId(deviceId);
        QCOMPARE(engine.outputDeviceId(), deviceId);

        engine.setOutputBufferMs(250);
        QCOMPARE(engine.outputBufferMs(), 250);
        engine.setOutputBufferMs(5000);
        QCOMPARE(engine.outputBufferMs(), 1000);
        engine.setOutputBufferMs(10);
        QCOMPARE(engine.outputBufferMs(), 50);
        QVERIFY(backendView != nullptr);
    }

    void clampsVolume()
    {
        auto backend = std::make_unique<FakePlaybackBackend>();
        FakePlaybackBackend *backendView = backend.get();
        AudioEngine engine(std::move(backend));

        engine.setVolume(1.5f);
        QCOMPARE(backendView->volume(), 1.0f);
        engine.setVolume(-0.5f);
        QCOMPARE(backendView->volume(), 0.0f);
    }
};

QTEST_GUILESS_MAIN(AudioEngineTest)

#include "audioengine_test.moc"
