#include "audioengine.h"
#include "ffmpegplaybackbackend.h"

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

bool isHttpUrl(const QUrl &url)
{
    return url.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0
        || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0;
}
}

AudioEngine::AudioEngine(std::unique_ptr<PlaybackBackend> backend, QObject *parent)
    : QObject(parent),
      m_backend(std::move(backend))
{
    if (!m_backend)
        m_backend = std::make_unique<FfmpegPlaybackBackend>();

    connect(m_backend.get(), &PlaybackBackend::positionChanged,
            this, &AudioEngine::positionChanged);
    connect(m_backend.get(), &PlaybackBackend::durationChanged,
            this, &AudioEngine::durationChanged);
    connect(m_backend.get(), &PlaybackBackend::stateChanged,
            this, &AudioEngine::playbackStateChanged);
    connect(m_backend.get(), &PlaybackBackend::endOfMedia,
            this, &AudioEngine::handleEndOfMedia);
    connect(m_backend.get(), &PlaybackBackend::metadataChanged, this,
            [this](const TrackMetadata &incoming) {
                TrackMetadata metadata = incoming;
                if (m_currentIndex >= 0 && !metadata.title.isEmpty())
                    m_displayNames[m_currentIndex] = metadata.title;
                if (metadata.title.isEmpty())
                    metadata.title = displayNameAt(m_currentIndex);
                emit metadataChanged(metadata);
            });
    connect(m_backend.get(), &PlaybackBackend::errorOccurred,
            this, &AudioEngine::errorOccurred);
    connect(m_backend.get(), &PlaybackBackend::spectrumChanged,
            this, &AudioEngine::spectrumChanged);
}

void AudioEngine::addFiles(const QStringList &paths)
{
    QList<QUrl> urls;
    urls.reserve(paths.size());
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile())
            continue;
        const QString absolutePath = info.canonicalFilePath().isEmpty()
            ? info.absoluteFilePath() : info.canonicalFilePath();
        urls.push_back(QUrl::fromLocalFile(absolutePath));
    }
    addUrls(urls);
}

void AudioEngine::addUrls(const QList<QUrl> &urls, const QStringList &displayNames)
{
    QSet<QString> known;
    for (const QUrl &url : std::as_const(m_playlist))
        known.insert(url.toString(QUrl::FullyEncoded));

    bool changed = false;
    for (qsizetype i = 0; i < urls.size(); ++i) {
        QUrl url = urls.at(i);
        if (url.isLocalFile()) {
            const QFileInfo info(url.toLocalFile());
            if (!info.exists() || !info.isFile())
                continue;
            const QString absolutePath = info.canonicalFilePath().isEmpty()
                ? info.absoluteFilePath() : info.canonicalFilePath();
            url = QUrl::fromLocalFile(absolutePath);
        } else if (!isHttpUrl(url) || url.host().isEmpty()) {
            continue;
        }

        const QString key = url.toString(QUrl::FullyEncoded);
        if (known.contains(key))
            continue;

        known.insert(key);
        m_playlist.push_back(url);
        const QString suppliedName = i < displayNames.size()
            ? displayNames.at(i).trimmed() : QString();
        m_displayNames.push_back(suppliedName.isEmpty()
            ? titleForUrl(url) : suppliedName);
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
    QList<QUrl> urls;
    QStringList names;
    QString pendingName;
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.isEmpty())
            continue;

        if (line.startsWith(QStringLiteral("#EXTINF:"), Qt::CaseInsensitive)) {
            const qsizetype comma = line.indexOf(QLatin1Char(','));
            pendingName = comma >= 0 ? line.mid(comma + 1).trimmed() : QString();
            continue;
        }
        if (line.startsWith(QLatin1Char('#')))
            continue;

        const QUrl candidate(line);
        if (candidate.isLocalFile() || isHttpUrl(candidate)) {
            urls.push_back(candidate);
        } else {
            const QFileInfo entryInfo(line);
            const QString resolvedPath = entryInfo.isAbsolute()
                ? entryInfo.absoluteFilePath()
                : playlistDirectory.absoluteFilePath(line);
            urls.push_back(QUrl::fromLocalFile(resolvedPath));
        }
        names.push_back(pendingName);
        pendingName.clear();
    }

    clearPlaylist();
    addUrls(urls, names);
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
    for (qsizetype i = 0; i < m_playlist.size(); ++i) {
        stream << QStringLiteral("#EXTINF:-1,") << m_displayNames.at(i)
               << QLatin1Char('\n');
        const QUrl &url = m_playlist.at(i);
        if (url.isLocalFile())
            stream << playlistDirectory.relativeFilePath(url.toLocalFile()) << QLatin1Char('\n');
        else
            stream << url.toString(QUrl::FullyEncoded) << QLatin1Char('\n');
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
        emit metadataChanged(TrackMetadata{});
    } else if (index < m_currentIndex) {
        --m_currentIndex;
    }

    m_playlist.removeAt(index);
    m_displayNames.removeAt(index);
    emit playlistChanged();
    return true;
}

bool AudioEngine::moveTrack(int from, int to)
{
    if (from < 0 || from >= m_playlist.size()
        || to < 0 || to >= m_playlist.size())
        return false;
    if (from == to)
        return true;

    const QUrl url = m_playlist.takeAt(from);
    const QString name = m_displayNames.takeAt(from);
    m_playlist.insert(to, url);
    m_displayNames.insert(to, name);

    if (m_currentIndex == from)
        m_currentIndex = to;
    else if (from < m_currentIndex && to >= m_currentIndex)
        --m_currentIndex;
    else if (from > m_currentIndex && to <= m_currentIndex)
        ++m_currentIndex;

    emit playlistChanged();
    return true;
}

void AudioEngine::clearPlaylist()
{
    m_backend->stop();
    m_backend->setSource(QUrl());
    m_playlist.clear();
    m_displayNames.clear();
    m_currentIndex = -1;
    emit playlistChanged();
    emit currentTrackChanged(-1, QUrl());
    emit metadataChanged(TrackMetadata{});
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

QString AudioEngine::displayNameAt(int index) const
{
    return index >= 0 && index < m_displayNames.size()
        ? m_displayNames.at(index) : QString();
}

QString AudioEngine::currentTitle() const
{
    return currentMetadata().title;
}

TrackMetadata AudioEngine::currentMetadata() const
{
    TrackMetadata metadata = m_backend->metadata();
    if (metadata.title.isEmpty())
        metadata.title = displayNameAt(m_currentIndex);
    return metadata;
}

QString AudioEngine::titleForUrl(const QUrl &url) const
{
    if (url.isLocalFile())
        return QFileInfo(url.toLocalFile()).completeBaseName();
    const QString fileName = url.fileName();
    return fileName.isEmpty() ? url.host() : fileName;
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
    emit metadataChanged(currentMetadata());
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

void AudioEngine::setEqualizerSettings(const EqualizerSettings &settings)
{
    m_backend->setEqualizerSettings(settings);
    emit equalizerChanged();
}

EqualizerSettings AudioEngine::equalizerSettings() const
{
    return m_backend->equalizerSettings();
}

QByteArray AudioEngine::outputDeviceId() const
{
    return m_backend->outputDeviceId();
}

void AudioEngine::setOutputDeviceId(const QByteArray &id)
{
    m_backend->setOutputDeviceId(id);
}

int AudioEngine::outputBufferMs() const
{
    return m_backend->outputBufferMs();
}

void AudioEngine::setOutputBufferMs(int durationMs)
{
    m_backend->setOutputBufferMs(durationMs);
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
