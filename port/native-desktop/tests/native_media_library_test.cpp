#include "native_media_library.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

namespace {
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }

bool createFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write("fixture");
    file.close();
    return true;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    if (!root.isValid()) return fail("create temporary library root");
    const QString music = root.filePath(QStringLiteral("Music"));
    if (!createFile(music + QStringLiteral("/Artist A/Album One/01 - Alpha.wav"))
        || !createFile(music + QStringLiteral("/Artist A/Album One/02 - Beta.flac"))
        || !createFile(music + QStringLiteral("/Artist B/Album Two/Gamma.mp3"))
        || !createFile(music + QStringLiteral("/Artist B/Album Two/notes.txt")))
        return fail("create library fixture files");

    NativeMediaLibrary library;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    int scanned = -1;
    const auto reader = [](const QString &path, const QString &field) -> QString {
        const bool artistA = path.contains(QStringLiteral("Artist A"));
        if (field == QStringLiteral("artist")) return artistA ? QStringLiteral("Artist A") : QStringLiteral("Artist B");
        if (field == QStringLiteral("album")) return artistA ? QStringLiteral("Album One") : QStringLiteral("Album Two");
        if (field == QStringLiteral("title")) return QFileInfo(path).completeBaseName();
        if (field == QStringLiteral("genre")) return artistA ? QStringLiteral("Rock") : QStringLiteral("Jazz");
        if (field == QStringLiteral("track")) return path.contains(QStringLiteral("02 -")) ? QStringLiteral("2") : QStringLiteral("1");
        if (field == QStringLiteral("date")) return QStringLiteral("2024");
        if (field == QStringLiteral("duration")) return QStringLiteral("1000");
        return {};
    };
    library.startScan({music}, reader, [&](int count) {
        scanned = count;
        QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
    });
    timeout.start(10000);
    loop.exec();
    library.stop();

    if (scanned != 3 || library.trackCount() != 3)
        return fail("asynchronous recursive scan indexes supported files only");

    const auto all = library.tracks();
    if (all.size() != 3 || all.front().title.isEmpty() || all.front().lengthMs != 1000)
        return fail("library metadata and duration stored in index");

    const auto artistA = library.query({qMakePair(QStringLiteral("artist"), QStringLiteral("Artist A"))});
    if (artistA.size() != 2)
        return fail("case-insensitive artist filter returns two tracks");

    const auto albumOne = library.query({
        qMakePair(QStringLiteral("artist"), QStringLiteral("Artist A")),
        qMakePair(QStringLiteral("album"), QStringLiteral("Album One"))
    });
    if (albumOne.size() != 2 || albumOne[0].year != 2024)
        return fail("chained artist and album filters retain tags");

    std::puts("Native media library scan and query tests passed.");
    return 0;
}
