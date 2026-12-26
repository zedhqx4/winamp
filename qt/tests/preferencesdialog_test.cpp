#include "audioengine.h"
#include "preferencesdialog.h"
#include "mainwindow.h"
#include "playbackbackend.h"

#include <QAction>
#include <QCheckBox>
#include <QFile>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QKeySequence>
#include <QTemporaryDir>
#include <QComboBox>
#include <QCoreApplication>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QListWidget>
#include <QSettings>
#include <QKeySequence>
#include <QPushButton>
#include <QSlider>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTest>

#include <memory>

class FakePreferencesBackend final : public PlaybackBackend
{
    Q_OBJECT

public:
    void setSource(const QUrl &) override {}
    void play() override { ++m_playCount; m_state = State::Playing; }
    void pause() override { m_state = State::Paused; }
    void stop() override { m_state = State::Stopped; }
    void seek(qint64 position) override { m_position = position; }
    void setVolume(float volume) override { m_volume = volume; }
    void setEqualizerSettings(const EqualizerSettings &settings) override
    {
        m_equalizer = settings;
    }
    EqualizerSettings equalizerSettings() const override { return m_equalizer; }
    QByteArray outputDeviceId() const override { return m_outputDevice; }
    void setOutputDeviceId(const QByteArray &id) override { m_outputDevice = id; }
    int outputBufferMs() const override { return m_bufferMs; }
    void setOutputBufferMs(int durationMs) override
    {
        m_bufferMs = qBound(50, durationMs, 1000);
    }
    State state() const override { return m_state; }
    qint64 position() const override { return m_position; }
    qint64 duration() const override { return -1; }
    TrackMetadata metadata() const override { return {}; }
    int playCount() const { return m_playCount; }

private:
    State m_state = State::Stopped;
    qint64 m_position = 0;
    float m_volume = 1.0f;
    int m_bufferMs = 125;
    QByteArray m_outputDevice;
    EqualizerSettings m_equalizer;
    int m_playCount = 0;
};

class PreferencesDialogTest final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("LinampTestSuite"));
        QCoreApplication::setApplicationName(QStringLiteral("LinampPreferences"));
    }

    void init()
    {
        QSettings().clear();
    }

    void createsAllPreferenceCategories()
    {
        AudioEngine engine(std::make_unique<FakePreferencesBackend>());
        PreferencesDialog dialog(&engine);

        auto *categories = dialog.findChild<QListWidget *>(
            QStringLiteral("preferencesCategories"));
        auto *pages = dialog.findChild<QStackedWidget *>(
            QStringLiteral("preferencesPages"));
        QVERIFY(categories);
        QVERIFY(pages);
        QCOMPARE(categories->count(), 7);
        QCOMPARE(pages->count(), 7);
        QVERIFY(dialog.findChild<QComboBox *>(QStringLiteral("audioOutputDevice")));
        QVERIFY(dialog.findChild<QSpinBox *>(QStringLiteral("audioBufferDuration")));
        QVERIFY(dialog.findChild<QListWidget *>(QStringLiteral("libraryFolders")));
    }

    void persistsAudioAndLibraryPreferences()
    {
        AudioEngine engine(std::make_unique<FakePreferencesBackend>());
        PreferencesDialog dialog(&engine);

        auto *buffer = dialog.findChild<QSpinBox *>(
            QStringLiteral("audioBufferDuration"));
        auto *startupVolume = dialog.findChild<QSlider *>(
            QStringLiteral("startupVolume"));
        auto *autoAddFolders = dialog.findChild<QCheckBox *>(
            QStringLiteral("autoAddLibraryFolders"));
        auto *autoPlayOnAdd = dialog.findChild<QCheckBox *>(
            QStringLiteral("autoPlayOnAdd"));
        QVERIFY(buffer);
        QVERIFY(startupVolume);
        QVERIFY(autoAddFolders);
        QVERIFY(autoPlayOnAdd);

        buffer->setValue(275);
        QVERIFY(QMetaObject::invokeMethod(buffer, "editingFinished",
                                          Qt::DirectConnection));
        QCOMPARE(engine.outputBufferMs(), 275);

        startupVolume->setValue(58);
        QCOMPARE(QSettings().value(QStringLiteral("playback/startupVolume")).toInt(), 58);

        autoAddFolders->setChecked(true);
        QVERIFY(QSettings().value(QStringLiteral("library/autoAddFolders")).toBool());

        autoPlayOnAdd->setChecked(true);
        QVERIFY(QSettings().value(QStringLiteral("playback/autoPlayOnAdd")).toBool());
    }

    void editsShortcutsAndRejectsDuplicates()
    {
        AudioEngine engine(std::make_unique<FakePreferencesBackend>());
        PreferencesDialog dialog(&engine);
        QSignalSpy changed(&dialog, &PreferencesDialog::keyboardShortcutsChanged);
        QVERIFY(changed.isValid());

        auto *play = dialog.findChild<QKeySequenceEdit *>(
            QStringLiteral("shortcut_playPause"));
        auto *stop = dialog.findChild<QKeySequenceEdit *>(
            QStringLiteral("shortcut_stop"));
        auto *status = dialog.findChild<QLabel *>(
            QStringLiteral("shortcutStatus"));
        QVERIFY(play);
        QVERIFY(stop);
        QVERIFY(status);

        play->setKeySequence(QKeySequence(QStringLiteral("Ctrl+Alt+P")));
        QCOMPARE(QSettings().value(QStringLiteral("shortcuts/playPause")).toString(),
                 QStringLiteral("Ctrl+Alt+P"));
        QVERIFY(changed.count() >= 1);

        auto *clearPlay = dialog.findChild<QPushButton *>(
            QStringLiteral("shortcutClear_playPause"));
        QVERIFY(clearPlay);
        clearPlay->click();
        QVERIFY(play->keySequence().isEmpty());
        QVERIFY(QSettings().value(QStringLiteral("shortcuts/playPause")).toString().isEmpty());

        play->setKeySequence(QKeySequence(QStringLiteral("Ctrl+Alt+P")));
        const QKeySequence originalStop = stop->keySequence();
        stop->setKeySequence(QKeySequence(QStringLiteral("Ctrl+P")));
        QCOMPARE(stop->keySequence(), originalStop);
        QVERIFY(status->text().contains(QStringLiteral("already assigned")));
    }

    void mainWindowBuildsFunctionalMenus()
    {
        MainWindow window(std::make_unique<FakePreferencesBackend>());

        for (const QString &name : {
                 QStringLiteral("menuFile"), QStringLiteral("menuEdit"),
                 QStringLiteral("menuPlayback"), QStringLiteral("menuView"),
                 QStringLiteral("menuHelp")}) {
            QVERIFY(window.findChild<QMenu *>(name));
        }

        auto *preferences = window.findChild<QAction *>(
            QStringLiteral("shortcutAction_preferences"));
        auto *equalizer = window.findChild<QAction *>(
            QStringLiteral("shortcutAction_equalizer"));
        auto *next = window.findChild<QAction *>(
            QStringLiteral("shortcutAction_next"));
        QVERIFY(preferences);
        QVERIFY(equalizer);
        QVERIFY(next);
        QCOMPARE(preferences->shortcut(), QKeySequence(QStringLiteral("Ctrl+P")));
        QCOMPARE(equalizer->shortcut(), QKeySequence(QStringLiteral("Ctrl+E")));
        QCOMPARE(next->shortcut(), QKeySequence(Qt::Key_N));

        auto *playlist = window.findChild<QListWidget *>();
        QVERIFY(playlist);
        QCOMPARE(playlist->contextMenuPolicy(), Qt::CustomContextMenu);
    }

    void autoPlayStartsFirstTrackOnlyWhenEnabled()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("first.mp3"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("placeholder"), qint64(11));
        file.close();

        QSettings().setValue(QStringLiteral("playback/autoPlayOnAdd"), true);
        auto backend = std::make_unique<FakePreferencesBackend>();
        FakePreferencesBackend *backendView = backend.get();
        MainWindow window(std::move(backend));

        window.openArguments({path});
        QCOMPARE(backendView->playCount(), 1);
    }

    void autoPlayDoesNotInterruptAnExistingPlaylist()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString firstPath = directory.filePath(QStringLiteral("first.mp3"));
        const QString secondPath = directory.filePath(QStringLiteral("second.mp3"));
        QFile first(firstPath);
        QFile second(secondPath);
        QVERIFY(first.open(QIODevice::WriteOnly));
        QVERIFY(second.open(QIODevice::WriteOnly));
        QCOMPARE(first.write("first"), qint64(5));
        QCOMPARE(second.write("second"), qint64(6));
        first.close();
        second.close();

        QSettings().setValue(QStringLiteral("playback/autoPlayOnAdd"), true);
        auto backend = std::make_unique<FakePreferencesBackend>();
        FakePreferencesBackend *backendView = backend.get();
        MainWindow window(std::move(backend));

        window.openArguments({firstPath});
        QCOMPARE(backendView->playCount(), 1);
        window.openArguments({secondPath});
        QCOMPARE(backendView->playCount(), 1);
    }

    void restoreDefaultsResetsPreferences()
    {
        AudioEngine engine(std::make_unique<FakePreferencesBackend>());
        PreferencesDialog dialog(&engine);
        auto *play = dialog.findChild<QKeySequenceEdit *>(
            QStringLiteral("shortcut_playPause"));
        auto *stop = dialog.findChild<QKeySequenceEdit *>(
            QStringLiteral("shortcut_stop"));
        auto *defaults = dialog.findChild<QPushButton *>(
            QStringLiteral("restoreDefaultsButton"));
        QVERIFY(play);
        QVERIFY(stop);
        QVERIFY(defaults);

        play->setKeySequence(QKeySequence(QStringLiteral("Ctrl+Alt+P")));
        stop->setKeySequence(QKeySequence(Qt::Key_Space));
        QCOMPARE(stop->keySequence(), QKeySequence(Qt::Key_Space));
        QSignalSpy volumeChanged(&dialog, &PreferencesDialog::volumeLevelChanged);
        QVERIFY(volumeChanged.isValid());
        defaults->click();
        QCOMPARE(play->keySequence(), QKeySequence(Qt::Key_Space));
        QCOMPARE(stop->keySequence(), QKeySequence(QStringLiteral("Ctrl+.")));
        QCOMPARE(QSettings().value(QStringLiteral("shortcuts/playPause")).toString(),
                 QStringLiteral("Space"));
        QCOMPARE(engine.outputBufferMs(), 125);
        QCOMPARE(QSettings().value(QStringLiteral("volume")).toInt(), 70);
        QCOMPARE(QSettings().value(QStringLiteral("shuffle")).toBool(), false);
        QCOMPARE(QSettings().value(QStringLiteral("repeat")).toInt(), 0);
        QCOMPARE(QSettings().value(QStringLiteral("playback/autoPlayOnAdd")).toBool(), false);
        QCOMPARE(volumeChanged.count(), 1);
    }
};

QTEST_MAIN(PreferencesDialogTest)
#include "preferencesdialog_test.moc"
