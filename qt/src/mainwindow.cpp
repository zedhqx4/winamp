#include "mainwindow.h"
#include "equalizerdialog.h"
#include "preferencesdialog.h"
#include "spectrumwidget.h"

#include <QAction>
#include <QActionGroup>
#include <QAbstractItemView>
#include <QCloseEvent>
#include <QKeySequence>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLineEdit>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardPaths>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

#include <utility>

MainWindow::MainWindow(std::unique_ptr<PlaybackBackend> backend, QWidget *parent)
    : QMainWindow(parent),
      m_engine(std::move(backend))
{
    setWindowTitle(QStringLiteral("Linamp"));
    resize(760, 520);
    setAcceptDrops(true);
    buildUi();
    buildMenus();

    connect(&m_engine, &AudioEngine::playlistChanged,
            this, &MainWindow::refreshPlaylist);
    connect(&m_engine, &AudioEngine::currentTrackChanged,
            this, &MainWindow::updateCurrentTrack);
    connect(&m_engine, &AudioEngine::positionChanged,
            this, &MainWindow::updatePosition);
    connect(&m_engine, &AudioEngine::durationChanged,
            this, &MainWindow::updateDuration);
    connect(&m_engine, &AudioEngine::playbackStateChanged,
            this, &MainWindow::updatePlaybackState);
    connect(&m_engine, &AudioEngine::metadataChanged,
            this, &MainWindow::updateTrackMetadata);
    connect(&m_engine, &AudioEngine::errorOccurred, this,
            [this](const QString &message) {
                statusBar()->showMessage(message, 7000);
            });
    connect(&m_engine, &AudioEngine::repeatModeChanged,
            this, &MainWindow::updateRepeatButton);
    connect(&m_engine, &AudioEngine::shuffleChanged, this, [this](bool enabled) {
        m_shuffleButton->setText(enabled ? QStringLiteral("Shuffle: On")
                                         : QStringLiteral("Shuffle: Off"));
    });
    connect(&m_engine, &AudioEngine::spectrumChanged,
            m_spectrumWidget, &SpectrumWidget::setLevels);

    restoreSession();
    statusBar()->showMessage(QStringLiteral("Ready — drop audio files or choose File → Add files"));
}

void MainWindow::openArguments(const QStringList &arguments)
{
    const int previousTrackCount = m_engine.trackCount();
    QStringList files;
    QList<QUrl> urls;

    for (const QString &argument : arguments) {
        const QUrl candidate(argument);
        const QString scheme = candidate.scheme();
        if (scheme.compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0
            || scheme.compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0) {
            urls.push_back(candidate);
            continue;
        }

        const QString localPath = candidate.isLocalFile()
            ? candidate.toLocalFile() : argument;
        const QFileInfo info(localPath);
        if (info.exists() && info.isDir()) {
            m_engine.addFolder(info.absoluteFilePath());
        } else if (info.exists() && info.isFile()) {
            files.push_back(info.absoluteFilePath());
        } else {
            statusBar()->showMessage(
                QStringLiteral("Cannot open source: %1").arg(argument), 7000);
        }
    }

    m_engine.addFiles(files);
    m_engine.addUrls(urls);
    maybeAutoPlayNewTracks(previousTrackCount);
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);

    m_trackLabel = new QLabel(QStringLiteral("Nothing playing"), central);
    m_trackLabel->setObjectName(QStringLiteral("trackTitle"));
    QFont titleFont = m_trackLabel->font();
    titleFont.setPointSize(titleFont.pointSize() + 3);
    titleFont.setBold(true);
    m_trackLabel->setFont(titleFont);
    layout->addWidget(m_trackLabel);

    m_trackDetailsLabel = new QLabel(QString(), central);
    m_trackDetailsLabel->setObjectName(QStringLiteral("trackDetails"));
    m_trackDetailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_trackDetailsLabel);

    m_spectrumWidget = new SpectrumWidget(central);
    m_spectrumWidget->setMinimumHeight(88);
    m_spectrumWidget->hide();
    layout->addWidget(m_spectrumWidget);

    m_searchEdit = new QLineEdit(central);
    m_searchEdit->setPlaceholderText(QStringLiteral("Filter playlist…"));
    layout->addWidget(m_searchEdit);
    connect(m_searchEdit, &QLineEdit::textChanged, this,
            [this](const QString &query) { filterPlaylist(query); });

    m_playlist = new QListWidget(central);
    m_playlist->setSelectionMode(QAbstractItemView::SingleSelection);
    m_playlist->setAlternatingRowColors(true);
    m_playlist->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_playlist, &QListWidget::customContextMenuRequested,
            this, &MainWindow::showPlaylistContextMenu);
    layout->addWidget(m_playlist, 1);

    auto *playlistControls = new QHBoxLayout;
    auto *moveUpButton = new QPushButton(QStringLiteral("Move up"), central);
    auto *moveDownButton = new QPushButton(QStringLiteral("Move down"), central);
    auto *removeButton = new QPushButton(QStringLiteral("Remove"), central);
    playlistControls->addWidget(moveUpButton);
    playlistControls->addWidget(moveDownButton);
    playlistControls->addWidget(removeButton);
    playlistControls->addStretch();
    layout->addLayout(playlistControls);
    connect(moveUpButton, &QPushButton::clicked, this,
            [this] { moveSelectedTrack(-1); });
    connect(moveDownButton, &QPushButton::clicked, this,
            [this] { moveSelectedTrack(1); });
    connect(removeButton, &QPushButton::clicked,
            this, &MainWindow::removeSelectedTrack);

    connect(m_playlist, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *item) {
                m_engine.playIndex(m_playlist->row(item));
            });

    auto *seekLayout = new QHBoxLayout;
    m_timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), central);
    m_positionSlider = new QSlider(Qt::Horizontal, central);
    m_positionSlider->setRange(0, 0);
    seekLayout->addWidget(m_timeLabel);
    seekLayout->addWidget(m_positionSlider, 1);
    layout->addLayout(seekLayout);

    connect(m_positionSlider, &QSlider::sliderPressed, this,
            [this] { m_seeking = true; });
    connect(m_positionSlider, &QSlider::sliderReleased, this, [this] {
        m_seeking = false;
        m_engine.seek(m_positionSlider->value());
    });
    connect(m_positionSlider, &QSlider::sliderMoved, this,
            [this](int value) {
                m_timeLabel->setText(formatTime(value) + QStringLiteral(" / ")
                                      + formatTime(m_engine.duration()));
            });

    auto *controls = new QHBoxLayout;
    auto *previousButton = new QPushButton(QStringLiteral("Previous"), central);
    m_playButton = new QPushButton(QStringLiteral("Play"), central);
    auto *stopButton = new QPushButton(QStringLiteral("Stop"), central);
    auto *nextButton = new QPushButton(QStringLiteral("Next"), central);
    m_shuffleButton = new QPushButton(QStringLiteral("Shuffle: Off"), central);
    m_repeatButton = new QPushButton(QStringLiteral("Repeat: Off"), central);
    controls->addWidget(previousButton);
    controls->addWidget(m_playButton);
    controls->addWidget(stopButton);
    controls->addWidget(nextButton);
    controls->addWidget(m_shuffleButton);
    controls->addWidget(m_repeatButton);
    layout->addLayout(controls);

    connect(previousButton, &QPushButton::clicked, &m_engine, &AudioEngine::previous);
    connect(m_playButton, &QPushButton::clicked, this, [this] {
        if (m_engine.isPlaying())
            m_engine.pause();
        else
            m_engine.play();
    });
    connect(stopButton, &QPushButton::clicked, &m_engine, &AudioEngine::stop);
    connect(nextButton, &QPushButton::clicked, &m_engine, &AudioEngine::next);
    connect(m_shuffleButton, &QPushButton::clicked, this, [this] {
        m_engine.setShuffleEnabled(!m_engine.shuffleEnabled());
        m_shuffleButton->setText(m_engine.shuffleEnabled()
            ? QStringLiteral("Shuffle: On") : QStringLiteral("Shuffle: Off"));
    });
    connect(m_repeatButton, &QPushButton::clicked,
            &m_engine, &AudioEngine::cycleRepeatMode);

    auto *volumeLayout = new QHBoxLayout;
    auto *volumeLabel = new QLabel(QStringLiteral("Volume"), central);
    m_volumeSlider = new QSlider(Qt::Horizontal, central);
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(70);
    m_volumeSlider->setMaximumWidth(220);
    volumeLayout->addStretch();
    volumeLayout->addWidget(volumeLabel);
    volumeLayout->addWidget(m_volumeSlider);
    layout->addLayout(volumeLayout);
    connect(m_volumeSlider, &QSlider::valueChanged, this,
            [this](int value) { m_engine.setVolume(value / 100.0f); });
    m_engine.setVolume(0.70f);

    setCentralWidget(central);

    auto *moveUp = new QAction(this);
    connect(moveUp, &QAction::triggered, this,
            [this] { moveSelectedTrack(-1); });
    registerShortcut(QStringLiteral("moveUp"), moveUp, QKeySequence(QStringLiteral("Alt+Up")));
    addAction(moveUp);

    auto *moveDown = new QAction(this);
    connect(moveDown, &QAction::triggered, this,
            [this] { moveSelectedTrack(1); });
    registerShortcut(QStringLiteral("moveDown"), moveDown, QKeySequence(QStringLiteral("Alt+Down")));
    addAction(moveDown);

    auto *find = new QAction(this);
    connect(find, &QAction::triggered, this,
            [this] { m_searchEdit->setFocus(); });
    registerShortcut(QStringLiteral("focusFilter"), find, QKeySequence::Find);
    addAction(find);
}

void MainWindow::buildMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    fileMenu->setObjectName(QStringLiteral("menuFile"));
    QAction *addFilesAction = fileMenu->addAction(QStringLiteral("Add &files…"));
    registerShortcut(QStringLiteral("addFiles"), addFilesAction, QKeySequence::Open);
    QAction *addFolderAction = fileMenu->addAction(QStringLiteral("Add f&older…"));
    QAction *openLocationAction = fileMenu->addAction(QStringLiteral("Open &URL…"));
    registerShortcut(QStringLiteral("openUrl"), openLocationAction, QKeySequence(QStringLiteral("Ctrl+U")));
    fileMenu->addSeparator();
    QAction *openPlaylistAction = fileMenu->addAction(QStringLiteral("&Open playlist…"));
    registerShortcut(QStringLiteral("openPlaylist"), openPlaylistAction, QKeySequence(QStringLiteral("Ctrl+Shift+O")));
    QAction *savePlaylistAction = fileMenu->addAction(QStringLiteral("&Save playlist as…"));
    registerShortcut(QStringLiteral("savePlaylist"), savePlaylistAction, QKeySequence(QStringLiteral("Ctrl+S")));
    fileMenu->addSeparator();
    QAction *removeAction = fileMenu->addAction(QStringLiteral("&Remove selected track"));
    registerShortcut(QStringLiteral("removeTrack"), removeAction, QKeySequence::Delete);
    QAction *clearAction = fileMenu->addAction(QStringLiteral("&Clear playlist"));
    fileMenu->addSeparator();
    QAction *quitAction = fileMenu->addAction(QStringLiteral("&Quit"));
    registerShortcut(QStringLiteral("quit"), quitAction, QKeySequence::Quit);

    connect(addFilesAction, &QAction::triggered, this, &MainWindow::addFiles);
    connect(addFolderAction, &QAction::triggered, this, &MainWindow::addFolder);
    connect(openLocationAction, &QAction::triggered, this, &MainWindow::openLocation);
    connect(openPlaylistAction, &QAction::triggered, this, &MainWindow::openPlaylist);
    connect(savePlaylistAction, &QAction::triggered, this, &MainWindow::savePlaylist);
    connect(removeAction, &QAction::triggered, this, &MainWindow::removeSelectedTrack);
    connect(clearAction, &QAction::triggered, &m_engine, &AudioEngine::clearPlaylist);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    QMenu *editMenu = menuBar()->addMenu(QStringLiteral("&Edit"));
    editMenu->setObjectName(QStringLiteral("menuEdit"));
    QAction *preferencesAction = editMenu->addAction(QStringLiteral("&Preferences…"));
    registerShortcut(QStringLiteral("preferences"), preferencesAction, QKeySequence(QStringLiteral("Ctrl+P")));
    connect(preferencesAction, &QAction::triggered, this, &MainWindow::openPreferences);

    QMenu *playbackMenu = menuBar()->addMenu(QStringLiteral("&Playback"));
    playbackMenu->setObjectName(QStringLiteral("menuPlayback"));
    QAction *playAction = playbackMenu->addAction(QStringLiteral("Play / Pause"));
    registerShortcut(QStringLiteral("playPause"), playAction, QKeySequence(Qt::Key_Space));
    QAction *stopAction = playbackMenu->addAction(QStringLiteral("Stop"));
    registerShortcut(QStringLiteral("stop"), stopAction, QKeySequence(QStringLiteral("Ctrl+.")));
    QAction *previousAction = playbackMenu->addAction(QStringLiteral("Previous track"));
    registerShortcut(QStringLiteral("previous"), previousAction, QKeySequence(Qt::Key_P));
    QAction *nextAction = playbackMenu->addAction(QStringLiteral("Next track"));
    registerShortcut(QStringLiteral("next"), nextAction, QKeySequence(Qt::Key_N));
    playbackMenu->addSeparator();

    QAction *shuffleAction = playbackMenu->addAction(QStringLiteral("Shuffle"));
    shuffleAction->setCheckable(true);
    shuffleAction->setChecked(m_engine.shuffleEnabled());
    connect(shuffleAction, &QAction::toggled,
            &m_engine, &AudioEngine::setShuffleEnabled);
    connect(&m_engine, &AudioEngine::shuffleChanged,
            shuffleAction, &QAction::setChecked);

    QMenu *repeatMenu = playbackMenu->addMenu(QStringLiteral("Repeat"));
    auto *repeatGroup = new QActionGroup(this);
    repeatGroup->setExclusive(true);
    QAction *repeatOff = repeatMenu->addAction(QStringLiteral("Off"));
    QAction *repeatAll = repeatMenu->addAction(QStringLiteral("All"));
    QAction *repeatOne = repeatMenu->addAction(QStringLiteral("One"));
    for (QAction *action : {repeatOff, repeatAll, repeatOne}) {
        action->setCheckable(true);
        repeatGroup->addAction(action);
    }
    repeatOff->setChecked(m_engine.repeatMode() == AudioEngine::RepeatMode::Off);
    repeatAll->setChecked(m_engine.repeatMode() == AudioEngine::RepeatMode::All);
    repeatOne->setChecked(m_engine.repeatMode() == AudioEngine::RepeatMode::One);
    connect(repeatOff, &QAction::triggered, this, [this] {
        m_engine.setRepeatMode(AudioEngine::RepeatMode::Off);
    });
    connect(repeatAll, &QAction::triggered, this, [this] {
        m_engine.setRepeatMode(AudioEngine::RepeatMode::All);
    });
    connect(repeatOne, &QAction::triggered, this, [this] {
        m_engine.setRepeatMode(AudioEngine::RepeatMode::One);
    });
    connect(&m_engine, &AudioEngine::repeatModeChanged, this,
            [repeatOff, repeatAll, repeatOne](AudioEngine::RepeatMode mode) {
        repeatOff->setChecked(mode == AudioEngine::RepeatMode::Off);
        repeatAll->setChecked(mode == AudioEngine::RepeatMode::All);
        repeatOne->setChecked(mode == AudioEngine::RepeatMode::One);
    });

    playbackMenu->addSeparator();
    QAction *equalizerAction = playbackMenu->addAction(QStringLiteral("&Equalizer…"));
    registerShortcut(QStringLiteral("equalizer"), equalizerAction, QKeySequence(QStringLiteral("Ctrl+E")));
    connect(playAction, &QAction::triggered, m_playButton, &QPushButton::click);
    connect(stopAction, &QAction::triggered, &m_engine, &AudioEngine::stop);
    connect(previousAction, &QAction::triggered, &m_engine, &AudioEngine::previous);
    connect(nextAction, &QAction::triggered, &m_engine, &AudioEngine::next);
    connect(equalizerAction, &QAction::triggered, this, &MainWindow::openEqualizer);

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&View"));
    viewMenu->setObjectName(QStringLiteral("menuView"));
    m_spectrumAction = viewMenu->addAction(QStringLiteral("Spectrum visualizer"));
    m_spectrumAction->setCheckable(true);
    m_spectrumAction->setChecked(QSettings().value(
        QStringLiteral("interface/showSpectrumOnStartup"), false).toBool());
    connect(m_spectrumAction, &QAction::toggled, this, [this](bool visible) {
        QSettings().setValue(QStringLiteral("interface/showSpectrumOnStartup"), visible);
        m_spectrumWidget->setVisible(visible);
    });

    m_trackDetailsAction = viewMenu->addAction(QStringLiteral("Track technical details"));
    m_trackDetailsAction->setCheckable(true);
    m_trackDetailsAction->setChecked(QSettings().value(
        QStringLiteral("interface/showTrackDetails"), true).toBool());
    connect(m_trackDetailsAction, &QAction::toggled, this, [this](bool visible) {
        QSettings().setValue(QStringLiteral("interface/showTrackDetails"), visible);
        m_trackDetailsLabel->setVisible(visible);
    });

    QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("&Help"));
    helpMenu->setObjectName(QStringLiteral("menuHelp"));
    QAction *shortcutsAction = helpMenu->addAction(QStringLiteral("Keyboard shortcuts"));
    QAction *aboutAction = helpMenu->addAction(QStringLiteral("About Linamp"));
    connect(shortcutsAction, &QAction::triggered, this, &MainWindow::showKeyboardShortcuts);
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);
    applyKeyboardShortcuts();
}

void MainWindow::maybeAutoPlayNewTracks(int previousTrackCount)
{
    if (previousTrackCount == 0 && m_engine.trackCount() > 0
        && QSettings().value(QStringLiteral("playback/autoPlayOnAdd"), false).toBool()) {
        m_engine.playIndex(0);
    }
}

void MainWindow::registerShortcut(const QString &id, QAction *action,
                                  const QKeySequence &defaultSequence)
{
    if (!action)
        return;
    action->setObjectName(QStringLiteral("shortcutAction_") + id);
    action->setProperty("linampDefaultShortcut",
                        defaultSequence.toString(QKeySequence::PortableText));
    m_shortcutActions.insert(id, action);
}

void MainWindow::applyKeyboardShortcuts()
{
    QSettings settings;
    for (auto it = m_shortcutActions.cbegin(); it != m_shortcutActions.cend(); ++it) {
        QAction *action = it.value();
        const QString fallback = action->property("linampDefaultShortcut").toString();
        const QString stored = settings.value(
            QStringLiteral("shortcuts/") + it.key(), fallback).toString();
        action->setShortcut(QKeySequence::fromString(
            stored, QKeySequence::PortableText));
    }
}

void MainWindow::restoreSession()
{
    QSettings settings;
    const int defaultVolume = qBound(
        0, settings.value(QStringLiteral("playback/startupVolume"), 70).toInt(), 100);
    const bool restoreSession = settings.value(
        QStringLiteral("general/restoreLastSession"), true).toBool();

    m_volumeSlider->setValue(defaultVolume);
    if (restoreSession) {
        m_volumeSlider->setValue(qBound(
            0, settings.value(QStringLiteral("volume"), defaultVolume).toInt(), 100));
        m_engine.setShuffleEnabled(settings.value(
            QStringLiteral("shuffle"), false).toBool());
        const int repeat = qBound(0, settings.value(
            QStringLiteral("repeat"), 0).toInt(), 2);
        m_engine.setRepeatMode(static_cast<AudioEngine::RepeatMode>(repeat));
        const QString playlistPath = sessionPlaylistPath();
        if (QFileInfo::exists(playlistPath))
            m_engine.loadPlaylist(playlistPath);
    } else {
        m_engine.setShuffleEnabled(false);
        m_engine.setRepeatMode(AudioEngine::RepeatMode::Off);
    }

    m_shuffleButton->setText(m_engine.shuffleEnabled()
        ? QStringLiteral("Shuffle: On") : QStringLiteral("Shuffle: Off"));
    updateRepeatButton(m_engine.repeatMode());

    EqualizerSettings equalizer;
    equalizer.enabled = settings.value(QStringLiteral("equalizer/enabled"), false).toBool();
    equalizer.preampDb = settings.value(QStringLiteral("equalizer/preamp"), 0.0).toFloat();
    for (int i = 0; i < EqualizerSettings::BandCount; ++i) {
        equalizer.bandsDb[static_cast<size_t>(i)] = settings.value(
            QStringLiteral("equalizer/band%1").arg(i), 0.0).toFloat();
    }
    m_engine.setEqualizerSettings(equalizer);
    m_engine.setVolume(m_volumeSlider->value() / 100.0f);

    if (settings.value(QStringLiteral("library/autoAddFolders"), false).toBool()) {
        const QStringList libraryFolders = settings.value(
            QStringLiteral("library/folders")).toStringList();
        for (const QString &folder : libraryFolders) {
            if (QDir(folder).exists())
                m_engine.addFolder(folder);
        }
    }

    m_spectrumWidget->setVisible(settings.value(
        QStringLiteral("interface/showSpectrumOnStartup"), false).toBool());
    m_trackDetailsLabel->setVisible(settings.value(
        QStringLiteral("interface/showTrackDetails"), true).toBool());
}

void MainWindow::saveSession()
{
    QSettings settings;
    if (!settings.value(QStringLiteral("general/restoreLastSession"), true).toBool())
        return;

    settings.setValue(QStringLiteral("volume"), m_volumeSlider->value());
    settings.setValue(QStringLiteral("shuffle"), m_engine.shuffleEnabled());
    settings.setValue(QStringLiteral("repeat"), static_cast<int>(m_engine.repeatMode()));

    const EqualizerSettings equalizer = m_engine.equalizerSettings();
    settings.setValue(QStringLiteral("equalizer/enabled"), equalizer.enabled);
    settings.setValue(QStringLiteral("equalizer/preamp"), equalizer.preampDb);
    for (int i = 0; i < EqualizerSettings::BandCount; ++i) {
        settings.setValue(QStringLiteral("equalizer/band%1").arg(i),
                          equalizer.bandsDb[static_cast<size_t>(i)]);
    }

    const QString playlistPath = sessionPlaylistPath();
    QDir().mkpath(QFileInfo(playlistPath).absolutePath());
    m_engine.savePlaylist(playlistPath);
}

QString MainWindow::sessionPlaylistPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/last-session.m3u");
}

void MainWindow::addFiles()
{
    const int previousTrackCount = m_engine.trackCount();
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, QStringLiteral("Add audio files"), QString(),
        QStringLiteral("Audio files (*.mp3 *.flac *.ogg *.opus *.wav *.m4a *.aac *.wma *.aiff *.ape *.mp2);;All files (*)"));
    m_engine.addFiles(paths);
    maybeAutoPlayNewTracks(previousTrackCount);
}

void MainWindow::addFolder()
{
    const int previousTrackCount = m_engine.trackCount();
    const QString path = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Add folder"));
    if (!path.isEmpty()) {
        m_engine.addFolder(path);
        maybeAutoPlayNewTracks(previousTrackCount);
    }
}

void MainWindow::openLocation()
{
    bool accepted = false;
    const QString input = QInputDialog::getText(
        this, QStringLiteral("Open URL"),
        QStringLiteral("HTTP or HTTPS stream URL:"),
        QLineEdit::Normal, QString(), &accepted).trimmed();
    if (!accepted || input.isEmpty())
        return;

    const QUrl url = QUrl::fromUserInput(input);
    const QString scheme = url.scheme();
    if (!url.isValid() || (scheme.compare(QStringLiteral("http"), Qt::CaseInsensitive) != 0
                           && scheme.compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0)) {
        QMessageBox::warning(this, QStringLiteral("Linamp"),
                             QStringLiteral("Enter a valid HTTP or HTTPS URL."));
        return;
    }
    const int previousTrackCount = m_engine.trackCount();
    m_engine.addUrls({url});
    maybeAutoPlayNewTracks(previousTrackCount);
}


void MainWindow::openEqualizer()
{
    EqualizerDialog dialog(&m_engine, this);
    dialog.exec();
}


void MainWindow::openPreferences()
{
    PreferencesDialog dialog(&m_engine, this);
    connect(&dialog, &PreferencesDialog::volumeLevelChanged,
            m_volumeSlider, &QSlider::setValue);
    connect(&dialog, &PreferencesDialog::keyboardShortcutsChanged,
            this, &MainWindow::applyKeyboardShortcuts);
    connect(&dialog, &PreferencesDialog::interfaceOptionsChanged,
            this, [this](bool showSpectrum, bool showTrackDetails) {
        m_spectrumWidget->setVisible(showSpectrum);
        m_trackDetailsLabel->setVisible(showTrackDetails);
        {
            const QSignalBlocker blocker(m_spectrumAction);
            m_spectrumAction->setChecked(showSpectrum);
        }
        {
            const QSignalBlocker blocker(m_trackDetailsAction);
            m_trackDetailsAction->setChecked(showTrackDetails);
        }
    });
    dialog.exec();
}

void MainWindow::showKeyboardShortcuts()
{
    const QList<QPair<QString, QString>> entries{
        {QStringLiteral("playPause"), QStringLiteral("Play / pause")},
        {QStringLiteral("stop"), QStringLiteral("Stop")},
        {QStringLiteral("previous"), QStringLiteral("Previous track")},
        {QStringLiteral("next"), QStringLiteral("Next track")},
        {QStringLiteral("addFiles"), QStringLiteral("Add files")},
        {QStringLiteral("openUrl"), QStringLiteral("Open stream URL")},
        {QStringLiteral("openPlaylist"), QStringLiteral("Open playlist")},
        {QStringLiteral("savePlaylist"), QStringLiteral("Save playlist")},
        {QStringLiteral("removeTrack"), QStringLiteral("Remove selected track")},
        {QStringLiteral("moveUp"), QStringLiteral("Move selected track up")},
        {QStringLiteral("moveDown"), QStringLiteral("Move selected track down")},
        {QStringLiteral("focusFilter"), QStringLiteral("Focus playlist filter")},
        {QStringLiteral("preferences"), QStringLiteral("Preferences")},
        {QStringLiteral("equalizer"), QStringLiteral("Equalizer")},
        {QStringLiteral("quit"), QStringLiteral("Quit")}
    };
    QStringList lines;
    for (const auto &entry : entries) {
        const QAction *action = m_shortcutActions.value(entry.first);
        const QString shortcut = action
            ? action->shortcut().toString(QKeySequence::NativeText) : QString();
        lines.push_back(QStringLiteral("%1 — %2").arg(
            shortcut.isEmpty() ? QStringLiteral("Unassigned") : shortcut,
            entry.second));
    }
    QMessageBox::information(this, QStringLiteral("Linamp keyboard shortcuts"),
                             lines.join(QLatin1Char('\n')));
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, QStringLiteral("About Linamp"),
        QStringLiteral("<h3>Linamp 0.1.0</h3>"
                       "<p>A cross-platform audio player.</p>"
                       "<p>Playback: FFmpeg decode pipeline with Qt audio output.</p>"
                       "<p>Equalizer and spectrum analyzer are built into Linamp.</p>"));
}

void MainWindow::showPlaylistContextMenu(const QPoint &position)
{
    const int row = m_playlist->indexAt(position).row();
    if (row < 0)
        return;
    m_playlist->setCurrentRow(row);

    QMenu menu(this);
    QAction *playAction = menu.addAction(QStringLiteral("Play"));
    menu.addSeparator();
    QAction *moveUpAction = menu.addAction(QStringLiteral("Move up"));
    QAction *moveDownAction = menu.addAction(QStringLiteral("Move down"));
    QAction *removeAction = menu.addAction(QStringLiteral("Remove"));
    QAction *selected = menu.exec(m_playlist->mapToGlobal(position));
    if (selected == playAction)
        m_engine.playIndex(row);
    else if (selected == moveUpAction)
        moveSelectedTrack(-1);
    else if (selected == moveDownAction)
        moveSelectedTrack(1);
    else if (selected == removeAction)
        removeSelectedTrack();
}

void MainWindow::openPlaylist()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open playlist"), QString(),
        QStringLiteral("M3U playlists (*.m3u *.m3u8);;All files (*)"));
    if (path.isEmpty())
        return;
    if (!m_engine.loadPlaylist(path))
        QMessageBox::warning(this, QStringLiteral("Linamp"),
                             QStringLiteral("The playlist could not be opened."));
}

void MainWindow::savePlaylist()
{
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save playlist"), QStringLiteral("playlist.m3u"),
        QStringLiteral("M3U playlists (*.m3u)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".m3u"), Qt::CaseInsensitive))
        path += QStringLiteral(".m3u");
    if (!m_engine.savePlaylist(path))
        QMessageBox::warning(this, QStringLiteral("Linamp"),
                             QStringLiteral("The playlist could not be saved."));
}

void MainWindow::removeSelectedTrack()
{
    const int row = m_playlist->currentRow();
    if (row >= 0)
        m_engine.removeTrack(row);
}

void MainWindow::moveSelectedTrack(int offset)
{
    const int row = m_playlist->currentRow();
    const int target = row + offset;
    if (row < 0 || target < 0 || target >= m_engine.trackCount())
        return;
    if (m_engine.moveTrack(row, target))
        m_playlist->setCurrentRow(target);
}

void MainWindow::refreshPlaylist()
{
    m_playlist->clear();
    for (int i = 0; i < m_engine.trackCount(); ++i) {
        m_playlist->addItem(QStringLiteral("%1. %2")
                            .arg(i + 1)
                            .arg(m_engine.displayNameAt(i)));
    }
    if (m_engine.currentIndex() >= 0)
        m_playlist->setCurrentRow(m_engine.currentIndex());
    filterPlaylist(m_searchEdit->text());
}

void MainWindow::filterPlaylist(const QString &query)
{
    const QString needle = query.trimmed();
    for (int row = 0; row < m_playlist->count(); ++row) {
        QListWidgetItem *item = m_playlist->item(row);
        item->setHidden(!item->text().contains(needle, Qt::CaseInsensitive));
    }
}

void MainWindow::updateCurrentTrack(int index, const QUrl &url)
{
    if (index < 0 || url.isEmpty()) {
        m_trackLabel->setText(QStringLiteral("Nothing playing"));
        m_trackDetailsLabel->clear();
        m_playlist->clearSelection();
        return;
    }
    m_playlist->setCurrentRow(index);
    updateTrackMetadata(m_engine.currentMetadata());
    statusBar()->showMessage(url.toString());
}


void MainWindow::updateTrackMetadata(const TrackMetadata &metadata)
{
    const QString title = metadata.title.isEmpty()
        ? QStringLiteral("Nothing playing") : metadata.title;
    m_trackLabel->setText(title);
    m_trackDetailsLabel->setText(formatTrackDetails(metadata));
    m_trackDetailsLabel->setVisible(QSettings().value(
        QStringLiteral("interface/showTrackDetails"), true).toBool());

    const int index = m_engine.currentIndex();
    if (index >= 0 && index < m_playlist->count()) {
        m_playlist->item(index)->setText(
            QStringLiteral("%1. %2").arg(index + 1).arg(title));
    }
}

QString MainWindow::formatTrackDetails(const TrackMetadata &metadata) const
{
    QStringList peopleAndAlbum;
    const QString artist = !metadata.artist.isEmpty()
        ? metadata.artist : metadata.albumArtist;
    if (!artist.isEmpty())
        peopleAndAlbum.push_back(artist);
    if (!metadata.album.isEmpty())
        peopleAndAlbum.push_back(metadata.album);

    QStringList technical;
    if (!metadata.codec.isEmpty())
        technical.push_back(metadata.codec);
    if (metadata.sampleRate > 0)
        technical.push_back(QStringLiteral("%1 kHz")
            .arg(metadata.sampleRate / 1000.0, 0, 'f', 1));
    if (metadata.channelCount > 0)
        technical.push_back(metadata.channelCount == 1
            ? QStringLiteral("Mono") : QStringLiteral("%1 ch").arg(metadata.channelCount));
    if (metadata.bitDepth > 0)
        technical.push_back(QStringLiteral("%1-bit").arg(metadata.bitDepth));
    if (metadata.bitRateKbps > 0)
        technical.push_back(QStringLiteral("%1 kb/s").arg(metadata.bitRateKbps));

    QStringList details;
    if (!peopleAndAlbum.isEmpty())
        details.push_back(peopleAndAlbum.join(QStringLiteral(" — ")));
    if (!metadata.genre.isEmpty())
        details.push_back(metadata.genre);
    if (!metadata.date.isEmpty())
        details.push_back(metadata.date);
    if (metadata.trackNumber > 0) {
        QString track = QStringLiteral("Track %1").arg(metadata.trackNumber);
        if (metadata.trackTotal > 0)
            track += QStringLiteral("/%1").arg(metadata.trackTotal);
        details.push_back(track);
    }
    if (metadata.discNumber > 0) {
        QString disc = QStringLiteral("Disc %1").arg(metadata.discNumber);
        if (metadata.discTotal > 0)
            disc += QStringLiteral("/%1").arg(metadata.discTotal);
        details.push_back(disc);
    }
    if (!technical.isEmpty())
        details.push_back(technical.join(QStringLiteral(" · ")));
    return details.join(QStringLiteral("    |    "));
}

void MainWindow::updatePosition(qint64 position)
{
    if (!m_seeking)
        m_positionSlider->setValue(static_cast<int>(position));
    m_timeLabel->setText(formatTime(position) + QStringLiteral(" / ")
                         + formatTime(m_engine.duration()));
}

void MainWindow::updateDuration(qint64 duration)
{
    m_positionSlider->setRange(0, static_cast<int>(qMin<qint64>(duration, 2147483647)));
    m_timeLabel->setText(formatTime(m_engine.position()) + QStringLiteral(" / ")
                         + formatTime(duration));
}

void MainWindow::updatePlaybackState(PlaybackBackend::State state)
{
    m_playButton->setText(state == PlaybackBackend::State::Playing
        ? QStringLiteral("Pause") : QStringLiteral("Play"));
}

void MainWindow::updateRepeatButton(AudioEngine::RepeatMode mode)
{
    switch (mode) {
    case AudioEngine::RepeatMode::Off:
        m_repeatButton->setText(QStringLiteral("Repeat: Off"));
        break;
    case AudioEngine::RepeatMode::All:
        m_repeatButton->setText(QStringLiteral("Repeat: All"));
        break;
    case AudioEngine::RepeatMode::One:
        m_repeatButton->setText(QStringLiteral("Repeat: One"));
        break;
    }
}

QString MainWindow::formatTime(qint64 milliseconds) const
{
    const qint64 seconds = qMax<qint64>(0, milliseconds / 1000);
    return QStringLiteral("%1:%2")
        .arg(seconds / 60, 2, 10, QLatin1Char('0'))
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const int previousTrackCount = m_engine.trackCount();
    QStringList paths;
    QList<QUrl> urls;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            const QFileInfo info(url.toLocalFile());
            if (info.isDir())
                m_engine.addFolder(info.absoluteFilePath());
            else
                paths.push_back(info.absoluteFilePath());
        } else {
            urls.push_back(url);
        }
    }
    m_engine.addFiles(paths);
    m_engine.addUrls(urls);
    maybeAutoPlayNewTracks(previousTrackCount);
    event->acceptProposedAction();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveSession();
    QMainWindow::closeEvent(event);
}
