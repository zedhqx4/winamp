#include "equalizerdialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

namespace {
constexpr std::array<const char *, EqualizerSettings::BandCount> BandLabels{
    "31 Hz", "62 Hz", "125 Hz", "250 Hz", "500 Hz",
    "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz"
};
}

EqualizerDialog::EqualizerDialog(AudioEngine *engine, QWidget *parent)
    : QDialog(parent),
      m_engine(engine)
{
    setWindowTitle(QStringLiteral("Linamp Equalizer"));
    setModal(true);
    setMinimumWidth(440);

    const EqualizerSettings current = m_engine
        ? m_engine->equalizerSettings() : EqualizerSettings{};

    auto *layout = new QVBoxLayout(this);
    m_enabled = new QCheckBox(QStringLiteral("Enable equalizer"), this);
    m_enabled->setChecked(current.enabled);
    layout->addWidget(m_enabled);

    auto *grid = new QGridLayout;
    auto *preampLabel = new QLabel(QStringLiteral("Preamp"), this);
    m_preamp = new QSlider(Qt::Horizontal, this);
    m_preamp->setRange(-12, 12);
    m_preamp->setValue(qRound(current.preampDb));
    m_preampValue = new QLabel(this);
    m_preampValue->setMinimumWidth(48);
    grid->addWidget(preampLabel, 0, 0);
    grid->addWidget(m_preamp, 0, 1);
    grid->addWidget(m_preampValue, 0, 2);

    for (int i = 0; i < EqualizerSettings::BandCount; ++i) {
        auto *label = new QLabel(QString::fromLatin1(BandLabels[static_cast<size_t>(i)]), this);
        m_bands[static_cast<size_t>(i)] = new QSlider(Qt::Horizontal, this);
        m_bands[static_cast<size_t>(i)]->setRange(-12, 12);
        m_bands[static_cast<size_t>(i)]->setValue(
            qRound(current.bandsDb[static_cast<size_t>(i)]));
        m_bandValues[static_cast<size_t>(i)] = new QLabel(this);
        m_bandValues[static_cast<size_t>(i)]->setMinimumWidth(48);
        grid->addWidget(label, i + 1, 0);
        grid->addWidget(m_bands[static_cast<size_t>(i)], i + 1, 1);
        grid->addWidget(m_bandValues[static_cast<size_t>(i)], i + 1, 2);
        connect(m_bands[static_cast<size_t>(i)], &QSlider::valueChanged,
                this, [this] {
                    updateValueLabels();
                    applySettings();
                });
    }

    layout->addLayout(grid);

    auto *buttons = new QHBoxLayout;
    auto *flatButton = new QPushButton(QStringLiteral("Flat"), this);
    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->addWidget(flatButton);
    buttons->addStretch();
    buttons->addWidget(buttonBox);
    layout->addLayout(buttons);

    connect(m_enabled, &QCheckBox::toggled, this,
            &EqualizerDialog::applySettings);
    connect(m_preamp, &QSlider::valueChanged, this, [this] {
        updateValueLabels();
        applySettings();
    });
    connect(flatButton, &QPushButton::clicked,
            this, &EqualizerDialog::resetFlat);
    connect(buttonBox, &QDialogButtonBox::rejected,
            this, &QDialog::reject);

    updateValueLabels();
}

void EqualizerDialog::applySettings()
{
    if (!m_engine)
        return;

    EqualizerSettings settings;
    settings.enabled = m_enabled->isChecked();
    settings.preampDb = static_cast<float>(m_preamp->value());
    for (int i = 0; i < EqualizerSettings::BandCount; ++i) {
        settings.bandsDb[static_cast<size_t>(i)] =
            static_cast<float>(m_bands[static_cast<size_t>(i)]->value());
    }

    m_engine->setEqualizerSettings(settings);
}

void EqualizerDialog::updateValueLabels()
{
    m_preampValue->setText(QStringLiteral("%1 dB").arg(m_preamp->value()));
    for (int i = 0; i < EqualizerSettings::BandCount; ++i) {
        m_bandValues[static_cast<size_t>(i)]->setText(
            QStringLiteral("%1 dB").arg(m_bands[static_cast<size_t>(i)]->value()));
    }
}

void EqualizerDialog::resetFlat()
{
    m_preamp->setValue(0);
    for (QSlider *band : m_bands)
        band->setValue(0);
    applySettings();
}
