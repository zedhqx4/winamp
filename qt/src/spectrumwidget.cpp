#include "spectrumwidget.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPaintEvent>
#include <QTimer>

#include <algorithm>
#include <cmath>

SpectrumWidget::SpectrumWidget(QWidget *parent)
    : QWidget(parent),
      m_targetLevels(32, 0.0f),
      m_displayLevels(32, 0.0f),
      m_decayTimer(new QTimer(this))
{
    setObjectName(QStringLiteral("spectrumVisualizer"));
    setMinimumHeight(72);
    setAutoFillBackground(false);

    m_decayTimer->setInterval(33);
    connect(m_decayTimer, &QTimer::timeout,
            this, &SpectrumWidget::decayLevels);
    m_decayTimer->start();
}

void SpectrumWidget::setLevels(const QVector<float> &levels)
{
    const int count = std::min(levels.size(), m_targetLevels.size());
    for (int i = 0; i < count; ++i)
        m_targetLevels[i] = std::clamp(levels.at(i), 0.0f, 1.0f);
    update();
}

void SpectrumWidget::decayLevels()
{
    bool changed = false;
    for (int i = 0; i < m_displayLevels.size(); ++i) {
        const float current = m_displayLevels.at(i);
        const float target = m_targetLevels.at(i);
        const float next = target > current
            ? current + (target - current) * 0.60f
            : std::max(target, current - 0.035f);

        if (std::abs(next - current) > 0.001f) {
            m_displayLevels[i] = next;
            changed = true;
        }
    }

    if (changed)
        update();
}

void SpectrumWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(rect(), QColor(13, 18, 17));

    const int margin = 7;
    const int availableWidth = std::max(0, width() - margin * 2);
    const int availableHeight = std::max(0, height() - margin * 2);
    if (availableWidth <= 0 || availableHeight <= 0)
        return;

    QLinearGradient gradient(0, height() - margin, 0, margin);
    gradient.setColorAt(0.0, QColor(30, 190, 78));
    gradient.setColorAt(0.55, QColor(140, 205, 58));
    gradient.setColorAt(1.0, QColor(225, 190, 58));

    constexpr int Gap = 3;
    const int count = m_displayLevels.size();
    const int totalGap = Gap * (count - 1);
    const float barWidth = static_cast<float>(
        std::max(1, availableWidth - totalGap)) / static_cast<float>(count);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(28, 37, 34));
    for (int band = 0; band < count; ++band) {
        const float x = static_cast<float>(margin)
            + static_cast<float>(band) * (barWidth + Gap);
        const QRectF background(x, margin, barWidth, availableHeight);
        painter.drawRect(background);

        const float level = std::clamp(m_displayLevels.at(band), 0.0f, 1.0f);
        const float barHeight = level * static_cast<float>(availableHeight);
        if (barHeight < 1.0f)
            continue;

        const QRectF bar(x,
                         static_cast<float>(height() - margin) - barHeight,
                         barWidth,
                         barHeight);
        painter.setBrush(gradient);
        painter.drawRect(bar);
    }

    painter.setPen(QPen(QColor(55, 76, 66), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}
