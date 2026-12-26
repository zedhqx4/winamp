#pragma once

#include "audioengine.h"

#include <QDialog>

#include <array>

class QCheckBox;
class QLabel;
class QSlider;

class EqualizerDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit EqualizerDialog(AudioEngine *engine, QWidget *parent = nullptr);

private:
    void applySettings();
    void updateValueLabels();
    void resetFlat();

    AudioEngine *m_engine = nullptr;
    QCheckBox *m_enabled = nullptr;
    QSlider *m_preamp = nullptr;
    QLabel *m_preampValue = nullptr;
    std::array<QSlider *, EqualizerSettings::BandCount> m_bands{};
    std::array<QLabel *, EqualizerSettings::BandCount> m_bandValues{};
};
