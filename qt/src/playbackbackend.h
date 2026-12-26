#pragma once

#include "pcmequalizer.h"
#include "trackmetadata.h"

#include <QByteArray>
#include <QVector>

#include <QObject>
#include <QUrl>

class PlaybackBackend : public QObject
{
    Q_OBJECT

public:
    enum class State {
        Stopped,
        Playing,
        Paused
    };
    Q_ENUM(State)

    explicit PlaybackBackend(QObject *parent = nullptr) : QObject(parent) {}
    ~PlaybackBackend() override = default;

    virtual void setSource(const QUrl &source) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void stop() = 0;
    virtual void seek(qint64 position) = 0;
    virtual void setVolume(float volume) = 0;
    virtual void setEqualizerSettings(const EqualizerSettings &settings) = 0;
    virtual EqualizerSettings equalizerSettings() const = 0;
    virtual QByteArray outputDeviceId() const = 0;
    virtual void setOutputDeviceId(const QByteArray &id) = 0;
    virtual int outputBufferMs() const = 0;
    virtual void setOutputBufferMs(int durationMs) = 0;

    virtual State state() const = 0;
    virtual qint64 position() const = 0;
    virtual qint64 duration() const = 0;
    virtual TrackMetadata metadata() const = 0;

signals:
    void positionChanged(qint64 position);
    void durationChanged(qint64 duration);
    void stateChanged(PlaybackBackend::State state);
    void metadataChanged(const TrackMetadata &metadata);
    void endOfMedia();
    void errorOccurred(const QString &message);
    void spectrumChanged(const QVector<float> &levels);
};
