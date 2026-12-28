#pragma once

#include <QHash>
#include <QImage>
#include <QWidget>

#include <functional>

namespace qtWasabi { class Host; }

class QMouseEvent;
class QPaintEvent;
class QPainter;

class ClassicSkinView final : public QWidget {
public:
    explicit ClassicSkinView(qtWasabi::Host *host, QWidget *parent = nullptr);

    bool loadWsz(const QString &path, QString *error = nullptr);
    bool loadDefaultSkin(const QString &directory, QString *error = nullptr);
    const QHash<QString, QImage> &skinBitmaps() const { return m_images; }
    QSize sizeHint() const override;
    void setAuxiliaryCallbacks(std::function<void()> showEqualizer,
                               std::function<void()> showPlaylist);
    void setVisualizationCallbacks(std::function<const float *()> spectrum,
                                   std::function<const float *()> peaks);
    void setPlaybackOptionCallbacks(std::function<bool()> shuffleEnabled,
                                    std::function<bool()> repeatEnabled,
                                    std::function<void()> toggleShuffle,
                                    std::function<void()> toggleRepeat);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    enum class DragMode { None, Window, Seek, Volume, Pan };
    void drawImage(QPainter &painter, const QString &name, const QRect &destination,
                   const QRect &source = QRect());
    void updateSliderAt(const QPoint &point);
    int buttonAt(const QPoint &point) const;

    qtWasabi::Host *m_host = nullptr;
    QHash<QString, QImage> m_images;
    std::function<void()> m_showEqualizer;
    std::function<void()> m_showPlaylist;
    std::function<bool()> m_shuffleEnabled;
    std::function<bool()> m_repeatEnabled;
    std::function<void()> m_toggleShuffle;
    std::function<void()> m_toggleRepeat;
    std::function<const float *()> m_classicSpectrum;
    std::function<const float *()> m_classicPeaks;
    DragMode m_dragMode = DragMode::None;
    QPoint m_dragOffset;
    int m_pressedButton = -1;
    bool m_shuffle = false;
    bool m_repeat = false;
    bool m_sliderPressed = false;
};
