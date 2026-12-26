#include "qtmultimediabackend.h"

#include <QMediaMetaData>

QtMultimediaBackend::QtMultimediaBackend(QObject *parent)
    : PlaybackBackend(parent)
{
    m_player.setAudioOutput(&m_audioOutput);

    connect(&m_player, &QMediaPlayer::positionChanged,
            this, &PlaybackBackend::positionChanged);
    connect(&m_player, &QMediaPlayer::durationChanged,
            this, &PlaybackBackend::durationChanged);
    connect(&m_player, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState playbackState) {
                State translated = State::Stopped;
                if (playbackState == QMediaPlayer::PlayingState)
                    translated = State::Playing;
                else if (playbackState == QMediaPlayer::PausedState)
                    translated = State::Paused;
                emit stateChanged(translated);
            });
    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus status) {
                if (status == QMediaPlayer::EndOfMedia)
                    emit endOfMedia();
            });
    connect(&m_player, &QMediaPlayer::metaDataChanged, this,
            [this] { emit metadataChanged(metadataTitle()); });
    connect(&m_player, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &message) {
                emit errorOccurred(message);
            });
}

void QtMultimediaBackend::setSource(const QUrl &source)
{
    m_player.setSource(source);
}

void QtMultimediaBackend::play()
{
    m_player.play();
}

void QtMultimediaBackend::pause()
{
    m_player.pause();
}

void QtMultimediaBackend::stop()
{
    m_player.stop();
}

void QtMultimediaBackend::seek(qint64 position)
{
    m_player.setPosition(position);
}

void QtMultimediaBackend::setVolume(float volume)
{
    m_audioOutput.setVolume(qBound(0.0f, volume, 1.0f));
}

PlaybackBackend::State QtMultimediaBackend::state() const
{
    switch (m_player.playbackState()) {
    case QMediaPlayer::PlayingState:
        return State::Playing;
    case QMediaPlayer::PausedState:
        return State::Paused;
    case QMediaPlayer::StoppedState:
    default:
        return State::Stopped;
    }
}

qint64 QtMultimediaBackend::position() const
{
    return m_player.position();
}

qint64 QtMultimediaBackend::duration() const
{
    return m_player.duration();
}

QString QtMultimediaBackend::metadataTitle() const
{
    return m_player.metaData().stringValue(QMediaMetaData::Title);
}
