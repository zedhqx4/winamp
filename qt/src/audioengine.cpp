#include "audioengine.h"
#include "qtmultimediabackend.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSet>
#include <QTextStream>

#include <utility>

namespace {
const QStringList &audioNameFilters()
{
    static const QStringList filters{
        QStringLiteral("*.mp3"), QStringLiteral("*.flac"),
        QStringLiteral("*.ogg"), QStringLiteral("*.opus"),
        QStringLiteral("*.wav"), QStringLiteral("*.wave"),
        QStringLiteral("*.m4a"), QStringLiteral("*.aac"),
        QStringLiteral("*.wma"), QStringLiteral("*.aif"),
        QStringLiteral("*.aiff"), QStringLiteral("*.ape"),
        QStringLiteral("*.mp2"), QStringLiteral("*.mp4"),
        QStringLiteral("*.mka"), QStringLiteral("*.webm"),
        QStringLiteral("*.3gp"), QStringLiteral("*.amr")
    };
    return filters;
}
}

AudioEngine::AudioEngine(std::unique_ptr<PlaybackBackend> backend, QObject *parent)
    : QObject(parent),
      m_backend(std::move(backend))
{
    if (!m_backend)
        m_backend = std::make_unique<QtMultimediaBackend>();

    connect(m_backend.get(), &PlaybackBackend::positionChanged,
            this, &AudioEngine::positionChanged);
    connect(m_backend.get(), &PlaybackBackend::durationChanged,
            this, &AudioEngine::durationChanged);
    connect(m_backend.get(), &PlaybackBackend::stateChanged,
            this, &AudioEngine::playbackStateChanged);
    connect(m_backend.get(), &PlaybackBackend::endOfMedia,
            this, &AudioEngine::handleEndOfMedia);
    connect(m_backend.get(), &PlaybackBackend::metadataChanged, this,
            [this](const QString &) { emit metadataChanged(currentTitle()); });
    connect(m_backend.get(), &PlaybackBackend::errorOccurred,
            this, &AudioEngine::errorOccurred);
}

void AudioEngine::addFiles(const QStringList &paths)
{
    QSet<QString> known;
    for (const QUrl &url : std::as_const(m_playlist))
        known.insert(url.toLocalFile());

    bool changed = false;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile())
            continue;

        const QString absolutePath = info.canonicalFilePath().isEmpty()
            ? info.absoluteFilePath() : info.canonicalFilePath();
        if (known.contains(absolutePath))
            continue;

        known.insert(absolutePath);
        m_playlist.push_back(QUrl::fromLocalFile(absolutePath));
        changed = true;
    }

    if (changed)
        emit playlistChanged();
}

void AudioEngine::addFolder(const QString &path)
{
    QDirIterator it(path, audioNameFilters(), QDir::Files,
                    QDirIterator::Subdirectories);
    QStringList paths;
    while (it.hasNext())
        paths.push_back(it.next());
    addFiles(paths);
}

bool AudioEngine::loadPlaylist(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    const QDir playlistDirectory(QFileInfo(path).absolutePath());
    QStringList paths;
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;

        const QFileInfo entryInfo(line);
        paths.push_back(entryInfo.isAbsolute()
            ? entryInfo.absoluteFilePath()
            : playlistDirectory.absoluteFilePath(line));
    }

    clearPlaylist();
    addFiles(paths);
    return true;
}

bool AudioEngine::savePlaylist(const QString &path) const
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return false;

    const QDir playlistDirectory(QFileInfo(path).absolutePath());
    QTextStream stream(&file);
    stream << QStringLiteral("#EXTM3U\n");
    for (const QUrl &url : m_playlist) {
        if (url.isLocalFile())
            stream << playlistDirectory.relativeFilePath(url.toLocalFile()) << QLatin1Char('\n');
    }
    stream.flush();
    return stream.status() == QTextStream::Ok;
}

bool AudioEngine::removeTrack(int index)
{
    if (index < 0 || index >= m_playlist.size())
        return false;

    if (index == m_currentIndex) {
        m_backend->stop();
        m_backend->setSource(QUrl());
        m_currentIndex = -1;
        emit currentTrackChanged(-1, QUrl());
        emit metadataChanged(QString());
    } else if (index < m_currentIndex) {
        --m_currentIndex;
    }

    m_playlist.removeAt(index);
    emit playlistChanged();
    return true;
}

void AudioEngine::clearPlaylist()
{
    m_backend->stop();
    m_backend->setSource(QUrl());
    m_playlist.clear();
    m_currentIndex = -1;
    emit playlistChanged();
    emit currentTrackChanged(-1, QUrl());
    emit metadataChanged(QString());
}

int AudioEngine::trackCount() const
{
    return m_playlist.size();
}

int AudioEngine::currentIndex() const
{
    return m_currentIndex;
}

QUrl AudioEngine::trackAt(int index) const
{
    return index >= 0 && index < m_playlist.size() ? m_playlist.at(index) : QUrl();
}

QString AudioEngine::currentTitle() const
{
    const QString title = m_backend->metadataTitle();
    if (!title.isEmpty())
        return title;
    return m_currentIndex >= 0 ? titleForUrl(m_playlist.at(m_currentIndex)) : QString();
}

QString AudioEngine::titleForUrl(const QUrl &url) const
{
    return QFileInfo(url.toLocalFile()).completeBaseName();
}

void AudioEngine::play()
{
    if (m_playlist.isEmpty())
        return;

    if (m_currentIndex < 0)
        playIndex(0);
    else
        m_backend->play();
}

void AudioEngine::pause()
{
    m_backend->pause();
}

void AudioEngine::stop()
{
    m_backend->stop();
    m_backend->seek(0);
}

void AudioEngine::playIndex(int index)
{
    if (index < 0 || index >= m_playlist.size())
        return;

    m_currentIndex = index;
    m_backend->setSource(m_playlist.at(index));
    emit currentTrackChanged(m_currentIndex, m_playlist.at(index));
    emit metadataChanged(titleForUrl(m_playlist.at(index)));
    m_backend->play();
}

int AudioEngine::nextIndex() const
{
    if (m_playlist.isEmpty())
        return -1;

    if (m_shuffle && m_playlist.size() > 1) {
        int candidate = m_currentIndex;
        while (candidate == m_currentIndex)
            candidate = QRandomGenerator::global()->bounded(
                static_cast<int>(m_playlist.size()));
        return candidate;
    }

    const int candidate = m_currentIndex + 1;
    if (candidate < m_playlist.size())
        return candidate;
    return m_repeat == RepeatMode::All ? 0 : -1;
}

void AudioEngine::next()
{
    const int index = nextIndex();
    if (index >= 0)
        playIndex(index);
    else
        stop();
}

void AudioEngine::previous()
{
    if (m_playlist.isEmpty())
        return;

    if (m_backend->position() > 3000) {
        m_backend->seek(0);
        return;
    }

    int index = m_currentIndex - 1;
    if (index < 0)
        index = m_repeat == RepeatMode::All ? m_playlist.size() - 1 : 0;
    playIndex(index);
}

void AudioEngine::seek(qint64 position)
{
    m_backend->seek(position);
}

void AudioEngine::setVolume(float volume)
{
    m_backend->setVolume(volume);
}

bool AudioEngine::isPlaying() const
{
    return m_backend->state() == PlaybackBackend::State::Playing;
}

qint64 AudioEngine::position() const
{
    return m_backend->position();
}

qint64 AudioEngine::duration() const
{
    return m_backend->duration();
}

bool AudioEngine::shuffleEnabled() const
{
    return m_shuffle;
}

void AudioEngine::setShuffleEnabled(bool enabled)
{
    if (m_shuffle == enabled)
        return;
    m_shuffle = enabled;
    emit shuffleChanged(m_shuffle);
}

AudioEngine::RepeatMode AudioEngine::repeatMode() const
{
    return m_repeat;
}

void AudioEngine::setRepeatMode(RepeatMode mode)
{
    if (m_repeat == mode)
        return;
    m_repeat = mode;
    emit repeatModeChanged(m_repeat);
}

void AudioEngine::cycleRepeatMode()
{
    switch (m_repeat) {
    case RepeatMode::Off: setRepeatMode(RepeatMode::All); break;
    case RepeatMode::All: setRepeatMode(RepeatMode::One); break;
    case RepeatMode::One: setRepeatMode(RepeatMode::Off); break;
    }
}

void AudioEngine::handleEndOfMedia()
{
    if (m_repeat == RepeatMode::One && m_currentIndex >= 0) {
        m_backend->seek(0);
        m_backend->play();
        return;
    }

    const int index = nextIndex();
    if (index >= 0)
        playIndex(index);
}
