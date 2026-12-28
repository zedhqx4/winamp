#pragma once

#include <QHash>
#include <QImage>
#include <QWidget>

#include <array>
#include <functional>

namespace qtWasabi { class Host; }
class QMouseEvent;
class QPaintEvent;
class QPainter;

class ClassicEqualizerView final : public QWidget {
public:
    ClassicEqualizerView(qtWasabi::Host *host, QHash<QString, QImage> bitmaps,
                         std::function<void(bool)> setEnabled, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void drawSlider(QPainter &painter, int band, int value);
    int sliderAt(const QPoint &point) const;
    void updateSlider(const QPoint &point);
    void drawImage(QPainter &painter, const QString &name, const QRect &destination, const QRect &source);

    qtWasabi::Host *m_host = nullptr;
    QHash<QString, QImage> m_images;
    std::function<void(bool)> m_setEnabled;
    bool m_enabled = false;
    bool m_auto = false;
    bool m_dragging = false;
    bool m_moving = false;
    int m_activeBand = -1;
    QPoint m_dragOffset;
};

class ClassicPlaylistView final : public QWidget {
public:
    ClassicPlaylistView(qtWasabi::Host *host, QHash<QString, QImage> bitmaps,
                        std::function<void()> addFiles,
                        std::function<void(int)> removeRow,
                        std::function<void()> loadPlaylist,
                        std::function<void()> savePlaylist,
                        std::function<void()> clearPlaylist,
                        QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void drawImage(QPainter &painter, const QString &name, const QRect &destination, const QRect &source);
    int rowAt(const QPoint &point) const;
    void ensureCurrentVisible();
    void setSelectedRow(int row);

    qtWasabi::Host *m_host = nullptr;
    QHash<QString, QImage> m_images;
    std::function<void()> m_addFiles;
    std::function<void(int)> m_removeRow;
    std::function<void()> m_loadPlaylist;
    std::function<void()> m_savePlaylist;
    std::function<void()> m_clearPlaylist;
    int m_selectedRow = -1;
    int m_scrollOffset = 0;
    bool m_dragging = false;
    bool m_windowDrag = false;
    QPoint m_dragOffset;
};
