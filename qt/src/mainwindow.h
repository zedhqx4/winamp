#pragma once

#include "audioengine.h"

#include <QHash>
#include <memory>
#include <QMainWindow>

class QAction;
class QCloseEvent;
class QKeySequence;
class QPoint;
class QLabel;
class QListWidget;
class QLineEdit;
class QPushButton;
class QSlider;
class SpectrumWidget;

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(std::unique_ptr<PlaybackBackend> backend = {},
                        QWidget *parent = nullptr);
    void openArguments(const QStringList &arguments);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi();
    void buildMenus();
    void restoreSession();
    void saveSession();
    QString sessionPlaylistPath() const;
    void addFiles();
    void addFolder();
    void openLocation();
    void openEqualizer();
    void openPreferences();
    void showKeyboardShortcuts();
    void showAbout();
    void showPlaylistContextMenu(const QPoint &position);
    void applyKeyboardShortcuts();
    void maybeAutoPlayNewTracks(int previousTrackCount);
    void registerShortcut(const QString &id, QAction *action, const QKeySequence &defaultSequence);
    void openPlaylist();
    void savePlaylist();
    void removeSelectedTrack();
    void moveSelectedTrack(int offset);
    void filterPlaylist(const QString &query);
    void refreshPlaylist();
    void updateCurrentTrack(int index, const QUrl &url);
    void updatePosition(qint64 position);
    void updateDuration(qint64 duration);
    void updatePlaybackState(PlaybackBackend::State state);
    void updateRepeatButton(AudioEngine::RepeatMode mode);
    QString formatTime(qint64 milliseconds) const;
    QString formatTrackDetails(const TrackMetadata &metadata) const;
    void updateTrackMetadata(const TrackMetadata &metadata);

    AudioEngine m_engine;
    QAction *m_spectrumAction = nullptr;
    QAction *m_trackDetailsAction = nullptr;
    QHash<QString, QAction *> m_shortcutActions;
    QListWidget *m_playlist = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QLabel *m_trackLabel = nullptr;
    QLabel *m_trackDetailsLabel = nullptr;
    QLabel *m_timeLabel = nullptr;
    QSlider *m_positionSlider = nullptr;
    QSlider *m_volumeSlider = nullptr;
    QPushButton *m_playButton = nullptr;
    QPushButton *m_shuffleButton = nullptr;
    QPushButton *m_repeatButton = nullptr;
    SpectrumWidget *m_spectrumWidget = nullptr;
    bool m_seeking = false;
};
