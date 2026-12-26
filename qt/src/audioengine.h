#pragma once

#include "playbackbackend.h"

#include <QList>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <memory>

class AudioEngine final : public QObject
{
    Q_OBJECT

public:
    enum class RepeatMode {
        Off,
        All,
        One
    };
    Q_ENUM(RepeatMode)

    explicit AudioEngine(std::unique_ptr<PlaybackBackend> backend = {},
                         QObject *parent = nullptr);

    void addFiles(const QStringList &paths);
    void addUrls(const QList<QUrl> &urls, const QStringList &displayNames = {});
    void addFolder(const QString &path);
    bool loadPlaylist(const QString &path);
    bool savePlaylist(const QString &path) const;
    bool removeTrack(int index);
    bool moveTrack(int from, int to);
    void clearPlaylist();

    int trackCount() const;
    int currentIndex() const;
    QUrl trackAt(int index) const;
    QString displayNameAt(int index) const;
    QString currentTitle() const;
    TrackMetadata currentMetadata() const;

    void play();
    void pause();
    void stop();
    void playIndex(int index);
    void next();
    void previous();
    void seek(qint64 position);
    void setVolume(float volume);
    void setEqualizerSettings(const EqualizerSettings &settings);
    EqualizerSettings equalizerSettings() const;
    QByteArray outputDeviceId() const;
    void setOutputDeviceId(const QByteArray &id);
    int outputBufferMs() const;
    void setOutputBufferMs(int durationMs);

    bool isPlaying() const;
    qint64 position() const;
    qint64 duration() const;

    bool shuffleEnabled() const;
    void setShuffleEnabled(bool enabled);
    RepeatMode repeatMode() const;
    void setRepeatMode(RepeatMode mode);
    void cycleRepeatMode();

signals:
    void playlistChanged();
    void currentTrackChanged(int index, const QUrl &url);
    void positionChanged(qint64 position);
    void durationChanged(qint64 duration);
    void playbackStateChanged(PlaybackBackend::State state);
    void metadataChanged(const TrackMetadata &metadata);
    void errorOccurred(const QString &message);
    void repeatModeChanged(AudioEngine::RepeatMode mode);
    void shuffleChanged(bool enabled);
    void equalizerChanged();
    void spectrumChanged(const QVector<float> &levels);

private:
    void handleEndOfMedia();
    int nextIndex() const;
    QString titleForUrl(const QUrl &url) const;

    std::unique_ptr<PlaybackBackend> m_backend;
    QVector<QUrl> m_playlist;
    QStringList m_displayNames;
    int m_currentIndex = -1;
    bool m_shuffle = false;
    RepeatMode m_repeat = RepeatMode::Off;
};
