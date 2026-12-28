#include "IN2.H"
#include "OUT.H"
#include "native_module.h"
#include "native_plugin_host.h"
#include "classic_skin_view.h"
#include "classic_auxiliary_views.h"
#include "native_media_library.h"
#include "native_visualization.h"
#include "native_dsp_plugin.h"
#include "native_general_plugin.h"
#include "native_vis_plugin.h"

#include <qtWasabi/Host.h>
#include <qtWasabi/Skin.h>

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QShortcut>
#include <QRandomGenerator>
#include <QSettings>
#include <QSaveFile>
#include <QTextStream>
#include <QStringConverter>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QMap>
#include <QSet>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QMenu>
#include <QKeySequence>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFileDialog>
#include <QInputDialog>
#include <QFileInfo>
#include <QDir>
#include <QMainWindow>
#include <QLibrary>
#include <QFile>
#include <QStringList>
#include <QMessageBox>
#include <QMetaObject>
#include <QStandardPaths>
#include <QPointer>
#include <QHash>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <climits>
#include <memory>
#include <string>
#include <vector>
#include <utility>

namespace {

class WinampNativePlayer final : public QMainWindow, public qtWasabi::Host {
public:
    struct PlayStat { int count = 0; qint64 lastPlayedMs = 0; };

    struct Track {
        QString path;
        QString title;
        qint64 durationMs = 0;
        QHash<QString, QString> metadata;
    };

    explicit WinampNativePlayer(QWidget *parent = nullptr)
        : QMainWindow(parent), m_skin(this)
    {
        setWindowTitle(QStringLiteral("Winamp"));
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAcceptDrops(true);
        installPlaybackShortcuts();
        for (auto &band : m_eqBands)
            band.store(31, std::memory_order_relaxed);
        loadPreferences();
        m_refreshTimer.setInterval(40);
        connect(&m_refreshTimer, &QTimer::timeout, this, [this] {
            m_visualization.refresh();
            if (m_visPlugin.isActive() && !m_visPlugin.render(m_visualization)) {
                qWarning("Native visualization plugin requested shutdown or failed during Render.");
                m_visPlugin.unload();
                m_visPluginPath.clear();
                m_visModuleIndex = 0;
                savePreferences();
            }
            if (QWidget *view = m_skin.widget())
                view->update();
            if (m_classicView)
                m_classicView->update();
            if (m_equalizerView)
                m_equalizerView->update();
            if (m_playlistView)
                m_playlistView->update();
        });
    }

    ~WinampNativePlayer() override
    {
        shutdown();
    }

    bool initialize(QString *error)
    {
        if (!loadNativePlugins(error))
            return false;

        if (m_input->Init() != IN_INIT_SUCCESS) {
            if (error) *error = QStringLiteral("The native input plugin failed to initialize.");
            shutdown();
            return false;
        }
        m_inputInitialized = true;

        m_input->outMod = m_output;
        m_input->SetInfo = &WinampNativePlayer::setInfoCallback;
        m_input->VSASetInfo = &WinampNativePlayer::setVisualInfoCallback;
        m_input->SAVSAInit = &WinampNativePlayer::visualInitCallback;
        m_input->SAVSADeInit = &WinampNativePlayer::visualDeinitCallback;
        m_input->SAAddPCMData = &WinampNativePlayer::saPcmCallback;
        m_input->VSAAddPCMData = &WinampNativePlayer::vsaPcmCallback;
        m_input->dsp_isactive = &WinampNativePlayer::dspIsActiveCallback;
        m_input->dsp_dosamples = &WinampNativePlayer::dspSamplesCallback;

        const winamp_native_host_callbacks_v1 callbacks = {
            sizeof(winamp_native_host_callbacks_v1),
            WINAMP_NATIVE_HOST_V1,
            &WinampNativePlayer::inputEofCallback,
            this
        };
        if (!m_setHostCallbacks || m_setHostCallbacks(&callbacks) != 0) {
            if (error) *error = QStringLiteral("The input module does not expose the native host callback bridge.");
            shutdown();
            return false;
        }

        s_callbackTarget = this;
        if (!m_dspPluginPath.isEmpty()) {
            QString dspError;
            if (!loadDspPlugin(m_dspPluginPath, m_dspModuleIndex, &dspError)) {
                qWarning("Could not restore native DSP plugin: %s", qPrintable(dspError));
                m_dspPluginPath.clear();
                m_dspModuleIndex = 0;
            }
        }
        restorePlaylist();
        if (!m_selfTestMode)
            restartLibraryScan();
        m_refreshTimer.start();
        return true;
    }

    bool loadSkin(const QString &path, QString *error)
    {
        if (path.isEmpty()) {
            const QString defaultDirectory = defaultClassicSkinDirectory();
            auto *view = new ClassicSkinView(this);
            if (defaultDirectory.isEmpty() || !view->loadDefaultSkin(defaultDirectory, error)) {
                delete view;
                if (error && error->isEmpty())
                    *error = QStringLiteral("The original Winamp classic skin assets could not be located.");
                return false;
            }
            view->setAuxiliaryCallbacks([this] { showEqualizer(); }, [this] { showPlaylist(); });
            view->setVisualizationCallbacks(
                [this] { return m_visualization.classicSpectrumData(); },
                [this] { return m_visualization.classicPeakData(); });
            view->setPlaybackOptionCallbacks(
                [this] { return m_shuffle; }, [this] { return m_repeat; },
                [this] { m_shuffle = !m_shuffle; if (m_classicView) m_classicView->update(); },
                [this] { m_repeat = !m_repeat; if (m_classicView) m_classicView->update(); });
            m_classicView = view;
            setCentralWidget(view);
            resize(view->sizeHint());
            m_lastSkinPath = path;
            setWindowTitle(QStringLiteral("Winamp"));
            return true;
        }
        const QString suffix = QFileInfo(path).suffix();
        if (suffix.compare(QStringLiteral("wsz"), Qt::CaseInsensitive) == 0
            || suffix.compare(QStringLiteral("zip"), Qt::CaseInsensitive) == 0) {
            auto *view = new ClassicSkinView(this);
            if (!view->loadWsz(path, error)) {
                delete view;
                return false;
            }
            view->setAuxiliaryCallbacks(
                [this] { showEqualizer(); },
                [this] { showPlaylist(); });
            view->setVisualizationCallbacks(
                [this] { return m_visualization.classicSpectrumData(); },
                [this] { return m_visualization.classicPeakData(); });
            view->setPlaybackOptionCallbacks(
                [this] { return m_shuffle; }, [this] { return m_repeat; },
                [this] { m_shuffle = !m_shuffle; if (m_classicView) m_classicView->update(); },
                [this] { m_repeat = !m_repeat; if (m_classicView) m_classicView->update(); });
            m_classicView = view;
            setCentralWidget(view);
            resize(view->sizeHint());
            m_lastSkinPath = path;
            setWindowTitle(QFileInfo(path).completeBaseName());
            return true;
        }

        if (!m_skin.load(path)) {
            if (error) *error = QStringLiteral("Could not load Winamp Modern skin: %1").arg(path);
            return false;
        }
        QWidget *view = m_skin.widget();
        if (!view) {
            if (error) *error = QStringLiteral("The Modern skin loaded without a display widget: %1").arg(path);
            return false;
        }
        m_classicView = nullptr;
        setCentralWidget(view);
        resize(view->sizeHint());
        m_lastSkinPath = path;
        setWindowTitle(m_skin.skinName().isEmpty() ? QStringLiteral("Winamp") : m_skin.skinName());
        return true;
    }

    double sliderPosition(const QString &action) const override
    {
        if (action.compare(QStringLiteral("PAN"), Qt::CaseInsensitive) == 0)
            return (static_cast<double>(m_pan) + 128.0) / 256.0;
        if (action.compare(QStringLiteral("EQ_ENABLE"), Qt::CaseInsensitive) == 0)
            return m_eqEnabled.load(std::memory_order_relaxed) ? 1.0 : 0.0;
        return qtWasabi::Host::sliderPosition(action);
    }

    double sliderPosition(const QString &action, const QString &param) const override
    {
        if (action.compare(QStringLiteral("EQ_BAND"), Qt::CaseInsensitive) == 0) {
            const int band = eqBandIndex(param);
            if (band >= 0)
                return static_cast<double>(m_eqBands[static_cast<size_t>(band)].load(std::memory_order_relaxed)) / 64.0;
        }
        return sliderPosition(action);
    }

    void setSliderPosition(const QString &action, double value) override
    {
        if (action.compare(QStringLiteral("PAN"), Qt::CaseInsensitive) == 0) {
            m_pan = std::clamp(static_cast<int>(std::lround(value * 256.0 - 128.0)), -128, 128);
            if (m_output) m_output->SetPan(m_pan);
            if (m_input) m_input->SetPan(m_pan);
            if (m_classicView) m_classicView->update();
            return;
        }
        if (action.compare(QStringLiteral("EQ_ENABLE"), Qt::CaseInsensitive) == 0) {
            m_eqEnabled.store(value >= 0.5, std::memory_order_relaxed);
            resetEqState();
            return;
        }
        qtWasabi::Host::setSliderPosition(action, value);
    }

    void setSliderPosition(const QString &action, double value, const QString &param) override
    {
        if (action.compare(QStringLiteral("EQ_BAND"), Qt::CaseInsensitive) == 0) {
            const int band = eqBandIndex(param);
            if (band >= 0) {
                m_eqBands[static_cast<size_t>(band)].store(std::clamp(static_cast<int>(std::lround(value * 64.0)), 0, 64), std::memory_order_relaxed);
                if (m_equalizerView) m_equalizerView->update();
                return;
            }
        }
        setSliderPosition(action, value);
    }

    bool addTrack(const QString &path)
    {
        if (!m_input || path.isEmpty())
            return false;
        const QByteArray encoded = QFile::encodeName(path);
        char title[GETFILEINFO_TITLE_LENGTH] = {};
        int duration = -1;
        m_input->GetFileInfo(encoded.constData(), title, &duration);
        if (duration < 0)
            return false;
        Track track;
        track.path = QFileInfo(path).absoluteFilePath();
        track.title = QString::fromUtf8(title).trimmed();
        if (m_getMetadata) {
            static const char *fields[] = {"title", "artist", "album", "genre", "date", "track", "comment", "copyright", "software", "license"};
            for (const char *field : fields) {
                char value[1024] = {};
                if (m_getMetadata(encoded.constData(), field, value, sizeof(value)) == 1 && value[0])
                    track.metadata.insert(QString::fromLatin1(field), QString::fromUtf8(value).trimmed());
            }
        }
        if (track.title.isEmpty())
            track.title = track.metadata.value(QStringLiteral("title"));
        if (track.title.isEmpty())
            track.title = QFileInfo(path).fileName();
        track.durationMs = duration;
        m_playlist.push_back(std::move(track));
        if (m_playlistView) m_playlistView->update();
        if (m_classicView) m_classicView->update();
        if (m_currentRow < 0)
            m_currentRow = 0;
        return true;
    }

    bool addTracks(const QStringList &paths)
    {
        bool added = false;
        for (const QString &path : paths)
            added = addTrack(path) || added;
        return added;
    }

    bool playRow(int row)
    {
        if (!m_input || row < 0 || row >= static_cast<int>(m_playlist.size()))
            return false;
        if (m_isPlaying || m_isPaused)
            m_input->Stop();
        resetEqState();
        const QByteArray encoded = QFile::encodeName(m_playlist[static_cast<size_t>(row)].path);
        if (m_input->Play(encoded.constData()) != 0)
            return false;
        m_output->SetVolume((m_volume * 255 + 50) / 100);
        m_output->SetPan(m_pan);
        m_currentRow = row;
        m_currentPath = m_playlist[static_cast<size_t>(row)].path;
        PlayStat &playStat = m_playStats[m_currentPath];
        ++playStat.count;
        playStat.lastPlayedMs = QDateTime::currentMSecsSinceEpoch();
        m_isPlaying = true;
        m_isPaused = false;
        m_currentTitle = m_playlist[static_cast<size_t>(row)].title;
        m_currentMetadata = m_playlist[static_cast<size_t>(row)].metadata;
        m_currentDuration = m_playlist[static_cast<size_t>(row)].durationMs;
        m_durationMs = m_currentDuration;
        return true;
    }

    void shutdown()
    {
        m_refreshTimer.stop();
        m_library.stop();
        if (!m_preferencesSaved) { savePreferences(); m_preferencesSaved = true; }
        if (m_input && m_inputInitialized) {
            m_input->Stop();
            m_input->Quit();
            m_inputInitialized = false;
        }
        m_dspPlugin.unload();
        m_visPlugin.unload();
        for (auto &entry : m_generalPlugins)
            entry.plugin->unload();
        m_generalPlugins.clear();
        if (m_setHostCallbacks)
            m_setHostCallbacks(nullptr);
        if (m_output && m_outputInitialized) {
            m_output->Quit();
            m_outputInitialized = false;
        }
        s_callbackTarget = nullptr;
        m_input = nullptr;
        m_output = nullptr;
        m_setHostCallbacks = nullptr;
        m_getMetadata = nullptr;
        if (m_inputHandle) {
            winamp_native_module_close(m_inputHandle);
            m_inputHandle = nullptr;
        }
        if (m_outputHandle) {
            winamp_native_module_close(m_outputHandle);
            m_outputHandle = nullptr;
        }
        m_isPlaying = false;
        m_isPaused = false;
    }

    // qtWasabi::Host — playback state.
    qint64 positionMs() const override
    {
        return m_input ? std::max(0, m_input->GetOutputTime()) : 0;
    }
    qint64 durationMs() const override { return m_durationMs; }
    int bitrate() const override { return m_bitrate; }
    int sampleRate() const override { return m_sampleRate; }
    int channelCount() const override { return m_channels; }
    int volume() const override { return m_volume; }
    bool isPlaying() const override { return m_isPlaying; }
    bool isPaused() const override { return m_isPaused; }
    QString songTitle() const override { return m_currentTitle; }
    QString songFilename() const override { return m_currentPath; }
    double audioLevel() const override { return m_visualization.audioLevel(); }
    const float *spectrumData() const override { return m_visualization.spectrumData(); }
    const float *peakData() const override { return m_visualization.peakData(); }
    const float *oscData() const override { return m_visualization.oscData(); }
    float vuLeft() const override { return m_visualization.vuLeft(); }
    float vuRight() const override { return m_visualization.vuRight(); }
    bool peaksVisible() const override { return true; }

    QString playItemMetaData(const QString &field) const override
    {
        const QString key = field.trimmed().toLower();
        if (key == QStringLiteral("title")) return m_currentTitle;
        if (key == QStringLiteral("filename") || key == QStringLiteral("file")) return m_currentPath;
        if (key == QStringLiteral("duration")) return QString::number(m_currentDuration);
        const auto it = m_currentMetadata.constFind(key);
        if (it != m_currentMetadata.constEnd()) return it.value();
        return {};
    }

    void play() override
    {
        if (m_isPaused) {
            if (m_input) m_input->UnPause();
            m_isPaused = false;
            return;
        }
        if (m_isPlaying)
            return;
        if (m_currentRow < 0 && !m_playlist.empty())
            m_currentRow = 0;
        playRow(m_currentRow);
    }

    void pause() override
    {
        if (!m_input || !m_isPlaying)
            return;
        if (m_isPaused) {
            m_input->UnPause();
            m_isPaused = false;
        } else {
            m_input->Pause();
            m_isPaused = true;
        }
    }

    void stop() override
    {
        if (m_input && (m_isPlaying || m_isPaused))
            m_input->Stop();
        m_isPlaying = false;
        m_isPaused = false;
    }

    void next() override
    {
        const int count = static_cast<int>(m_playlist.size());
        if (count == 0) return;
        if (m_currentRow < 0) { playRow(0); return; }
        int nextRow = m_currentRow + 1;
        if (m_shuffle && count > 1) {
            nextRow = QRandomGenerator::global()->bounded(count - 1);
            if (nextRow >= m_currentRow) ++nextRow;
        } else if (nextRow >= count) {
            if (m_repeat) nextRow = 0;
            else { stop(); return; }
        }
        playRow(nextRow);
    }

    void prev() override
    {
        const int count = static_cast<int>(m_playlist.size());
        if (count == 0) return;
        if (m_currentRow < 0) { playRow(0); return; }
        if (positionMs() > 3000) { seekMs(0); return; }
        int previousRow = m_currentRow - 1;
        if (m_shuffle && count > 1) {
            previousRow = QRandomGenerator::global()->bounded(count - 1);
            if (previousRow >= m_currentRow) ++previousRow;
        } else if (previousRow < 0) {
            if (m_repeat) previousRow = count - 1;
            else { seekMs(0); return; }
        }
        playRow(previousRow);
    }

    void seekMs(qint64 ms) override
    {
        if (m_input && m_isPlaying)
            m_input->SetOutputTime(static_cast<int>(std::clamp<qint64>(ms, 0, INT_MAX)));
    }

    void setVolume(int value) override
    {
        m_volume = std::clamp(value, 0, 100);
        if (m_output)
            m_output->SetVolume((m_volume * 255 + 50) / 100);
        if (m_input)
            m_input->SetVolume((m_volume * 255 + 50) / 100);
        if (m_classicView) m_classicView->update();
    }

    QUrl pickFile(QWidget *embedder = nullptr) override
    {
        const QString path = QFileDialog::getOpenFileName(embedder ? embedder : this,
            QStringLiteral("Open audio or playlist"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
            QStringLiteral("Audio and playlists (*.wav *.wave *.aiff *.aif *.flac *.ogg *.oga *.opus *.mp3 *.au *.caf *.m3u *.m3u8 *.pls *.asx);;All files (*)"));
        if (path.isEmpty()) return {};
        if (isPlaylistFile(path)) {
            loadPlaylistFile(path);
        } else if (addTrack(path)) {
            const int row = static_cast<int>(m_playlist.size()) - 1;
            playRow(row);
        }
        return QUrl::fromLocalFile(path);
    }

    bool loadGeneralPlugin(const QString &path, QString *error = nullptr)
    {
        const QString absolute = QFileInfo(path).absoluteFilePath();
        for (const auto &entry : m_generalPlugins)
            if (entry.path == absolute)
                return true;

        auto plugin = std::make_unique<NativeGeneralPlugin>();
        const QByteArray encoded = QFile::encodeName(absolute);
        std::string detail;
        if (!plugin->load(encoded.constData(), &detail)) {
            if (error) *error = QString::fromLocal8Bit(detail.c_str());
            return false;
        }
        LoadedGeneralPlugin entry;
        entry.path = absolute;
        entry.plugin = std::move(plugin);
        m_generalPlugins.push_back(std::move(entry));
        if (error) error->clear();
        return true;
    }

    void loadGeneralPluginsFromDirectories()
    {
        QSet<QString> seen;
        for (const QString &directory : pluginDirectories()) {
            const QDir dir(directory);
            if (!dir.exists())
                continue;
            const QFileInfoList files = dir.entryInfoList({QStringLiteral("gen_*.so"), QStringLiteral("gen_*.dylib")},
                QDir::Files | QDir::Readable, QDir::Name);
            for (const QFileInfo &file : files) {
                const QString absolute = file.absoluteFilePath();
                if (seen.contains(absolute))
                    continue;
                seen.insert(absolute);
                QString error;
                if (!loadGeneralPlugin(absolute, &error))
                    qWarning("Could not load general plugin %s: %s", qPrintable(absolute), qPrintable(error));
            }
        }
    }

    void chooseGeneralPlugin()
    {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Load Native Winamp General Plugin"),
            QString(), QStringLiteral("Native general plugins (*.so *.dylib);;All files (*)"));
        if (path.isEmpty())
            return;
        QString error;
        if (!loadGeneralPlugin(path, &error))
            QMessageBox::warning(this, QStringLiteral("General plugin load failed"), error);
    }

    QString generalPluginDescription(const NativeGeneralPlugin &plugin) const
    {
        if (plugin.version() == GPPHDR_VER_U) {
            const wchar_t *description = plugin.unicodeDescription();
            return description ? QString::fromWCharArray(description) : QStringLiteral("Unicode general plugin");
        }
        return QString::fromLocal8Bit(plugin.description());
    }

    void unloadGeneralPlugin()
    {
        if (m_generalPlugins.empty())
            return;
        QStringList choices;
        for (const auto &entry : m_generalPlugins)
            choices.append(QStringLiteral("%1 — %2").arg(QFileInfo(entry.path).fileName()).arg(generalPluginDescription(*entry.plugin)));
        bool accepted = false;
        const QString selected = QInputDialog::getItem(this, QStringLiteral("Unload General Plugin"),
            QStringLiteral("Select plugin:"), choices, 0, false, &accepted);
        if (!accepted)
            return;
        const int index = choices.indexOf(selected);
        if (index < 0 || index >= static_cast<int>(m_generalPlugins.size()))
            return;
        m_generalPlugins[static_cast<size_t>(index)].plugin->unload();
        m_generalPlugins.erase(m_generalPlugins.begin() + index);
    }
    void configureGeneralPlugin()
    {
        if (m_generalPlugins.empty())
            return;
        QStringList choices;
        for (const auto &entry : m_generalPlugins)
            choices.append(QStringLiteral("%1 — %2").arg(QFileInfo(entry.path).fileName()).arg(generalPluginDescription(*entry.plugin)));
        bool accepted = false;
        const QString selected = QInputDialog::getItem(this, QStringLiteral("Configure General Plugin"),
            QStringLiteral("Select plugin:"), choices, 0, false, &accepted);
        if (!accepted)
            return;
        const int index = choices.indexOf(selected);
        if (index >= 0 && index < static_cast<int>(m_generalPlugins.size()))
            m_generalPlugins[static_cast<size_t>(index)].plugin->configure();
    }
    bool loadVisualizationPlugin(const QString &path, int moduleIndex, QString *error = nullptr)
    {
        // VIS.Render runs on the UI thread; changing visualizers does not interrupt audio playback.
        m_visPlugin.unload();
        if (path.trimmed().isEmpty()) {
            m_visPluginPath.clear();
            m_visModuleIndex = 0;
            if (error) error->clear();
            savePreferences();
            return true;
        }
        const QByteArray encoded = QFile::encodeName(path);
        std::string detail;
        const HWND parent = reinterpret_cast<HWND>(static_cast<uintptr_t>(winId()));
        if (!m_visPlugin.load(encoded.constData(), moduleIndex, parent,
                              m_sampleRate > 0 ? m_sampleRate : 44100,
                              m_channels > 0 ? m_channels : 2, &detail)) {
            m_visPluginPath.clear();
            m_visModuleIndex = 0;
            if (error) *error = QString::fromLocal8Bit(detail.c_str());
            savePreferences();
            return false;
        }
        m_visPluginPath = QFileInfo(path).absoluteFilePath();
        m_visModuleIndex = moduleIndex;
        if (error) error->clear();
        savePreferences();
        return true;
    }

    void restoreVisualizationPlugin()
    {
        if (m_visPluginPath.isEmpty())
            return;
        QString error;
        if (!loadVisualizationPlugin(m_visPluginPath, m_visModuleIndex, &error)) {
            qWarning("Could not restore native visualization plugin: %s", qPrintable(error));
            m_visPluginPath.clear();
            m_visModuleIndex = 0;
            savePreferences();
        }
    }

    void chooseVisualizationPlugin()
    {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Select Native Winamp Visualization Plugin"),
            m_visPluginPath, QStringLiteral("Native visualization plugins (*.so *.dylib);;All files (*)"));
        if (path.isEmpty())
            return;
        const QByteArray encoded = QFile::encodeName(path);
        const HWND parent = reinterpret_cast<HWND>(static_cast<uintptr_t>(winId()));
        std::vector<NativeVisPlugin::ModuleInfo> modules;
        std::string detail;
        if (!NativeVisPlugin::enumerate(encoded.constData(), parent, &modules, &detail)) {
            QMessageBox::warning(this, QStringLiteral("Visualization plugin load failed"), QString::fromLocal8Bit(detail.c_str()));
            return;
        }
        QStringList choices;
        int current = 0;
        for (size_t i = 0; i < modules.size(); ++i) {
            choices.append(QStringLiteral("%1 — %2").arg(modules[i].index).arg(QString::fromLocal8Bit(modules[i].description.c_str())));
            if (modules[i].index == m_visModuleIndex && QFileInfo(path).absoluteFilePath() == m_visPluginPath)
                current = static_cast<int>(i);
        }
        bool accepted = false;
        const QString selected = QInputDialog::getItem(this, QStringLiteral("Visualization Module"),
            QStringLiteral("Select module:"), choices, current, false, &accepted);
        if (!accepted)
            return;
        const int selectedIndex = choices.indexOf(selected);
        if (selectedIndex < 0 || selectedIndex >= static_cast<int>(modules.size()))
            return;
        QString error;
        if (!loadVisualizationPlugin(path, modules[static_cast<size_t>(selectedIndex)].index, &error))
            QMessageBox::warning(this, QStringLiteral("Visualization plugin load failed"), error);
    }

    void configureVisualizationPlugin()
    {
        if (m_visPlugin.isActive())
            m_visPlugin.configure();
    }

    QString lastSkinPath() const { return m_lastSkinPath; }
    void chooseDspPlugin()
    {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Select Native Winamp DSP Plugin"),
            m_dspPluginPath, QStringLiteral("Native DSP plugins (*.so *.dylib);;All files (*)"));
        if (path.isEmpty())
            return;

        const QByteArray encoded = QFile::encodeName(path);
        std::vector<NativeDspPlugin::ModuleInfo> modules;
        std::string detail;
        if (!NativeDspPlugin::enumerate(encoded.constData(), &modules, &detail)) {
            QMessageBox::warning(this, QStringLiteral("DSP plugin load failed"), QString::fromLocal8Bit(detail.c_str()));
            return;
        }

        QStringList descriptions;
        int current = 0;
        for (size_t i = 0; i < modules.size(); ++i) {
            descriptions.append(QString::fromLocal8Bit(modules[i].description.c_str()));
            if (modules[i].index == m_dspModuleIndex && path == m_dspPluginPath)
                current = static_cast<int>(i);
        }
        bool accepted = false;
        const QString selected = QInputDialog::getItem(this, QStringLiteral("DSP Module"),
            QStringLiteral("Select module:"), descriptions, current, false, &accepted);
        if (!accepted)
            return;

        const int selectedIndex = descriptions.indexOf(selected);
        if (selectedIndex < 0 || selectedIndex >= static_cast<int>(modules.size()))
            return;
        QString error;
        if (!loadDspPlugin(path, modules[static_cast<size_t>(selectedIndex)].index, &error))
            QMessageBox::warning(this, QStringLiteral("DSP plugin load failed"), error);
    }
    bool loadDspPlugin(const QString &path, int moduleIndex, QString *error)
    {
        if (m_isPlaying || m_isPaused)
            stop();
        m_dspPlugin.unload();
        if (path.trimmed().isEmpty()) {
            m_dspPluginPath.clear();
            m_dspModuleIndex = 0;
            if (error) error->clear();
            savePreferences();
            return true;
        }
        const QByteArray encoded = QFile::encodeName(path);
        std::string detail;
        if (!m_dspPlugin.load(encoded.constData(), moduleIndex, &detail)) {
            m_dspPluginPath.clear();
            m_dspModuleIndex = 0;
            if (error) *error = QString::fromLocal8Bit(detail.c_str());
            savePreferences();
            return false;
        }
        m_dspPluginPath = QFileInfo(path).absoluteFilePath();
        m_dspModuleIndex = moduleIndex;
        if (error) error->clear();
        savePreferences();
        return true;
    }
    void setSelfTestMode(bool enabled) { m_selfTestMode = enabled; }
    void setSelfTestRequireDsp(bool enabled) { m_selfTestRequireDsp = enabled; }
    void setSelfTestRequireVis(bool enabled) { m_selfTestRequireVis = enabled; }
    bool selfTestPassed() const
    {
        if (!m_selfTestPassed || !centralWidget())
            return false;
        const float *classic = m_visualization.classicSpectrumData();
        const float *modern = m_visualization.spectrumData();
        bool classicSignal = false;
        bool modernSignal = false;
        for (int i = 0; i < NativeVisualization::ClassicSpectrumBands; ++i)
            classicSignal = classicSignal || classic[i] > 0.01f;
        for (int i = 0; i < NativeVisualization::SpectrumBands; ++i)
            modernSignal = modernSignal || modern[i] > 0.01f;
        return m_visualization.audioLevel() > 0.01f
            && m_visualization.vuLeft() > 0.01f
            && m_visualization.vuRight() > 0.01f
            && classicSignal && modernSignal
            && (!m_selfTestRequireDsp || (m_dspPlugin.isActive() && m_dspPlugin.processedBlocks() > 0))
            && (!m_selfTestRequireVis || (m_visPlugin.isActive() && m_visPlugin.renderCount() > 0));
    }

    void loadPreferences()
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("Nullsoft"), QStringLiteral("Winamp"));
        m_volume = std::clamp(settings.value(QStringLiteral("audio/volume"), 100).toInt(), 0, 100);
        m_shuffle = settings.value(QStringLiteral("playback/shuffle"), false).toBool();
        m_repeat = settings.value(QStringLiteral("playback/repeat"), false).toBool();
        m_pan = std::clamp(settings.value(QStringLiteral("audio/pan"), 0).toInt(), -128, 128);
        m_dspPluginPath = settings.value(QStringLiteral("dsp/pluginPath")).toString();
        m_dspModuleIndex = std::max(0, settings.value(QStringLiteral("dsp/moduleIndex"), 0).toInt());
        m_visPluginPath = settings.value(QStringLiteral("visualization/pluginPath")).toString();
        m_visModuleIndex = std::max(0, settings.value(QStringLiteral("visualization/moduleIndex"), 0).toInt());
        m_eqEnabled.store(settings.value(QStringLiteral("equalizer/enabled"), false).toBool(), std::memory_order_relaxed);
        for (int band = 0; band <= 10; ++band) {
            const QString key = QStringLiteral("equalizer/band%1").arg(band);
            m_eqBands[static_cast<size_t>(band)].store(std::clamp(settings.value(key, 31).toInt(), 0, 64), std::memory_order_relaxed);
        }
        m_lastSkinPath = settings.value(QStringLiteral("ui/skin")).toString();
        m_savedCurrentRow = settings.value(QStringLiteral("playlistCurrentRow"), 0).toInt();
        m_libraryRoots = settings.value(QStringLiteral("mediaLibrary/roots"),
            QStringList{QStandardPaths::writableLocation(QStandardPaths::MusicLocation)}).toStringList();
        if (m_libraryRoots.isEmpty())
            m_libraryRoots.append(QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
        m_playStats.clear();
        const int statCount = settings.beginReadArray(QStringLiteral("mediaLibrary/playStats"));
        for (int i = 0; i < statCount; ++i) {
            settings.setArrayIndex(i);
            const QString path = settings.value(QStringLiteral("path")).toString();
            if (path.isEmpty()) continue;
            PlayStat stats;
            stats.count = std::max(0, settings.value(QStringLiteral("count"), 0).toInt());
            stats.lastPlayedMs = std::max<qint64>(0, settings.value(QStringLiteral("lastPlayedMs"), 0).toLongLong());
            m_playStats.insert(path, stats);
        }
        settings.endArray();
        const int count = settings.beginReadArray(QStringLiteral("playlist"));
        for (int i = 0; i < count; ++i) {
            settings.setArrayIndex(i);
            const QString path = settings.value(QStringLiteral("path")).toString();
            if (!path.isEmpty()) m_restorePlaylistPaths.append(path);
        }
        settings.endArray();
    }

    void restorePlaylist()
    {
        for (const QString &path : std::as_const(m_restorePlaylistPaths))
            addTrack(path);
        m_restorePlaylistPaths.clear();
        if (m_playlist.empty()) m_currentRow = -1;
        else m_currentRow = std::clamp(m_savedCurrentRow, 0, static_cast<int>(m_playlist.size()) - 1);
    }

    void savePreferences()
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("Nullsoft"), QStringLiteral("Winamp"));
        settings.setValue(QStringLiteral("audio/volume"), m_volume);
        settings.setValue(QStringLiteral("playback/shuffle"), m_shuffle);
        settings.setValue(QStringLiteral("playback/repeat"), m_repeat);
        settings.setValue(QStringLiteral("audio/pan"), m_pan);
        settings.setValue(QStringLiteral("dsp/pluginPath"), m_dspPluginPath);
        settings.setValue(QStringLiteral("dsp/moduleIndex"), m_dspModuleIndex);
        settings.setValue(QStringLiteral("visualization/pluginPath"), m_visPluginPath);
        settings.setValue(QStringLiteral("visualization/moduleIndex"), m_visModuleIndex);
        settings.setValue(QStringLiteral("equalizer/enabled"), m_eqEnabled.load(std::memory_order_relaxed));
        for (int band = 0; band <= 10; ++band)
            settings.setValue(QStringLiteral("equalizer/band%1").arg(band), m_eqBands[static_cast<size_t>(band)].load(std::memory_order_relaxed));
        settings.setValue(QStringLiteral("ui/skin"), m_lastSkinPath);
        settings.setValue(QStringLiteral("playlistCurrentRow"), m_currentRow);
        settings.setValue(QStringLiteral("mediaLibrary/roots"), m_libraryRoots);
        settings.beginWriteArray(QStringLiteral("mediaLibrary/playStats"), m_playStats.size());
        int statIndex = 0;
        for (auto it = m_playStats.cbegin(); it != m_playStats.cend(); ++it) {
            settings.setArrayIndex(statIndex++);
            settings.setValue(QStringLiteral("path"), it.key());
            settings.setValue(QStringLiteral("count"), it.value().count);
            settings.setValue(QStringLiteral("lastPlayedMs"), it.value().lastPlayedMs);
        }
        settings.endArray();
        settings.beginWriteArray(QStringLiteral("playlist"), static_cast<int>(m_playlist.size()));
        for (int i = 0; i < static_cast<int>(m_playlist.size()); ++i) {
            settings.setArrayIndex(i);
            settings.setValue(QStringLiteral("path"), m_playlist[static_cast<size_t>(i)].path);
        }
        settings.endArray();
        settings.sync();
    }
    void installPlaybackShortcuts()
    {
        const auto bind = [this](const QKeySequence &sequence, std::function<void()> action) {
            auto *shortcut = new QShortcut(sequence, this);
            shortcut->setContext(Qt::WindowShortcut);
            connect(shortcut, &QShortcut::activated, this, std::move(action));
        };
        bind(QKeySequence(Qt::Key_Z), [this] { prev(); });
        bind(QKeySequence(Qt::Key_X), [this] { play(); });
        bind(QKeySequence(Qt::Key_C), [this] { pause(); });
        bind(QKeySequence(Qt::Key_V), [this] { stop(); });
        bind(QKeySequence(Qt::Key_B), [this] { next(); });
        bind(QKeySequence(Qt::Key_Space), [this] { pause(); });
        bind(QKeySequence(Qt::CTRL | Qt::Key_O), [this] { pickFile(this); });
        bind(QKeySequence(Qt::CTRL | Qt::Key_S), [this] { savePlaylistDialog(); });
        bind(QKeySequence(Qt::Key_Left), [this] { seekMs(std::max<qint64>(0, positionMs() - 5000)); });
        bind(QKeySequence(Qt::Key_Right), [this] { seekMs(std::min(durationMs(), positionMs() + 5000)); });
        bind(QKeySequence(Qt::Key_Up), [this] { setVolume(std::min(100, m_volume + 2)); });
        bind(QKeySequence(Qt::Key_Down), [this] { setVolume(std::max(0, m_volume - 2)); });
        bind(QKeySequence(Qt::Key_F5), [this] { showEqualizer(); });
        bind(QKeySequence(Qt::Key_F6), [this] { showPlaylist(); });
    }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData() && event->mimeData()->hasUrls()) {
            event->acceptProposedAction();
            return;
        }
        QMainWindow::dragEnterEvent(event);
    }

    void dropEvent(QDropEvent *event) override
    {
        if (!event->mimeData() || !event->mimeData()->hasUrls()) {
            QMainWindow::dropEvent(event);
            return;
        }
        const int previousCount = playlistRowCount();
        QStringList audioFiles;
        for (const QUrl &url : event->mimeData()->urls()) {
            if (!url.isLocalFile()) continue;
            const QString path = url.toLocalFile();
            const QString suffix = QFileInfo(path).suffix().toLower();
            if (suffix == QStringLiteral("wsz") || suffix == QStringLiteral("wal") || suffix == QStringLiteral("zip")) {
                QString error;
                if (!loadSkin(path, &error))
                    QMessageBox::warning(this, QStringLiteral("Skin load failed"), error);
            } else if (isPlaylistFile(path)) {
                if (!loadPlaylistFile(path))
                    QMessageBox::warning(this, QStringLiteral("Playlist load failed"), QFileInfo(path).fileName());
            } else {
                audioFiles.append(path);
            }
        }
        addTracks(audioFiles);
        if (previousCount == 0 && playlistRowCount() > 0)
            playRow(std::clamp(m_currentRow, 0, playlistRowCount() - 1));
        if (m_playlistView) m_playlistView->update();
        event->acceptProposedAction();
    }

public:
    void showEqualizer()
    {
        if (!m_classicView) return;
        if (!m_equalizerView) {
            m_equalizerView = new ClassicEqualizerView(this, m_classicView->skinBitmaps(),
                [this](bool enabled) {
                    m_eqEnabled.store(enabled, std::memory_order_relaxed);
                    resetEqState();
                }, this);
            m_equalizerView->setAttribute(Qt::WA_DeleteOnClose, true);
        }
        m_equalizerView->show();
        m_equalizerView->raise();
        m_equalizerView->activateWindow();
    }

    void showPlaylist()
    {
        if (!m_classicView) return;
        if (!m_playlistView) {
            m_playlistView = new ClassicPlaylistView(this, m_classicView->skinBitmaps(),
                [this] {
                    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Add files to playlist"),
                        QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
                        QStringLiteral("Audio files (*.wav *.wave *.aiff *.aif *.flac *.ogg *.oga *.opus *.mp3 *.au *.caf);;All files (*)"));
                    addTracks(files);
                    if (m_playlistView) m_playlistView->update();
                },
                [this](int row) { removePlaylistRow(row); },
                [this] { loadPlaylistDialog(); },
                [this] { savePlaylistDialog(); },
                [this] { clearPlaylist(); }, this);
            m_playlistView->setAttribute(Qt::WA_DeleteOnClose, true);
        }
        m_playlistView->show();
        m_playlistView->raise();
        m_playlistView->activateWindow();
    }

    bool isPlaylistFile(const QString &path) const
    {
        const QString suffix = QFileInfo(path).suffix().toLower();
        return suffix == QStringLiteral("m3u") || suffix == QStringLiteral("m3u8")
            || suffix == QStringLiteral("pls") || suffix == QStringLiteral("asx");
    }

    bool appendPlaylistEntry(const QString &baseDirectory, const QString &entry, const QString &title = {})
    {
        QString value = entry.trimmed();
        if (value.isEmpty() || value.startsWith(QLatin1Char('#')))
            return false;
        const QUrl url(value);
        QString resolved;
        if (url.isValid() && !url.scheme().isEmpty()) {
            if (!url.isLocalFile()) return false;
            resolved = url.toLocalFile();
        } else {
            resolved = QDir::isAbsolutePath(value) ? value : QDir(baseDirectory).absoluteFilePath(value);
        }
        const int oldCount = static_cast<int>(m_playlist.size());
        if (!addTrack(resolved) || static_cast<int>(m_playlist.size()) == oldCount)
            return false;
        if (!title.trimmed().isEmpty()) {
            Track &track = m_playlist.back();
            track.title = title.trimmed();
            track.metadata.insert(QStringLiteral("title"), track.title);
        }
        return true;
    }

    bool loadPlaylistFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return false;
        const QString suffix = QFileInfo(path).suffix().toLower();
        const QString baseDirectory = QFileInfo(path).absolutePath();
        bool added = false;

        if (suffix == QStringLiteral("m3u") || suffix == QStringLiteral("m3u8")) {
            QTextStream stream(&file);
            stream.setEncoding(QStringConverter::Utf8);
            QString pendingTitle;
            while (!stream.atEnd()) {
                const QString line = stream.readLine().trimmed();
                if (line.startsWith(QStringLiteral("#EXTINF:"))) {
                    const qsizetype comma = line.indexOf(QLatin1Char(','));
                    pendingTitle = comma >= 0 ? line.mid(comma + 1).trimmed() : QString();
                } else if (!line.isEmpty() && !line.startsWith(QLatin1Char('#'))) {
                    added = appendPlaylistEntry(baseDirectory, line, pendingTitle) || added;
                    pendingTitle.clear();
                }
            }
        } else if (suffix == QStringLiteral("pls")) {
            QMap<int, QString> files;
            QMap<int, QString> titles;
            QTextStream stream(&file);
            stream.setEncoding(QStringConverter::Utf8);
            const QRegularExpression fileExpression(QStringLiteral("^File([0-9]+)=(.*)$"), QRegularExpression::CaseInsensitiveOption);
            const QRegularExpression titleExpression(QStringLiteral("^Title([0-9]+)=(.*)$"), QRegularExpression::CaseInsensitiveOption);
            while (!stream.atEnd()) {
                const QString line = stream.readLine().trimmed();
                auto match = fileExpression.match(line);
                if (match.hasMatch()) { files.insert(match.captured(1).toInt(), match.captured(2)); continue; }
                match = titleExpression.match(line);
                if (match.hasMatch()) titles.insert(match.captured(1).toInt(), match.captured(2));
            }
            for (auto it = files.cbegin(); it != files.cend(); ++it)
                added = appendPlaylistEntry(baseDirectory, it.value(), titles.value(it.key())) || added;
        } else if (suffix == QStringLiteral("asx")) {
            QXmlStreamReader xml(&file);
            while (!xml.atEnd()) {
                xml.readNext();
                if (xml.isStartElement() && xml.name().compare(QLatin1String("ref"), Qt::CaseInsensitive) == 0) {
                    const QString href = xml.attributes().value(QLatin1String("href")).toString();
                    if (!href.isEmpty()) added = appendPlaylistEntry(baseDirectory, href) || added;
                }
            }
            if (xml.hasError()) return false;
        }

        if (added) {
            if (m_playlistView) m_playlistView->update();
            if (m_classicView) m_classicView->update();
        }
        return added;
    }

    void loadPlaylistDialog()
    {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Load Winamp playlist"),
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
            QStringLiteral("Playlists (*.m3u *.m3u8 *.pls *.asx);;All files (*)"));
        if (!path.isEmpty() && !loadPlaylistFile(path))
            QMessageBox::warning(this, QStringLiteral("Playlist load failed"), QStringLiteral("No playable local entries were found in the playlist."));
    }

    void savePlaylistFile(const QString &path)
    {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, QStringLiteral("Playlist save failed"), file.errorString());
            return;
        }
        QTextStream stream(&file);
        stream.setEncoding(QStringConverter::Utf8);
        stream << "#EXTM3U\n";
        for (const Track &track : m_playlist) {
            const QString title = track.title.isEmpty() ? QFileInfo(track.path).fileName() : track.title;
            const qint64 seconds = track.durationMs >= 0 ? track.durationMs / 1000 : -1;
            stream << "#EXTINF:" << seconds << "," << title << "\n";
            stream << QDir::toNativeSeparators(track.path) << "\n";
        }
        stream.flush();
        if (stream.status() != QTextStream::Ok || !file.commit())
            QMessageBox::warning(this, QStringLiteral("Playlist save failed"), file.errorString());
    }

    void savePlaylistDialog()
    {
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save Winamp playlist"),
            QDir::home().filePath(QStringLiteral("Playlist.m3u8")),
            QStringLiteral("UTF-8 M3U playlist (*.m3u8);;M3U playlist (*.m3u);;All files (*)"));
        if (!path.isEmpty()) savePlaylistFile(path);
    }

    void clearPlaylist()
    {
        if (m_isPlaying || m_isPaused) stop();
        m_playlist.clear();
        m_currentRow = -1;
        m_currentTitle.clear();
        m_currentPath.clear();
        m_currentMetadata.clear();
        m_currentDuration = 0;
        m_durationMs = 0;
        if (m_playlistView) m_playlistView->update();
        if (m_classicView) m_classicView->update();
    }
    void removePlaylistRow(int row)
    {
        if (row < 0 || row >= static_cast<int>(m_playlist.size())) return;
        const bool removedCurrent = (row == m_currentRow);
        if (removedCurrent && (m_isPlaying || m_isPaused)) stop();
        m_playlist.erase(m_playlist.begin() + row);
        if (removedCurrent) {
            m_currentTitle.clear();
            m_currentPath.clear();
            m_currentMetadata.clear();
            m_currentDuration = 0;
            m_durationMs = 0;
            m_isPlaying = false;
            m_isPaused = false;
            m_currentRow = m_playlist.empty() ? -1 : std::min(row, static_cast<int>(m_playlist.size()) - 1);
        } else if (m_currentRow > row) {
            --m_currentRow;
        }
        if (m_playlistView) m_playlistView->update();
        if (m_classicView) m_classicView->update();
    }

    bool close() override { QMainWindow::close(); return true; }
    bool minimize() override { showMinimized(); return true; }
    bool maximize() override { isMaximized() ? showNormal() : showMaximized(); return true; }

    int playlistRowCount() const override { return static_cast<int>(m_playlist.size()); }
    QString playlistRowText(int row) const override
    {
        return row >= 0 && row < playlistRowCount() ? m_playlist[static_cast<size_t>(row)].title : QString();
    }
    qint64 playlistRowDurationMs(int row) const override
    {
        return row >= 0 && row < playlistRowCount() ? m_playlist[static_cast<size_t>(row)].durationMs : 0;
    }
    int playlistCurrentRow() const override { return m_currentRow; }
    void playlistSetCurrentRow(int row) override
    {
        if (row >= 0 && row < playlistRowCount()) m_currentRow = row;
    }
    void playlistPlayRow(int row) override { playRow(row); }
    void mlPlayTracks(const QList<QString> &paths, int startRow, bool enqueueOnly) override
    {
        const int firstNew = static_cast<int>(m_playlist.size());
        for (const QString &path : paths) addTrack(path);
        const int afterAdd = static_cast<int>(m_playlist.size());
        if (!enqueueOnly && afterAdd > firstNew)
            playRow(std::clamp(firstNew + startRow, firstNew, afterAdd - 1));
    }

    QList<MlArtistRow> mlArtists() const override
    {
        struct ArtistAggregate { QString label; QSet<QString> albums; int tracks = 0; };
        QMap<QString, ArtistAggregate> grouped;
        for (const NativeMediaLibrary::Track &track : m_library.tracks()) {
            const QString key = track.artist.toCaseFolded();
            auto &entry = grouped[key];
            if (entry.label.isEmpty()) entry.label = track.artist;
            entry.albums.insert(track.album.toCaseFolded());
            ++entry.tracks;
        }
        QList<MlArtistRow> result;
        for (auto it = grouped.cbegin(); it != grouped.cend(); ++it)
            result.append(MlArtistRow{it.value().label, static_cast<int>(it.value().albums.size()), it.value().tracks});
        std::sort(result.begin(), result.end(), [](const MlArtistRow &a, const MlArtistRow &b) {
            return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
        });
        return result;
    }

    QList<MlAlbumRow> mlAlbums(const QString &artist) const override
    {
        struct AlbumAggregate { QString label; int year = 0; int count = 0; };
        QMap<QString, AlbumAggregate> grouped;
        for (const NativeMediaLibrary::Track &track : m_library.tracks()) {
            if (!artist.isEmpty() && QString::compare(track.artist, artist, Qt::CaseInsensitive) != 0)
                continue;
            const QString key = track.album.toCaseFolded();
            auto &entry = grouped[key];
            if (entry.label.isEmpty()) entry.label = track.album;
            if (entry.year == 0) entry.year = track.year;
            ++entry.count;
        }
        QList<MlAlbumRow> result;
        for (auto it = grouped.cbegin(); it != grouped.cend(); ++it)
            result.append(MlAlbumRow{it.value().label, it.value().year, it.value().count});
        std::sort(result.begin(), result.end(), [](const MlAlbumRow &a, const MlAlbumRow &b) {
            return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
        });
        return result;
    }

    QList<MlTrackRow> mlTracks(const QString &artist, const QString &album) const override
    {
        QList<MlTrackRow> result;
        for (const NativeMediaLibrary::Track &track : m_library.tracks()) {
            if (!artist.isEmpty() && QString::compare(track.artist, artist, Qt::CaseInsensitive) != 0) continue;
            if (!album.isEmpty() && QString::compare(track.album, album, Qt::CaseInsensitive) != 0) continue;
            result.append(toMlTrackRow(track));
        }
        return result;
    }

    int mlTotalTracks() const override { return m_library.trackCount(); }

    QList<MlFilterRow> mlFilterValues(const QString &field, const QString &countField,
                                      const QList<QPair<QString, QString>> &equals) const override
    {
        const auto valueFor = [](const NativeMediaLibrary::Track &track, const QString &name) {
            const QString key = name.trimmed().toLower();
            if (key == QStringLiteral("artist") || key == QStringLiteral("albumartist")) return track.artist;
            if (key == QStringLiteral("album")) return track.album;
            if (key == QStringLiteral("genre")) return track.genre;
            if (key == QStringLiteral("year")) return track.year > 0 ? QString::number(track.year) : QString();
            if (key == QStringLiteral("title")) return track.title;
            return QString();
        };
        QMap<QString, QSet<QString>> grouped;
        QMap<QString, QString> labels;
        for (const auto &track : m_library.query(equals)) {
            const QString value = valueFor(track, field);
            if (value.isEmpty()) continue;
            const QString key = value.toCaseFolded();
            labels.insert(key, value);
            const QString countValue = countField.isEmpty() ? track.path : valueFor(track, countField);
            grouped[key].insert(countValue.isEmpty() ? track.path : countValue.toCaseFolded());
        }
        QList<MlFilterRow> result;
        for (auto it = grouped.cbegin(); it != grouped.cend(); ++it)
            result.append(MlFilterRow{labels.value(it.key()), static_cast<int>(it.value().size())});
        return result;
    }

    QList<MlTrackRow> mlTracksQuery(const QList<QPair<QString, QString>> &equals, int smartView) const override
    {
        QList<MlTrackRow> result;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const NativeMediaLibrary::Track &track : m_library.query(equals)) {
            const PlayStat stats = m_playStats.value(track.path);
            bool include = false;
            switch (smartView) {
            case MlViewAll: include = true; break;
            case MlViewRecentlyAdded: include = track.indexedAtMs >= now - 3LL * 24 * 60 * 60 * 1000; break;
            case MlViewMostPlayed: include = stats.count > 0; break;
            case MlViewRecentlyPlayed: include = stats.lastPlayedMs >= now - 14LL * 24 * 60 * 60 * 1000; break;
            case MlViewNeverPlayed: include = stats.count == 0; break;
            case MlViewVideo:
            case MlViewTopRated: include = false; break;
            default: include = false; break;
            }
            if (include) result.append(toMlTrackRow(track));
        }
        return result;
    }

    int libraryRowCount(const QString &parent) const override
    {
        return libraryChildren(parent).size();
    }

    QString libraryRowLabel(const QString &parent, int row) const override
    {
        const QStringList children = libraryChildren(parent);
        return row >= 0 && row < children.size() ? QFileInfo(children.at(row)).fileName() : QString();
    }

    QString libraryRowPath(const QString &parent, int row) const override
    {
        const QStringList children = libraryChildren(parent);
        return row >= 0 && row < children.size() ? children.at(row) : QString();
    }

    bool libraryRowHasChildren(const QString &parent, int row) const override
    {
        const QString path = libraryRowPath(parent, row);
        return !path.isEmpty() && QFileInfo(path).isDir() && !libraryChildren(path).isEmpty();
    }

    bool showSystemMenu(QWidget *embedder = nullptr) override
    {
        QMenu menu(embedder ? embedder : this);
        QAction *rescan = menu.addAction(QStringLiteral("Rescan Media Library"));
        QAction *folders = menu.addAction(QStringLiteral("Media Library Folders..."));
        QAction *addFolder = menu.addAction(QStringLiteral("Add Music Folder..."));
        menu.addSeparator();
        QAction *load = menu.addAction(QStringLiteral("Load Playlist..."));
        QAction *save = menu.addAction(QStringLiteral("Save Playlist..."));
        menu.addSeparator();
        QAction *selectDsp = menu.addAction(QStringLiteral("Select Native DSP Plugin..."));
        QAction *selectVis = menu.addAction(QStringLiteral("Select Native Visualization Plugin..."));
        QAction *configureVis = menu.addAction(QStringLiteral("Configure Native Visualization Plugin"));
        QAction *stopVis = menu.addAction(QStringLiteral("Stop Native Visualization Plugin"));
        configureVis->setEnabled(m_visPlugin.isActive());
        stopVis->setEnabled(m_visPlugin.isActive());
        QAction *configureDsp = menu.addAction(QStringLiteral("Configure Native DSP Plugin"));
        QAction *disableDsp = menu.addAction(QStringLiteral("Disable Native DSP Plugin"));
        configureDsp->setEnabled(m_dspPlugin.isActive());
        disableDsp->setEnabled(m_dspPlugin.isActive());
        QAction *loadGeneral = menu.addAction(QStringLiteral("Load Native General Plugin..."));
        QAction *configureGeneral = menu.addAction(QStringLiteral("Configure Native General Plugin..."));
        QAction *unloadGeneral = menu.addAction(QStringLiteral("Unload Native General Plugin..."));
        configureGeneral->setEnabled(!m_generalPlugins.empty());
        unloadGeneral->setEnabled(!m_generalPlugins.empty());
        QAction *exit = menu.addAction(QStringLiteral("Exit Winamp"));
        QAction *chosen = menu.exec((embedder ? embedder : this)->mapToGlobal(QPoint(8, 18)));
        if (chosen == rescan) restartLibraryScan();
        else if (chosen == folders) mlShowPreferences();
        else if (chosen == addFolder) addLibraryRootDialog();
        else if (chosen == load) loadPlaylistDialog();
        else if (chosen == save) savePlaylistDialog();
        else if (chosen == selectDsp) chooseDspPlugin();
        else if (chosen == configureDsp) m_dspPlugin.configure();
        else if (chosen == disableDsp) loadDspPlugin(QString(), 0, nullptr);
        else if (chosen == selectVis) chooseVisualizationPlugin();
        else if (chosen == configureVis) configureVisualizationPlugin();
        else if (chosen == stopVis) loadVisualizationPlugin(QString(), 0, nullptr);
        else if (chosen == loadGeneral) chooseGeneralPlugin();
        else if (chosen == configureGeneral) configureGeneralPlugin();
        else if (chosen == unloadGeneral) unloadGeneralPlugin();
        else if (chosen == exit) close();
        return true;
    }

    void mlShowPreferences() override
    {
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("Media Library Folders"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *list = new QListWidget(&dialog);
        list->addItems(m_libraryRoots);
        layout->addWidget(list);
        auto *buttons = new QHBoxLayout;
        auto *add = new QPushButton(QStringLiteral("Add Folder..."), &dialog);
        auto *remove = new QPushButton(QStringLiteral("Remove"), &dialog);
        buttons->addWidget(add);
        buttons->addWidget(remove);
        buttons->addStretch();
        layout->addLayout(buttons);
        auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(box);
        connect(add, &QPushButton::clicked, &dialog, [&] {
            const QString folder = QFileDialog::getExistingDirectory(&dialog, QStringLiteral("Add Media Library Folder"),
                QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
            if (folder.isEmpty()) return;
            const QString canonical = QFileInfo(folder).canonicalFilePath();
            const QString path = canonical.isEmpty() ? QFileInfo(folder).absoluteFilePath() : canonical;
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->text() == path) return;
            list->addItem(path);
        });
        connect(remove, &QPushButton::clicked, &dialog, [&] { delete list->takeItem(list->currentRow()); });
        connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        m_libraryRoots.clear();
        for (int i = 0; i < list->count(); ++i)
            m_libraryRoots.append(list->item(i)->text());
        savePreferences();
        restartLibraryScan();
    }

private:
    using GetInputModule = In_Module *(WINAMP_PLUGIN_CALL *)(void);
    using GetOutputModule = Out_Module *(WINAMP_PLUGIN_CALL *)(void);
    using SetHostCallbacks = int (WINAMP_PLUGIN_CALL *)(const winamp_native_host_callbacks_v1 *);
    using GetMetadata = int (WINAMP_PLUGIN_CALL *)(const char *, const char *, char *, size_t);

    static bool isLibraryAudioPath(const QString &path)
    {
        static const QStringList extensions = {
            QStringLiteral("wav"), QStringLiteral("wave"), QStringLiteral("aiff"), QStringLiteral("aif"),
            QStringLiteral("aifc"), QStringLiteral("au"), QStringLiteral("snd"), QStringLiteral("flac"),
            QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("caf"),
            QStringLiteral("w64"), QStringLiteral("rf64"), QStringLiteral("voc"), QStringLiteral("svx"),
            QStringLiteral("ircam"), QStringLiteral("mat"), QStringLiteral("paf"), QStringLiteral("htk"),
            QStringLiteral("sds"), QStringLiteral("avr"), QStringLiteral("sd2"), QStringLiteral("xi"),
            QStringLiteral("mp3")
        };
        return extensions.contains(QFileInfo(path).suffix().toLower());
    }

    static MlTrackRow toMlTrackRow(const NativeMediaLibrary::Track &track)
    {
        MlTrackRow row;
        row.artist = track.artist;
        row.album = track.album;
        row.title = track.title;
        row.genre = track.genre;
        row.track = track.trackNumber;
        row.year = track.year;
        row.lengthMs = track.lengthMs;
        row.path = track.path;
        return row;
    }

    QStringList libraryChildren(const QString &parent) const
    {
        if (parent.isEmpty()) {
            QStringList roots;
            for (const QString &root : m_libraryRoots)
                if (QFileInfo(root).isDir()) roots.append(root);
            return roots;
        }
        const QFileInfo parentInfo(parent);
        if (!parentInfo.isDir()) return {};
        const QDir directory(parent);
        const QFileInfoList entries = directory.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable | QDir::NoSymLinks,
            QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
        QStringList result;
        for (const QFileInfo &entry : entries) {
            if (entry.isDir() || isLibraryAudioPath(entry.filePath()))
                result.append(entry.absoluteFilePath());
        }
        return result;
    }

    void restartLibraryScan()
    {
        if (!m_getMetadata || m_libraryRoots.isEmpty()) {
            m_library.stop();
            return;
        }
        const auto reader = [this](const QString &path, const QString &field) -> QString {
            const GetMetadata getter = m_getMetadata;
            if (!getter) return {};
            const QByteArray encodedPath = QFile::encodeName(path);
            const QByteArray encodedField = field.toUtf8();
            char value[2048] = {};
            const int status = getter(encodedPath.constData(), encodedField.constData(), value, sizeof(value));
            return status == 1 ? QString::fromUtf8(value).trimmed() : QString();
        };
        try {
            m_library.startScan(m_libraryRoots, reader, [this](int count) {
                QMetaObject::invokeMethod(this, [this, count] {
                    m_libraryIndexedCount = count;
                    if (m_classicView) m_classicView->update();
                    if (QWidget *view = m_skin.widget()) view->update();
                }, Qt::QueuedConnection);
            });
        } catch (...) {
            m_libraryIndexedCount = m_library.trackCount();
        }
    }

    void addLibraryRootDialog()
    {
        const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Add Media Library Folder"),
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
        if (folder.isEmpty()) return;
        const QString canonical = QFileInfo(folder).canonicalFilePath();
        const QString path = canonical.isEmpty() ? QFileInfo(folder).absoluteFilePath() : canonical;
        for (const QString &root : m_libraryRoots)
            if (root == path) return;
        m_libraryRoots.append(path);
        savePreferences();
        restartLibraryScan();
    }

    static WinampNativePlayer *s_callbackTarget;

    struct BiquadCoefficients { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };
    struct BiquadState { double z1 = 0.0, z2 = 0.0; };

    static int eqBandIndex(const QString &param)
    {
        if (param.compare(QStringLiteral("preamp"), Qt::CaseInsensitive) == 0) return 0;
        bool ok = false;
        const int band = param.toInt(&ok);
        return ok && band >= 1 && band <= 10 ? band : -1;
    }

    void resetEqState()
    {
        m_eqResetPending.store(true, std::memory_order_release);
    }

    static int WINAMP_PLUGIN_CALL dspIsActiveCallback()
    {
        if (!s_callbackTarget)
            return 0;
        return (s_callbackTarget->m_eqEnabled.load(std::memory_order_relaxed)
                || s_callbackTarget->m_dspPlugin.isActive()) ? 1 : 0;
    }

    static int WINAMP_PLUGIN_CALL dspSamplesCallback(short int *samples, int frames, int bits, int channels, int sampleRate)
    {
        if (!s_callbackTarget)
            return frames;
        int processedFrames = frames;
        if (s_callbackTarget->m_eqEnabled.load(std::memory_order_relaxed))
            processedFrames = s_callbackTarget->processEq(samples, processedFrames, bits, channels, sampleRate);
        if (s_callbackTarget->m_dspPlugin.isActive())
            processedFrames = s_callbackTarget->m_dspPlugin.process(samples, processedFrames, bits, channels, sampleRate);
        return processedFrames;
    }

    int processEq(short int *samples, int frames, int bits, int channels, int sampleRate)
    {
        if (!samples || frames <= 0 || bits != 16 || channels <= 0 || channels > 8 || sampleRate <= 0)
            return frames;

        static constexpr double frequencies[10] = {60.0, 170.0, 310.0, 600.0, 1000.0, 3000.0, 6000.0, 12000.0, 14000.0, 16000.0};
        if (m_eqResetPending.exchange(false, std::memory_order_acq_rel)) {
            for (auto &band : m_eqState)
                for (auto &channel : band) channel = {};
        }
        std::array<BiquadCoefficients, 10> coefficients = {};
        const int preampValue = m_eqBands[0].load(std::memory_order_relaxed);
        const double preampDb = (31.0 - preampValue) * (12.0 / 31.0);
        const double preampGain = std::pow(10.0, preampDb / 20.0);

        for (int band = 0; band < 10; ++band) {
            const double frequency = frequencies[band];
            if (frequency >= sampleRate * 0.48) continue;
            const int value = m_eqBands[static_cast<size_t>(band + 1)].load(std::memory_order_relaxed);
            const double gainDb = (31.0 - value) * (12.0 / 31.0);
            const double amplitude = std::pow(10.0, gainDb / 40.0);
            const double omega = 2.0 * 3.14159265358979323846 * frequency / sampleRate;
            const double cosine = std::cos(omega);
            const double alpha = std::sin(omega) / 2.0;
            const double a0 = 1.0 + alpha / amplitude;
            BiquadCoefficients &c = coefficients[static_cast<size_t>(band)];
            c.b0 = (1.0 + alpha * amplitude) / a0;
            c.b1 = (-2.0 * cosine) / a0;
            c.b2 = (1.0 - alpha * amplitude) / a0;
            c.a1 = (-2.0 * cosine) / a0;
            c.a2 = (1.0 - alpha / amplitude) / a0;
        }

        for (int frame = 0; frame < frames; ++frame) {
            for (int channel = 0; channel < channels; ++channel) {
                const size_t index = static_cast<size_t>(frame) * static_cast<size_t>(channels) + static_cast<size_t>(channel);
                double sample = static_cast<double>(samples[index]) * preampGain;
                for (int band = 0; band < 10; ++band) {
                    const BiquadCoefficients &c = coefficients[static_cast<size_t>(band)];
                    if (c.b0 == 1.0 && c.b1 == 0.0 && c.b2 == 0.0 && c.a1 == 0.0 && c.a2 == 0.0)
                        continue;
                    BiquadState &state = m_eqState[static_cast<size_t>(band)][static_cast<size_t>(channel)];
                    const double output = c.b0 * sample + state.z1;
                    state.z1 = c.b1 * sample - c.a1 * output + state.z2;
                    state.z2 = c.b2 * sample - c.a2 * output;
                    sample = output;
                }
                samples[index] = static_cast<short int>(std::clamp(sample, -32768.0, 32767.0));
            }
        }
        return frames;
    }

    static void WINAMP_PLUGIN_CALL inputEofCallback(void *context)
    {
        auto *self = static_cast<WinampNativePlayer *>(context);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self] {
            self->m_isPlaying = false;
            self->m_isPaused = false;
            if (self->m_selfTestMode) {
                self->m_visualization.refresh();
                self->m_selfTestPassed = true;
                QCoreApplication::quit();
                return;
            }
            self->next();
            if (QWidget *view = self->m_skin.widget()) view->update();
        }, Qt::QueuedConnection);
    }

    static void WINAMP_PLUGIN_CALL setInfoCallback(int bitrate, int sampleRateKHz, int stereo, int)
    {
        if (!s_callbackTarget) return;
        s_callbackTarget->m_bitrate = std::max(0, bitrate);
        s_callbackTarget->m_sampleRate = std::max(0, sampleRateKHz) * 1000;
        s_callbackTarget->m_channels = stereo ? 2 : 1;
    }

    static void WINAMP_PLUGIN_CALL setVisualInfoCallback(int sampleRate, int channels)
    {
        if (!s_callbackTarget) return;
        s_callbackTarget->m_sampleRate = std::max(0, sampleRate);
        s_callbackTarget->m_channels = std::max(0, channels);
        s_callbackTarget->m_visPlugin.setAudioInfo(s_callbackTarget->m_sampleRate, s_callbackTarget->m_channels);
    }

    static void WINAMP_PLUGIN_CALL visualInitCallback(int, int) {}
    static void WINAMP_PLUGIN_CALL visualDeinitCallback()
    {
        if (s_callbackTarget)
            s_callbackTarget->m_visualization.clear();
    }
    static void WINAMP_PLUGIN_CALL saPcmCallback(void *pcm, int channels, int bits, int)
    {
        if (s_callbackTarget)
            s_callbackTarget->m_visualization.submitPcm(pcm, channels, bits);
    }
    static void WINAMP_PLUGIN_CALL vsaPcmCallback(void *, int, int, int) {}

    QString defaultClassicSkinDirectory() const
    {
        QStringList candidates;
#ifdef WINAMP_CLASSIC_DEFAULT_SKIN_DIR
        candidates << QString::fromLocal8Bit(WINAMP_CLASSIC_DEFAULT_SKIN_DIR);
#endif
        const QString appDir = QCoreApplication::applicationDirPath();
        candidates << QDir(appDir).absoluteFilePath(QStringLiteral("../share/winamp/classic"))
                   << QDir(appDir).absoluteFilePath(QStringLiteral("../Resources/classic"))
                   << QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/classic");
        for (const QString &candidate : candidates) {
            if (QFileInfo::exists(QDir(candidate).filePath(QStringLiteral("MAIN.BMP"))))
                return candidate;
        }
        return {};
    }
    QStringList pluginDirectories() const
    {
        QStringList dirs;
        const QString env = qEnvironmentVariable("WINAMP_PLUGIN_DIR");
        if (!env.isEmpty()) dirs.append(env);
        const QString appDir = QCoreApplication::applicationDirPath();
        dirs << appDir
             << QDir(appDir).absoluteFilePath(QStringLiteral("../Frameworks/winamp/plugins"))
             << QDir(appDir).absoluteFilePath(QStringLiteral("../lib/winamp/plugins"))
             << QDir(appDir).absoluteFilePath(QStringLiteral("../lib64/winamp/plugins"));
        dirs.removeDuplicates();
        return dirs;
    }

    QString findPlugin(const QString &baseName) const
    {
        const QStringList dirs = pluginDirectories();
        for (const QString &dirPath : dirs) {
            const QDir dir(dirPath);
            if (!dir.exists()) continue;
            const QFileInfoList entries = dir.entryInfoList({baseName + QStringLiteral("*")}, QDir::Files, QDir::Name);
            for (const QFileInfo &entry : entries) {
                if (QLibrary::isLibrary(entry.absoluteFilePath()))
                    return entry.absoluteFilePath();
            }
        }
        return {};
    }

    bool loadNativePlugins(QString *error)
    {
        const QString inputPath = findPlugin(QStringLiteral("in_sndfile"));
        const QString outputPath = findPlugin(QStringLiteral("out_sdl3"));
        if (inputPath.isEmpty() || outputPath.isEmpty()) {
            if (error) *error = QStringLiteral("Native plugins not found. Expected in_sndfile and out_sdl3 in WINAMP_PLUGIN_DIR or beside the player.");
            return false;
        }

        char loaderError[512] = {};
        const QByteArray outputEncoded = QFile::encodeName(outputPath);
        if (winamp_native_module_open(outputEncoded.constData(), &m_outputHandle, loaderError, sizeof(loaderError)) != 0) {
            if (error) *error = QString::fromLocal8Bit(loaderError);
            return false;
        }
        const QByteArray inputEncoded = QFile::encodeName(inputPath);
        if (winamp_native_module_open(inputEncoded.constData(), &m_inputHandle, loaderError, sizeof(loaderError)) != 0) {
            if (error) *error = QString::fromLocal8Bit(loaderError);
            return false;
        }

        auto getOutput = reinterpret_cast<GetOutputModule>(winamp_native_module_symbol(m_outputHandle, "winampGetOutModule", loaderError, sizeof(loaderError)));
        auto getInput = reinterpret_cast<GetInputModule>(winamp_native_module_symbol(m_inputHandle, "winampGetInModule2", loaderError, sizeof(loaderError)));
        m_setHostCallbacks = reinterpret_cast<SetHostCallbacks>(winamp_native_module_symbol(m_inputHandle, "winampNativeSetHostCallbacksV1", loaderError, sizeof(loaderError)));
        m_getMetadata = reinterpret_cast<GetMetadata>(winamp_native_module_symbol(m_inputHandle, "winampNativeGetMetadataV1", loaderError, sizeof(loaderError)));
        if (!getOutput || !getInput || !m_setHostCallbacks || !m_getMetadata) {
            if (error) *error = QString::fromLocal8Bit(loaderError[0] ? loaderError : "Native plugins have an incomplete Winamp ABI.");
            return false;
        }

        m_output = getOutput();
        m_input = getInput();
        if (!m_output || !m_input || m_output->version != OUT_VER || m_input->version != IN_VER_RET) {
            if (error) *error = QStringLiteral("Native plugins report an incompatible Winamp module ABI version.");
            return false;
        }
        m_output->Init();
        m_outputInitialized = true;
        return true;
    }

    qtWasabi::Skin m_skin;
    QPointer<ClassicSkinView> m_classicView;
    QPointer<ClassicEqualizerView> m_equalizerView;
    QPointer<ClassicPlaylistView> m_playlistView;
    QTimer m_refreshTimer;
    winamp_native_module *m_inputHandle = nullptr;
    winamp_native_module *m_outputHandle = nullptr;
    In_Module *m_input = nullptr;
    Out_Module *m_output = nullptr;
    SetHostCallbacks m_setHostCallbacks = nullptr;
    GetMetadata m_getMetadata = nullptr;
    NativeMediaLibrary m_library;
    NativeVisualization m_visualization;
    struct LoadedGeneralPlugin { QString path; std::unique_ptr<NativeGeneralPlugin> plugin; };
    NativeDspPlugin m_dspPlugin;
    NativeVisPlugin m_visPlugin;
    QString m_visPluginPath;
    int m_visModuleIndex = 0;
    std::vector<LoadedGeneralPlugin> m_generalPlugins;
    QString m_dspPluginPath;
    int m_dspModuleIndex = 0;
    QStringList m_libraryRoots;
    QHash<QString, PlayStat> m_playStats;
    int m_libraryIndexedCount = 0;
    std::vector<Track> m_playlist;
    int m_currentRow = -1;
    bool m_inputInitialized = false;
    bool m_outputInitialized = false;
    bool m_isPlaying = false;
    bool m_isPaused = false;
    int m_volume = 100;
    bool m_shuffle = false;
    bool m_repeat = false;
    int m_pan = 0;
    std::atomic<bool> m_eqEnabled{false};
    std::atomic<bool> m_eqResetPending{true};
    std::array<std::atomic<int>, 11> m_eqBands{};
    std::array<std::array<BiquadState, 8>, 10> m_eqState{};
    int m_bitrate = 0;
    int m_sampleRate = 0;
    int m_channels = 0;
    qint64 m_durationMs = 0;
    QString m_currentTitle;
    QString m_currentPath;
    QString m_lastSkinPath;
    QStringList m_restorePlaylistPaths;
    int m_savedCurrentRow = 0;
    bool m_preferencesSaved = false;
    bool m_selfTestMode = false;
    bool m_selfTestRequireDsp = false;
    bool m_selfTestRequireVis = false;
    bool m_selfTestPassed = false;
    QHash<QString, QString> m_currentMetadata;
    qint64 m_currentDuration = 0;
};

WinampNativePlayer *WinampNativePlayer::s_callbackTarget = nullptr;

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Winamp"));
    QCoreApplication::setOrganizationName(QStringLiteral("Nullsoft"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Native Winamp player using the original input/output module ABI and Wasabi/Maki skins"));
    parser.addHelpOption();
    QCommandLineOption skinOption({QStringLiteral("s"), QStringLiteral("skin")}, QStringLiteral("Classic .wsz/.zip or Modern .wal skin"), QStringLiteral("path"));
    QCommandLineOption selfTestOption(QStringLiteral("self-test"), QStringLiteral("Run one supplied track to EOF and exit with a test result."));
    QCommandLineOption dspPluginOption(QStringLiteral("dsp-plugin"), QStringLiteral("Load a native Winamp DSP .so/.dylib module."), QStringLiteral("path"));
    QCommandLineOption dspModuleOption(QStringLiteral("dsp-module"), QStringLiteral("DSP module index within the native plugin."), QStringLiteral("index"), QStringLiteral("0"));
    QCommandLineOption visPluginOption(QStringLiteral("vis-plugin"), QStringLiteral("Load a native Winamp visualization .so/.dylib module."), QStringLiteral("path"));
    QCommandLineOption visModuleOption(QStringLiteral("vis-module"), QStringLiteral("Visualization module index within the native plugin."), QStringLiteral("index"), QStringLiteral("0"));
    parser.addOption(skinOption);
    parser.addOption(selfTestOption);
    parser.addOption(dspPluginOption);
    parser.addOption(dspModuleOption);
    parser.addOption(visPluginOption);
    parser.addOption(visModuleOption);
    parser.addPositionalArgument(QStringLiteral("audio"), QStringLiteral("Audio files to add to the playlist"), QStringLiteral("[audio ...]"));
    parser.process(app);

    WinampNativePlayer player;
    const bool selfTestMode = parser.isSet(selfTestOption);
    player.setSelfTestMode(selfTestMode);
    player.setSelfTestRequireDsp(parser.isSet(dspPluginOption));
    player.setSelfTestRequireVis(parser.isSet(visPluginOption));
    QString error;
    if (!player.initialize(&error)) {
        QMessageBox::critical(nullptr, QStringLiteral("Winamp startup failed"), error);
        return 1;
    }
    if (parser.isSet(dspPluginOption)) {
        bool validIndex = false;
        const int moduleIndex = parser.value(dspModuleOption).toInt(&validIndex);
        if (!validIndex || moduleIndex < 0 || !player.loadDspPlugin(parser.value(dspPluginOption), moduleIndex, &error)) {
            if (error.isEmpty()) error = QStringLiteral("The DSP module index must be a non-negative integer.");
            QMessageBox::critical(nullptr, QStringLiteral("DSP plugin load failed"), error);
            return 1;
        }
    }

    QString skinPath = parser.value(skinOption);
    if (skinPath.isEmpty())
        skinPath = qEnvironmentVariable("WINAMP_SKIN");
    if (skinPath.isEmpty() && !player.lastSkinPath().isEmpty() && QFileInfo::exists(player.lastSkinPath()))
        skinPath = player.lastSkinPath();
    if (!player.loadSkin(skinPath, &error)) {
        QMessageBox::critical(nullptr, QStringLiteral("Skin load failed"), error);
        return 1;
    }
    player.loadGeneralPluginsFromDirectories();
    player.addTracks(parser.positionalArguments());
    player.show();
    if (parser.isSet(visPluginOption)) {
        bool validIndex = false;
        const int moduleIndex = parser.value(visModuleOption).toInt(&validIndex);
        if (!validIndex || moduleIndex < 0 || !player.loadVisualizationPlugin(parser.value(visPluginOption), moduleIndex, &error)) {
            if (error.isEmpty()) error = QStringLiteral("The visualization module index must be a non-negative integer.");
            QMessageBox::critical(&player, QStringLiteral("Visualization plugin load failed"), error);
            return 1;
        }
    } else {
        player.restoreVisualizationPlugin();
    }
    if (player.playlistRowCount() > 0)
        player.playlistPlayRow(std::clamp(player.playlistCurrentRow(), 0, player.playlistRowCount() - 1));
    if (selfTestMode)
        QTimer::singleShot(15000, &app, [&app] { app.exit(3); });
    const int exitCode = app.exec();
    if (selfTestMode)
        return player.selfTestPassed() ? 0 : (exitCode != 0 ? exitCode : 2);
    return exitCode;
}
