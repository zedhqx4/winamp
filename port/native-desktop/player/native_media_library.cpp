#include "native_media_library.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QReadLocker>
#include <QWriteLocker>
#include <QDateTime>

#include <algorithm>
#include <utility>

NativeMediaLibrary::~NativeMediaLibrary()
{
    stop();
}

void NativeMediaLibrary::startScan(const QStringList &roots, MetadataReader metadataReader, Completion completion)
{
    stop();
    m_cancel.store(false, std::memory_order_release);
    m_scanning.store(true, std::memory_order_release);
    try {
        m_worker = std::thread(&NativeMediaLibrary::scanWorker, this, roots, std::move(metadataReader), std::move(completion));
    } catch (...) {
        m_scanning.store(false, std::memory_order_release);
        throw;
    }
}

void NativeMediaLibrary::stop()
{
    m_cancel.store(true, std::memory_order_release);
    if (m_worker.joinable())
        m_worker.join();
    m_scanning.store(false, std::memory_order_release);
}

int NativeMediaLibrary::trackCount() const
{
    QReadLocker locker(&m_lock);
    return static_cast<int>(m_tracks.size());
}

QList<NativeMediaLibrary::Track> NativeMediaLibrary::tracks() const
{
    QReadLocker locker(&m_lock);
    QList<Track> result;
    result.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const Track &track : m_tracks)
        result.append(track);
    return result;
}

QString NativeMediaLibrary::normaliseTag(const QString &value, const QString &fallback)
{
    const QString cleaned = value.trimmed();
    return cleaned.isEmpty() ? fallback : cleaned;
}

bool NativeMediaLibrary::isSupportedAudioFile(const QString &path)
{
    static const QStringList extensions = {
        QStringLiteral("wav"), QStringLiteral("wave"), QStringLiteral("aiff"),
        QStringLiteral("aif"), QStringLiteral("aifc"), QStringLiteral("au"),
        QStringLiteral("snd"), QStringLiteral("flac"), QStringLiteral("ogg"),
        QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("caf"),
        QStringLiteral("w64"), QStringLiteral("rf64"), QStringLiteral("voc"),
        QStringLiteral("svx"), QStringLiteral("ircam"), QStringLiteral("mat"),
        QStringLiteral("paf"), QStringLiteral("htk"), QStringLiteral("sds"),
        QStringLiteral("avr"), QStringLiteral("sd2"), QStringLiteral("xi"),
        QStringLiteral("mp3")
    };
    return extensions.contains(QFileInfo(path).suffix().toLower());
}

void NativeMediaLibrary::scanWorker(QStringList roots, MetadataReader metadataReader, Completion completion)
{
    std::vector<Track> discovered;
    QStringList canonicalRoots;
    for (const QString &root : roots) {
        const QFileInfo info(root);
        if (!info.exists() || !info.isDir())
            continue;
        const QString canonical = info.canonicalFilePath();
        const QString usable = canonical.isEmpty() ? info.absoluteFilePath() : canonical;
        if (!canonicalRoots.contains(usable))
            canonicalRoots.append(usable);
    }

    for (const QString &root : canonicalRoots) {
        if (m_cancel.load(std::memory_order_acquire))
            break;

        QDirIterator iterator(root, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            if (m_cancel.load(std::memory_order_acquire))
                break;

            const QString path = iterator.next();
            if (!isSupportedAudioFile(path))
                continue;

            Track track;
            track.path = QFileInfo(path).absoluteFilePath();
            track.indexedAtMs = QDateTime::currentMSecsSinceEpoch();
            const auto read = [&metadataReader, &path](const QString &field) {
                return metadataReader ? metadataReader(path, field) : QString();
            };
            track.title = normaliseTag(read(QStringLiteral("title")), QFileInfo(path).completeBaseName());
            track.artist = normaliseTag(read(QStringLiteral("artist")), QStringLiteral("Unknown Artist"));
            track.album = normaliseTag(read(QStringLiteral("album")), QStringLiteral("Unknown Album"));
            track.genre = normaliseTag(read(QStringLiteral("genre")), QStringLiteral("Unknown Genre"));

            bool ok = false;
            track.trackNumber = read(QStringLiteral("track")).section(QLatin1Char('/'), 0, 0).toInt(&ok);
            if (!ok)
                track.trackNumber = 0;
            track.year = read(QStringLiteral("date")).left(4).toInt(&ok);
            if (!ok)
                track.year = 0;
            track.lengthMs = read(QStringLiteral("duration")).toLongLong(&ok);
            if (!ok || track.lengthMs < 0)
                track.lengthMs = 0;

            discovered.push_back(std::move(track));
        }
    }

    const bool cancelled = m_cancel.load(std::memory_order_acquire);
    if (!cancelled) {
        std::sort(discovered.begin(), discovered.end(), [](const Track &a, const Track &b) {
            const int artistOrder = QString::compare(a.artist, b.artist, Qt::CaseInsensitive);
            if (artistOrder != 0) return artistOrder < 0;
            const int albumOrder = QString::compare(a.album, b.album, Qt::CaseInsensitive);
            if (albumOrder != 0) return albumOrder < 0;
            if (a.trackNumber != b.trackNumber) return a.trackNumber < b.trackNumber;
            return QString::compare(a.title, b.title, Qt::CaseInsensitive) < 0;
        });
        QWriteLocker locker(&m_lock);
        m_tracks = std::move(discovered);
    }

    const int count = trackCount();
    m_scanning.store(false, std::memory_order_release);
    if (completion)
        completion(count);
}

QList<NativeMediaLibrary::Track> NativeMediaLibrary::query(const QList<QPair<QString, QString>> &equals) const
{
    const QList<Track> all = tracks();
    QList<Track> result;
    for (const Track &track : all) {
        bool matches = true;
        for (const auto &selection : equals) {
            const QString field = selection.first.trimmed().toLower();
            const QString value = selection.second.trimmed();
            QString actual;
            if (field == QStringLiteral("artist") || field == QStringLiteral("albumartist")) actual = track.artist;
            else if (field == QStringLiteral("album")) actual = track.album;
            else if (field == QStringLiteral("title")) actual = track.title;
            else if (field == QStringLiteral("genre")) actual = track.genre;
            else if (field == QStringLiteral("year")) actual = track.year > 0 ? QString::number(track.year) : QString();
            else if (field == QStringLiteral("track")) actual = QString::number(track.trackNumber);
            else if (field == QStringLiteral("path")) actual = track.path;
            else continue;
            if (QString::compare(actual, value, Qt::CaseInsensitive) != 0) {
                matches = false;
                break;
            }
        }
        if (matches)
            result.append(track);
    }
    return result;
}
