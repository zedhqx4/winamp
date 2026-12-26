#include "preferencesdialog.h"

#include "audioengine.h"

#include <QAbstractItemView>
#include <QAudioDevice>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QKeySequenceEdit>
#include <QKeySequence>
#include <QMediaDevices>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace {
QLabel *description(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QWidget *makeInfoPage(const QString &heading, const QString &body, QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    auto *title = new QLabel(heading, page);
    QFont font = title->font();
    font.setBold(true);
    font.setPointSize(font.pointSize() + 2);
    title->setFont(font);
    layout->addWidget(title);
    layout->addWidget(description(body, page));
    layout->addStretch();
    return page;
}
}

PreferencesDialog::PreferencesDialog(AudioEngine *engine, QWidget *parent)
    : QDialog(parent), m_engine(engine)
{
    setWindowTitle(QStringLiteral("Linamp Preferences"));
    resize(720, 500);
    setModal(true);

    QSettings settings;
    auto *root = new QVBoxLayout(this);
    auto *content = new QHBoxLayout;
    m_categories = new QListWidget(this);
    m_categories->setObjectName(QStringLiteral("preferencesCategories"));
    m_categories->setFixedWidth(155);
    m_categories->setSpacing(2);
    m_pages = new QStackedWidget(this);
    m_pages->setObjectName(QStringLiteral("preferencesPages"));
    content->addWidget(m_categories);
    content->addWidget(m_pages, 1);
    root->addLayout(content, 1);

    const QStringList categoryNames{
        QStringLiteral("General"), QStringLiteral("Audio"),
        QStringLiteral("Playback"), QStringLiteral("Library"),
        QStringLiteral("Interface"), QStringLiteral("Keyboard"),
        QStringLiteral("Components")
    };
    for (const QString &name : categoryNames)
        m_categories->addItem(name);

    // General
    {
        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        auto *group = new QGroupBox(QStringLiteral("Session"), page);
        auto *groupLayout = new QVBoxLayout(group);
        m_restoreSession = new QCheckBox(
            QStringLiteral("Restore the previous playlist and playback settings on startup"), group);
        m_restoreSession->setObjectName(QStringLiteral("restoreSession"));
        m_restoreSession->setChecked(settings.value(
            QStringLiteral("general/restoreLastSession"), true).toBool());
        groupLayout->addWidget(m_restoreSession);
        groupLayout->addWidget(description(
            QStringLiteral("When disabled, Linamp starts with an empty playlist and the default volume. "
                           "The current session is not written when the application closes."), group));
        layout->addWidget(group);
        layout->addWidget(description(
            QStringLiteral("Preferences are stored in the operating system's application settings "
                           "location. Playlist files remain ordinary M3U/M3U8 files."), page));
        layout->addStretch();
        m_pages->addWidget(page);
        connect(m_restoreSession, &QCheckBox::toggled, this, [](bool enabled) {
            QSettings().setValue(QStringLiteral("general/restoreLastSession"), enabled);
        });
    }

    // Audio
    {
        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        auto *form = new QGridLayout;
        form->setColumnStretch(1, 1);
        form->addWidget(new QLabel(QStringLiteral("Output device"), page), 0, 0);
        m_outputDevice = new QComboBox(page);
        m_outputDevice->setObjectName(QStringLiteral("audioOutputDevice"));
        m_outputDevice->addItem(QStringLiteral("System default"), QByteArray());
        const QList<QAudioDevice> devices = QMediaDevices::audioOutputs();
        for (const QAudioDevice &device : devices)
            m_outputDevice->addItem(device.description(), device.id());
        const QByteArray selectedId = m_engine ? m_engine->outputDeviceId() : QByteArray();
        int selectedIndex = 0;
        for (int i = 1; i < m_outputDevice->count(); ++i) {
            if (m_outputDevice->itemData(i).toByteArray() == selectedId
                && !selectedId.isEmpty()) {
                selectedIndex = i;
                break;
            }
        }
        m_outputDevice->setCurrentIndex(selectedIndex);
        form->addWidget(m_outputDevice, 0, 1);

        form->addWidget(new QLabel(QStringLiteral("Output buffer"), page), 1, 0);
        auto *bufferRow = new QWidget(page);
        auto *bufferLayout = new QHBoxLayout(bufferRow);
        bufferLayout->setContentsMargins(0, 0, 0, 0);
        m_bufferDuration = new QSpinBox(bufferRow);
        m_bufferDuration->setObjectName(QStringLiteral("audioBufferDuration"));
        m_bufferDuration->setRange(50, 1000);
        m_bufferDuration->setSingleStep(25);
        m_bufferDuration->setSuffix(QStringLiteral(" ms"));
        m_bufferDuration->setValue(m_engine ? m_engine->outputBufferMs() : 125);
        bufferLayout->addWidget(m_bufferDuration);
        bufferLayout->addWidget(description(
            QStringLiteral("Lower values reduce latency; higher values can improve stability on slower systems."),
            bufferRow), 1);
        form->addWidget(bufferRow, 1, 1);
        layout->addLayout(form);
        layout->addWidget(description(
            QStringLiteral("Changing the output device or buffer briefly restarts playback at the current position."),
            page));
        layout->addStretch();
        m_pages->addWidget(page);

        connect(m_outputDevice, &QComboBox::currentIndexChanged,
                this, [this](int index) {
            if (m_engine)
                m_engine->setOutputDeviceId(m_outputDevice->itemData(index).toByteArray());
        });
        connect(m_bufferDuration, &QSpinBox::editingFinished, this, [this] {
            if (m_engine)
                m_engine->setOutputBufferMs(m_bufferDuration->value());
        });
    }

    // Playback
    {
        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        auto *group = new QGroupBox(QStringLiteral("Startup volume"), page);
        auto *groupLayout = new QHBoxLayout(group);
        m_startupVolume = new QSlider(Qt::Horizontal, group);
        m_startupVolume->setObjectName(QStringLiteral("startupVolume"));
        m_startupVolume->setRange(0, 100);
        m_startupVolume->setValue(settings.value(QStringLiteral("playback/startupVolume"), 70).toInt());
        m_startupVolumeValue = new QLabel(group);
        m_startupVolumeValue->setMinimumWidth(42);
        groupLayout->addWidget(m_startupVolume, 1);
        groupLayout->addWidget(m_startupVolumeValue);
        layout->addWidget(group);

        auto *addingGroup = new QGroupBox(QStringLiteral("When adding tracks"), page);
        auto *addingLayout = new QVBoxLayout(addingGroup);
        m_autoPlayOnAdd = new QCheckBox(
            QStringLiteral("Automatically play when the first track is added to an empty playlist"),
            addingGroup);
        m_autoPlayOnAdd->setObjectName(QStringLiteral("autoPlayOnAdd"));
        m_autoPlayOnAdd->setChecked(settings.value(
            QStringLiteral("playback/autoPlayOnAdd"), false).toBool());
        addingLayout->addWidget(m_autoPlayOnAdd);
        layout->addWidget(addingGroup);
        layout->addWidget(description(
            QStringLiteral("The ten-band equalizer and repeat/shuffle controls are available from the main window. "
                           "ReplayGain, crossfade and DSP plug-in hosting are not implemented yet."),
            page));
        layout->addStretch();
        m_pages->addWidget(page);
        const auto updateStartupVolume = [this](int value) {
            m_startupVolumeValue->setText(QStringLiteral("%1%").arg(value));
            QSettings().setValue(QStringLiteral("playback/startupVolume"), value);
        };
        connect(m_startupVolume, &QSlider::valueChanged, this, updateStartupVolume);
        updateStartupVolume(m_startupVolume->value());
        connect(m_autoPlayOnAdd, &QCheckBox::toggled, this, [](bool enabled) {
            QSettings().setValue(QStringLiteral("playback/autoPlayOnAdd"), enabled);
        });
    }

    // Library
    {
        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        auto *group = new QGroupBox(QStringLiteral("Library folders"), page);
        auto *groupLayout = new QVBoxLayout(group);
        m_autoAddLibraryFolders = new QCheckBox(
            QStringLiteral("Automatically add these folders to the playlist on startup"), group);
        m_autoAddLibraryFolders->setObjectName(QStringLiteral("autoAddLibraryFolders"));
        m_autoAddLibraryFolders->setChecked(settings.value(
            QStringLiteral("library/autoAddFolders"), false).toBool());
        groupLayout->addWidget(m_autoAddLibraryFolders);
        m_libraryFolders = new QListWidget(group);
        m_libraryFolders->setObjectName(QStringLiteral("libraryFolders"));
        m_libraryFolders->addItems(settings.value(
            QStringLiteral("library/folders")).toStringList());
        groupLayout->addWidget(m_libraryFolders, 1);

        auto *folderButtons = new QHBoxLayout;
        auto *addFolderButton = new QPushButton(QStringLiteral("Add folder…"), group);
        auto *removeFolderButton = new QPushButton(QStringLiteral("Remove"), group);
        auto *scanNowButton = new QPushButton(QStringLiteral("Add to playlist now"), group);
        folderButtons->addWidget(addFolderButton);
        folderButtons->addWidget(removeFolderButton);
        folderButtons->addStretch();
        folderButtons->addWidget(scanNowButton);
        groupLayout->addLayout(folderButtons);
        layout->addWidget(group);
        layout->addWidget(description(
            QStringLiteral("Folders are scanned recursively for supported audio files. "
                           "This is a lightweight folder list, not yet a database with file watching, "
                           "tag indexing or smart playlists."),
            page));
        m_pages->addWidget(page);

        auto saveFolders = [this] {
            QStringList folders;
            for (int row = 0; row < m_libraryFolders->count(); ++row)
                folders.push_back(m_libraryFolders->item(row)->text());
            QSettings().setValue(QStringLiteral("library/folders"), folders);
        };
        connect(m_autoAddLibraryFolders, &QCheckBox::toggled, this, [](bool enabled) {
            QSettings().setValue(QStringLiteral("library/autoAddFolders"), enabled);
        });
        connect(addFolderButton, &QPushButton::clicked, this, [this, saveFolders] {
            const QString selected = QFileDialog::getExistingDirectory(
                this, QStringLiteral("Add library folder"));
            if (selected.isEmpty())
                return;
            const QFileInfo info(selected);
            const QString canonical = info.canonicalFilePath().isEmpty()
                ? info.absoluteFilePath() : info.canonicalFilePath();
            for (int row = 0; row < m_libraryFolders->count(); ++row) {
                if (m_libraryFolders->item(row)->text() == canonical)
                    return;
            }
            m_libraryFolders->addItem(canonical);
            saveFolders();
        });
        connect(removeFolderButton, &QPushButton::clicked, this, [this, saveFolders] {
            delete m_libraryFolders->takeItem(m_libraryFolders->currentRow());
            saveFolders();
        });
        connect(scanNowButton, &QPushButton::clicked, this, [this] {
            if (!m_engine)
                return;
            for (int row = 0; row < m_libraryFolders->count(); ++row) {
                const QString path = m_libraryFolders->item(row)->text();
                if (QDir(path).exists())
                    m_engine->addFolder(path);
            }
        });
    }

    // Interface
    {
        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        auto *group = new QGroupBox(QStringLiteral("Main window"), page);
        auto *groupLayout = new QVBoxLayout(group);
        m_showSpectrum = new QCheckBox(QStringLiteral("Show spectrum visualizer on startup"), group);
        m_showSpectrum->setObjectName(QStringLiteral("showSpectrumOnStartup"));
        m_showSpectrum->setChecked(settings.value(
            QStringLiteral("interface/showSpectrumOnStartup"), false).toBool());
        m_showTrackDetails = new QCheckBox(QStringLiteral("Show technical track information"), group);
        m_showTrackDetails->setObjectName(QStringLiteral("showTrackDetails"));
        m_showTrackDetails->setChecked(settings.value(
            QStringLiteral("interface/showTrackDetails"), true).toBool());
        groupLayout->addWidget(m_showSpectrum);
        groupLayout->addWidget(m_showTrackDetails);
        layout->addWidget(group);
        layout->addWidget(description(
            QStringLiteral("These options control functional elements of the current Qt interface. "
                           "Visual skins and the classic Winamp skin engine are separate work."),
            page));
        layout->addStretch();
        m_pages->addWidget(page);

        connect(m_showSpectrum, &QCheckBox::toggled, this, [this](bool enabled) {
            QSettings().setValue(QStringLiteral("interface/showSpectrumOnStartup"), enabled);
            emit interfaceOptionsChanged(enabled, m_showTrackDetails->isChecked());
        });
        connect(m_showTrackDetails, &QCheckBox::toggled, this, [this](bool enabled) {
            QSettings().setValue(QStringLiteral("interface/showTrackDetails"), enabled);
            emit interfaceOptionsChanged(m_showSpectrum->isChecked(), enabled);
        });
    }

    // Editable keyboard shortcuts
    {
        struct ShortcutDefinition {
            const char *id;
            const char *action;
            const char *defaultKey;
        };
        static const ShortcutDefinition definitions[] = {
            {"playPause", "Play / pause", "Space"},
            {"stop", "Stop", "Ctrl+."},
            {"previous", "Previous track", "P"},
            {"next", "Next track", "N"},
            {"addFiles", "Add files", "Ctrl+O"},
            {"openUrl", "Open stream URL", "Ctrl+U"},
            {"openPlaylist", "Open playlist", "Ctrl+Shift+O"},
            {"savePlaylist", "Save playlist", "Ctrl+S"},
            {"removeTrack", "Remove selected track", "Delete"},
            {"moveUp", "Move selected track up", "Alt+Up"},
            {"moveDown", "Move selected track down", "Alt+Down"},
            {"focusFilter", "Focus playlist filter", "Ctrl+F"},
            {"preferences", "Preferences", "Ctrl+P"},
            {"equalizer", "Equalizer", "Ctrl+E"},
            {"quit", "Quit", "Ctrl+Q"}
        };

        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        layout->addWidget(description(
            QStringLiteral("Select a shortcut field and press the desired key combination. "
                           "Changes are saved immediately and applied to the main window."),
            page));
        const int count = static_cast<int>(sizeof(definitions) / sizeof(definitions[0]));
        auto *table = new QTableWidget(count, 3, page);
        table->setHorizontalHeaderLabels(
            {QStringLiteral("Action"), QStringLiteral("Shortcut"), QString()});
        for (int row = 0; row < count; ++row) {
            const ShortcutDefinition &definition = definitions[row];
            table->setItem(row, 0, new QTableWidgetItem(
                QString::fromUtf8(definition.action)));
            const QString id = QString::fromUtf8(definition.id);
            const QString fallback = QString::fromUtf8(definition.defaultKey);
            const QString stored = settings.value(
                QStringLiteral("shortcuts/") + id, fallback).toString();
            auto *editor = new QKeySequenceEdit(
                QKeySequence::fromString(stored, QKeySequence::PortableText), table);
            editor->setObjectName(QStringLiteral("shortcut_") + id);
            editor->setProperty("defaultShortcut", fallback);
            table->setCellWidget(row, 1, editor);
            auto *clearButton = new QPushButton(QStringLiteral("Clear"), table);
            clearButton->setObjectName(QStringLiteral("shortcutClear_") + id);
            clearButton->setToolTip(QStringLiteral("Remove this keyboard shortcut"));
            table->setCellWidget(row, 2, clearButton);
            connect(clearButton, &QPushButton::clicked, editor, [editor] {
                editor->setKeySequence(QKeySequence{});
            });
            m_shortcutEditors.push_back(editor);
            m_shortcutIds.push_back(id);
            connect(editor, &QKeySequenceEdit::keySequenceChanged,
                    this, [this, id, editor](const QKeySequence &sequence) {
                const QString settingKey = QStringLiteral("shortcuts/") + id;
                const QString previousText = QSettings().value(
                    settingKey, editor->property("defaultShortcut").toString()).toString();
                const QKeySequence previous = QKeySequence::fromString(
                    previousText, QKeySequence::PortableText);
                if (!sequence.isEmpty()) {
                    for (int i = 0; i < m_shortcutEditors.size(); ++i) {
                        QKeySequenceEdit *other = m_shortcutEditors.at(i);
                        if (other != editor && other->keySequence() == sequence) {
                            QSignalBlocker blocker(editor);
                            editor->setKeySequence(previous);
                            m_shortcutStatus->setText(
                                QStringLiteral("That shortcut is already assigned to another action."));
                            return;
                        }
                    }
                }
                QSettings().setValue(
                    settingKey, sequence.toString(QKeySequence::PortableText));
                m_shortcutStatus->clear();
                emit keyboardShortcutsChanged();
            });
        }
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->verticalHeader()->hide();
        layout->addWidget(table);
        m_shortcutStatus = new QLabel(page);
        m_shortcutStatus->setObjectName(QStringLiteral("shortcutStatus"));
        m_shortcutStatus->setWordWrap(true);
        layout->addWidget(m_shortcutStatus);
        layout->addStretch();
        m_pages->addWidget(page);
    }

    // Components / plug-in architecture status
    m_pages->addWidget(makeInfoPage(
        QStringLiteral("Built-in components"),
        QStringLiteral("Decoder: FFmpeg libraries. Audio output: Qt Multimedia / platform audio device. "
                       "Processing: Linamp ten-band equalizer. Visualization: Linamp 32-band FFT. "
                       "The original Winamp binary plug-in ABI and third-party input/output/DSP/visualization "
                       "plug-in loader have not been ported."),
        this));

    m_categories->setCurrentRow(0);
    connect(m_categories, &QListWidget::currentRowChanged,
            m_pages, &QStackedWidget::setCurrentIndex);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *defaults = new QPushButton(QStringLiteral("Restore defaults"), this);
    defaults->setObjectName(QStringLiteral("restoreDefaultsButton"));
    buttons->addButton(defaults, QDialogButtonBox::ResetRole);
    root->addWidget(buttons);
    connect(defaults, &QPushButton::clicked, this, &PreferencesDialog::restoreDefaults);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void PreferencesDialog::restoreDefaults()
{
    QSettings settings;

    if (m_restoreSession)
        m_restoreSession->setChecked(true);
    if (m_outputDevice)
        m_outputDevice->setCurrentIndex(0);
    if (m_bufferDuration) {
        m_bufferDuration->setValue(125);
        if (m_engine)
            m_engine->setOutputBufferMs(125);
    }
    if (m_startupVolume)
        m_startupVolume->setValue(70);
    if (m_autoPlayOnAdd)
        m_autoPlayOnAdd->setChecked(false);
    if (m_showSpectrum)
        m_showSpectrum->setChecked(false);
    if (m_showTrackDetails)
        m_showTrackDetails->setChecked(true);
    if (m_autoAddLibraryFolders)
        m_autoAddLibraryFolders->setChecked(false);
    if (m_libraryFolders) {
        m_libraryFolders->clear();
        settings.setValue(QStringLiteral("library/folders"), QStringList{});
    }

    if (m_engine) {
        m_engine->setEqualizerSettings(EqualizerSettings{});
        m_engine->setShuffleEnabled(false);
        m_engine->setRepeatMode(AudioEngine::RepeatMode::Off);
        m_engine->setVolume(0.70f);
    }

    settings.setValue(QStringLiteral("playback/startupVolume"), 70);
    settings.setValue(QStringLiteral("playback/autoPlayOnAdd"), false);
    settings.setValue(QStringLiteral("volume"), 70);
    settings.setValue(QStringLiteral("shuffle"), false);
    settings.setValue(QStringLiteral("repeat"), 0);
    settings.setValue(QStringLiteral("equalizer/enabled"), false);
    settings.setValue(QStringLiteral("equalizer/preamp"), 0.0);
    for (int i = 0; i < EqualizerSettings::BandCount; ++i) {
        settings.setValue(QStringLiteral("equalizer/band%1").arg(i), 0.0);
    }

    for (int i = 0; i < m_shortcutEditors.size(); ++i) {
        const QString id = m_shortcutIds.value(i);
        QKeySequenceEdit *editor = m_shortcutEditors.at(i);
        const QString fallback = editor->property("defaultShortcut").toString();
        {
            QSignalBlocker blocker(editor);
            editor->setKeySequence(
                QKeySequence::fromString(fallback, QKeySequence::PortableText));
        }
        settings.setValue(QStringLiteral("shortcuts/") + id, fallback);
    }
    if (m_shortcutStatus)
        m_shortcutStatus->clear();

    emit volumeLevelChanged(70);
    emit keyboardShortcutsChanged();
}
