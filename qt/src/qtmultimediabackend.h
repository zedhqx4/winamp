#pragma once

#include "playbackbackend.h"

#include <QAudioOutput>
#include <QMediaPlayer>

class QtMultimediaBackend final : public PlaybackBackend
{
    Q_OBJECT

public:
    explicit QtMultimediaBackend(QObject *parent = nullptr);

    void setSource(const QUrl &source) override;
    void play() override;
    void pause() override;
    void stop() override;
    void seek(qint64 position) override;
    void setVolume(float volume) override;

    State state() const override;
    qint64 position() const override;
    qint64 duration() const override;
    QString metadataTitle() const override;

private:
    // Destruction is reverse declaration order: the player must die before its output.
    QAudioOutput m_audioOutput;
    QMediaPlayer m_player;
};
