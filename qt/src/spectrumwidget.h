#pragma once

#include <QVector>
#include <QWidget>

class QTimer;

class SpectrumWidget final : public QWidget
{
    Q_OBJECT

public:
    explicit SpectrumWidget(QWidget *parent = nullptr);

public slots:
    void setLevels(const QVector<float> &levels);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void decayLevels();

    QVector<float> m_targetLevels;
    QVector<float> m_displayLevels;
    QTimer *m_decayTimer = nullptr;
};
