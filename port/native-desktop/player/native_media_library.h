#pragma once

#include <QList>
#include <QPair>
#include <QReadWriteLock>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <thread>
#include <vector>

class NativeMediaLibrary final {
public:
    struct Track {
        QString path;
        QString title;
        QString artist;
        QString album;
        QString genre;
        int trackNumber = 0;
        int year = 0;
        qint64 lengthMs = 0;
        qint64 indexedAtMs = 0;
    };

    using MetadataReader = std::function<QString(const QString &, const QString &)>;
    using Completion = std::function<void(int)>;

    NativeMediaLibrary() = default;
    ~NativeMediaLibrary();
    NativeMediaLibrary(const NativeMediaLibrary &) = delete;
    NativeMediaLibrary &operator=(const NativeMediaLibrary &) = delete;

    void startScan(const QStringList &roots, MetadataReader metadataReader, Completion completion = {});
    void stop();
    bool isScanning() const { return m_scanning.load(std::memory_order_acquire); }
    int trackCount() const;

    QList<Track> tracks() const;
    QList<Track> query(const QList<QPair<QString, QString>> &equals) const;

private:
    static bool isSupportedAudioFile(const QString &path);
    static QString normaliseTag(const QString &value, const QString &fallback);
    void scanWorker(QStringList roots, MetadataReader metadataReader, Completion completion);

    mutable QReadWriteLock m_lock;
    std::vector<Track> m_tracks;
    std::thread m_worker;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_scanning{false};
};
