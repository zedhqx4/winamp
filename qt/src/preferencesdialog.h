#pragma once

#include <QDialog>
#include <QList>
#include <QStringList>

class AudioEngine;
class QCheckBox;
class QComboBox;
class QListWidget;
class QSpinBox;
class QKeySequenceEdit;
class QStackedWidget;
class QSlider;
class QLabel;

class PreferencesDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit PreferencesDialog(AudioEngine *engine, QWidget *parent = nullptr);

signals:
    void keyboardShortcutsChanged();
    void volumeLevelChanged(int volume);
    void interfaceOptionsChanged(bool showSpectrum, bool showTrackDetails);

private:
    void restoreDefaults();

    AudioEngine *m_engine = nullptr;
    QListWidget *m_categories = nullptr;
    QStackedWidget *m_pages = nullptr;
    QComboBox *m_outputDevice = nullptr;
    QSpinBox *m_bufferDuration = nullptr;
    QSlider *m_startupVolume = nullptr;
    QLabel *m_startupVolumeValue = nullptr;
    QCheckBox *m_restoreSession = nullptr;
    QCheckBox *m_showSpectrum = nullptr;
    QCheckBox *m_showTrackDetails = nullptr;
    QListWidget *m_libraryFolders = nullptr;
    QCheckBox *m_autoAddLibraryFolders = nullptr;
    QCheckBox *m_autoPlayOnAdd = nullptr;
    QLabel *m_shortcutStatus = nullptr;
    QList<QKeySequenceEdit *> m_shortcutEditors;
    QStringList m_shortcutIds;
};
