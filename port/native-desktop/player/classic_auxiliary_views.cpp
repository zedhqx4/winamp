#include "classic_auxiliary_views.h"

#include <qtWasabi/Host.h>

#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QMenu>
#include <QPainter>
#include <QPaintEvent>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {
QRect src(int x, int y, int width, int height) { return QRect(x, y, width, height); }
QString bandName(int band)
{
    return band == 0 ? QStringLiteral("preamp") : QString::number(band);
}
int currentBandValue(const qtWasabi::Host *host, int band)
{
    if (!host) return 31;
    const double value = host->sliderPosition(QStringLiteral("EQ_BAND"), bandName(band));
    if (!std::isfinite(value) || value < 0.0) return 31;
    return std::clamp(static_cast<int>(std::lround(value * 64.0)), 0, 64);
}
}

ClassicEqualizerView::ClassicEqualizerView(qtWasabi::Host *host, QHash<QString, QImage> bitmaps,
                                           std::function<void(bool)> setEnabled, QWidget *parent)
    : QWidget(parent), m_host(host), m_images(std::move(bitmaps)), m_setEnabled(std::move(setEnabled))
{
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setFixedSize(275, 116);
    setMouseTracking(true);
    m_enabled = m_host && m_host->sliderPosition(QStringLiteral("EQ_ENABLE")) >= 0.5;
}

void ClassicEqualizerView::drawImage(QPainter &painter, const QString &name, const QRect &destination, const QRect &source)
{
    const auto it = m_images.constFind(name);
    if (it == m_images.constEnd() || it.value().isNull()) return;
    const QRect clipped = source.intersected(it.value().rect());
    if (!clipped.isEmpty()) painter.drawImage(destination, it.value(), clipped);
}

void ClassicEqualizerView::drawSlider(QPainter &painter, int band, int value)
{
    const int x = band == 0 ? 21 : 78 + 18 * (band - 1);
    const int n = 27 - ((value * 28) / 64);
    const int trackX = 13 + (n < 14 ? n : n - 14) * 15;
    const int trackY = n < 14 ? 164 : 229;
    drawImage(painter, QStringLiteral("eqmain.bmp"), QRect(x, 38, 14, 63), src(trackX, trackY, 14, 63));
    const int thumbY = 38 + 63 - 12 - ((63 - value) * (63 - 11)) / 64;
    const int thumbState = m_dragging && m_activeBand == band ? 176 : 164;
    drawImage(painter, QStringLiteral("eqmain.bmp"), QRect(x + 1, thumbY, 11, 11), src(0, thumbState, 11, 11));
}

void ClassicEqualizerView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    const QString eqBitmap = m_images.contains(QStringLiteral("eqmain.bmp"))
        ? QStringLiteral("eqmain.bmp") : QStringLiteral("eqmain_iso.bmp");
    drawImage(painter, eqBitmap, rect(), src(0, 0, 275, 116));

    // Original Winamp title strip and top-right controls.
    drawImage(painter, eqBitmap, QRect(0, 0, 275, 14), src(0, isActiveWindow() ? 134 : 149, 275, 14));
    const QString extra = m_images.contains(QStringLiteral("eq_ex.bmp")) ? QStringLiteral("eq_ex.bmp") : eqBitmap;
    drawImage(painter, extra, QRect(254, 3, 9, 9), src(1, 38, 9, 9));
    drawImage(painter, extra, QRect(264, 3, 9, 9), src(11, 38, 9, 9));

    // Equalizer enable / auto buttons use the upstream sprite slices.
    drawImage(painter, eqBitmap, QRect(14, 18, 25, 12), src(10 + (m_enabled ? 59 : 0), 119, 25, 12));
    drawImage(painter, eqBitmap, QRect(39, 18, 33, 12), src(35 + (m_auto ? 59 : 0), 119, 33, 12));

    for (int band = 0; band <= 10; ++band)
        drawSlider(painter, band, currentBandValue(m_host, band));

    // The graph area is drawn over the same 113x19 viewport as the
    // original Winamp EQ. The ten points are connected as a smooth-ish
    // polyline, preserving the original band positions and scale.
    painter.save();
    painter.setClipRect(QRect(86, 17, 113, 19));
    painter.fillRect(QRect(86, 17, 113, 19), QColor(0, 0, 0, 48));
    QPolygonF curve;
    for (int i = 0; i < 10; ++i) {
        const int value = currentBandValue(m_host, i + 1);
        const double gain = 31.0 - value;
        const qreal x = 88.0 + (108.0 * i / 9.0);
        const qreal y = 17.0 + std::clamp((gain + 12.0) * 18.0 / 24.0, 0.0, 18.0);
        curve << QPointF(x, y);
    }
    painter.setPen(QPen(QColor(30, 220, 45), 1));
    painter.drawPolyline(curve);
    painter.restore();

    drawImage(painter, eqBitmap, QRect(217, 18, 44, 12), src(224, m_enabled ? 176 : 164, 44, 12));
}

int ClassicEqualizerView::sliderAt(const QPoint &point) const
{
    if (point.y() < 34 || point.y() > 103) return -1;
    if (QRect(15, 34, 22, 70).contains(point)) return 0;
    for (int band = 1; band <= 10; ++band) {
        const int x = 78 + 18 * (band - 1);
        if (QRect(x - 2, 34, 18, 70).contains(point)) return band;
    }
    return -1;
}

void ClassicEqualizerView::updateSlider(const QPoint &point)
{
    if (m_activeBand < 0 || !m_host) return;
    const int x = m_activeBand == 0 ? 21 : 78 + 18 * (m_activeBand - 1);
    const int value = std::clamp(64 - ((point.y() - 38) * 64 / (63 - 11)), 0, 64);
    Q_UNUSED(x);
    m_host->setSliderPosition(QStringLiteral("EQ_BAND"), static_cast<double>(value) / 64.0, bandName(m_activeBand));
    update();
}

void ClassicEqualizerView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return QWidget::mousePressEvent(event);
    const QPoint point = event->position().toPoint();
    if (point.y() < 14 && point.x() < 253) {
        m_moving = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    if (QRect(254, 3, 9, 9).contains(point)) { close(); event->accept(); return; }
    if (QRect(264, 3, 9, 9).contains(point)) { showMinimized(); event->accept(); return; }
    if (QRect(14, 18, 25, 12).contains(point)) {
        m_enabled = !m_enabled;
        if (m_setEnabled) m_setEnabled(m_enabled);
        if (m_host) m_host->setSliderPosition(QStringLiteral("EQ_ENABLE"), m_enabled ? 1.0 : 0.0);
        update(); event->accept(); return;
    }
    if (QRect(39, 18, 33, 12).contains(point)) { m_auto = !m_auto; update(); event->accept(); return; }
    if (QRect(217, 18, 44, 12).contains(point)) { event->accept(); return; }
    m_activeBand = sliderAt(point);
    if (m_activeBand >= 0) { m_dragging = true; updateSlider(point); event->accept(); return; }
    QWidget::mousePressEvent(event);
}

void ClassicEqualizerView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_moving && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragOffset); event->accept(); return;
    }
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        updateSlider(event->position().toPoint()); event->accept(); return;
    }
    QWidget::mouseMoveEvent(event);
}

void ClassicEqualizerView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_moving = false;
        m_dragging = false;
        m_activeBand = -1;
        update();
    }
    QWidget::mouseReleaseEvent(event);
}

ClassicPlaylistView::ClassicPlaylistView(qtWasabi::Host *host, QHash<QString, QImage> bitmaps,
                                         std::function<void()> addFiles,
                                         std::function<void(int)> removeRow,
                                         std::function<void()> loadPlaylist,
                                         std::function<void()> savePlaylist,
                                         std::function<void()> clearPlaylist, QWidget *parent)
    : QWidget(parent), m_host(host), m_images(std::move(bitmaps)),
      m_addFiles(std::move(addFiles)), m_removeRow(std::move(removeRow)),
      m_loadPlaylist(std::move(loadPlaylist)), m_savePlaylist(std::move(savePlaylist)),
      m_clearPlaylist(std::move(clearPlaylist))
{
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    resize(275, 232);
    setMinimumSize(200, 150);
    setMouseTracking(true);
}

void ClassicPlaylistView::drawImage(QPainter &painter, const QString &name, const QRect &destination, const QRect &source)
{
    const auto it = m_images.constFind(name);
    if (it == m_images.constEnd() || it.value().isNull()) return;
    const QRect clipped = source.intersected(it.value().rect());
    if (!clipped.isEmpty()) painter.drawImage(destination, it.value(), clipped);
}

int ClassicPlaylistView::rowAt(const QPoint &point) const
{
    const int rowHeight = 14;
    if (point.x() < 10 || point.x() >= width() - 18 || point.y() < 22 || point.y() >= height() - 38)
        return -1;
    const int visibleRow = (point.y() - 22) / rowHeight;
    const int row = m_scrollOffset + visibleRow;
    return m_host && row < m_host->playlistRowCount() ? row : -1;
}

void ClassicPlaylistView::ensureCurrentVisible()
{
    if (!m_host) return;
    const int rowsVisible = std::max(1, (height() - 60) / 14);
    const int current = m_host->playlistCurrentRow();
    if (current < 0) return;
    if (current < m_scrollOffset) m_scrollOffset = current;
    if (current >= m_scrollOffset + rowsVisible) m_scrollOffset = current - rowsVisible + 1;
    m_scrollOffset = std::clamp(m_scrollOffset, 0, std::max(0, m_host->playlistRowCount() - rowsVisible));
}

void ClassicPlaylistView::setSelectedRow(int row)
{
    if (!m_host || row < 0 || row >= m_host->playlistRowCount()) return;
    m_selectedRow = row;
    ensureCurrentVisible();
    update();
}

void ClassicPlaylistView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.fillRect(rect(), QColor(0, 0, 0));
    const int w = width();
    const int h = height();
    const bool active = isActiveWindow();

    // The Playlist Editor's original 20-pixel tiled titlebar.
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(0, 0, 25, 20), src(0, active ? 0 : 21, 25, 20));
    int x = 25;
    int remaining = w - 25 - 25 - 100;
    if (remaining > 0 && (remaining / 25) % 2) {
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(x, 0, 12, 20), src(127, active ? 0 : 21, 12, 20));
        x += 12; remaining -= 25;
    }
    for (int i = 0; i < std::max(0, remaining / 50); ++i) {
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(x, 0, 25, 20), src(127, active ? 0 : 21, 25, 20));
        x += 25;
    }
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(x, 0, 100, 20), src(26, active ? 0 : 21, 100, 20));
    x += 100;
    remaining = w - x - 25;
    for (int i = 0; i < std::max(0, remaining / 50); ++i) {
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(x, 0, 25, 20), src(127, active ? 0 : 21, 25, 20));
        x += 25;
    }
    if (x < w - 25)
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(x, 0, w - 25 - x, 20), src(127, active ? 0 : 21, w - 25 - x, 20));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 25, 0, 25, 20), src(153, active ? 0 : 21, 25, 20));

    // Main list background and lower beveled toolbar.
    const int bodyHeight = std::max(0, h - 58);
    for (int y = 20; y < 20 + bodyHeight; y += 29) {
        const int tileHeight = std::min(29, 20 + bodyHeight - y);
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(0, y, 12, tileHeight), src(0, 42, 12, tileHeight));
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 20, y, 5, tileHeight), src(31, 42, 5, tileHeight));
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 7, y, 7, tileHeight), src(44, 42, 7, tileHeight));
    }
    const int bottomY = h - 38;
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(0, bottomY, 125, 38), src(0, 72, 125, 38));
    int bottomX = 125;
    while (bottomX < w - 150) {
        const int tile = std::min(25, w - 150 - bottomX);
        drawImage(p, QStringLiteral("pledit.bmp"), QRect(bottomX, bottomY, tile, 38), src(179, 0, tile, 38));
        bottomX += tile;
    }
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 150, bottomY, 150, 38), src(126, 72, 150, 38));

    // Toolbar buttons are vertically stacked states from pledit.bmp.
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(14, h - 66, 22, 18), src(0, 111, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(14, h - 48, 22, 18), src(0, 130, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(14, h - 30, 22, 18), src(0, 149, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(43, h - 84, 22, 18), src(54, 168, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(43, h - 66, 22, 18), src(54, 111, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(43, h - 48, 22, 18), src(54, 130, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(43, h - 30, 22, 18), src(54, 149, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(72, h - 66, 22, 18), src(104, 111, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(72, h - 48, 22, 18), src(104, 130, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(72, h - 30, 22, 18), src(104, 149, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(101, h - 66, 22, 18), src(154, 111, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(101, h - 48, 22, 18), src(154, 130, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(101, h - 30, 22, 18), src(154, 149, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 44, h - 66, 22, 18), src(204, 111, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 44, h - 48, 22, 18), src(204, 130, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 44, h - 30, 22, 18), src(204, 149, 22, 18));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 11, 3, 9, 9), src(167, 3, 9, 9));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 20, 3, 9, 9), src(158, 3, 9, 9));

    if (m_host) {
        const int rowHeight = 14;
        const int rowsVisible = std::max(0, (h - 60) / rowHeight);
        const int count = m_host->playlistRowCount();
        const int current = m_host->playlistCurrentRow();
        QFont font(QStringLiteral("Arial"));
        font.setPixelSize(10);
        p.setFont(font);
        for (int visible = 0; visible < rowsVisible; ++visible) {
            const int row = m_scrollOffset + visible;
            if (row >= count) break;
            const QRect rowRect(12, 22 + visible * rowHeight, w - 32, rowHeight);
            const bool selected = row == m_selectedRow;
            const bool playing = row == current;
            p.fillRect(rowRect, selected ? QColor(0, 0, 198) : QColor(0, 0, 0));
            p.setPen(playing ? QColor(255, 255, 255) : QColor(0, 255, 0));
            const QString title = m_host->playlistRowText(row);
            p.drawText(rowRect.adjusted(2, 0, -40, 0), Qt::AlignVCenter | Qt::AlignLeft,
                       QFontMetrics(font).elidedText(title, Qt::ElideRight, rowRect.width() - 44));
            const qint64 duration = m_host->playlistRowDurationMs(row);
            if (duration >= 0) {
                const QString time = QStringLiteral("%1:%2").arg(duration / 60000).arg((duration / 1000) % 60, 2, 10, QLatin1Char('0'));
                p.drawText(rowRect.adjusted(rowRect.width() - 38, 0, -2, 0), Qt::AlignVCenter | Qt::AlignRight, time);
            }
        }

        int totalSeconds = 0;
        for (int row = 0; row < count; ++row)
            totalSeconds += static_cast<int>(std::max<qint64>(0, m_host->playlistRowDurationMs(row)) / 1000);
        const QString duration = QStringLiteral("%1:%2").arg(totalSeconds / 60).arg(totalSeconds % 60, 2, 10, QLatin1Char('0'));
        p.setPen(QColor(0, 255, 0));
        QFont statusFont(QStringLiteral("Arial"));
        statusFont.setPixelSize(7);
        p.setFont(statusFont);
        p.drawText(QRect(w - 146, h - 15, 122, 8), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("%1 / %2   %3").arg(count).arg(count == 1 ? QStringLiteral("track") : QStringLiteral("tracks")).arg(duration));
    }

    // Original vertical scrollbar track + 18-pixel thumb.
    const int trackY = 20;
    const int trackHeight = std::max(1, h - 58);
    const int count = m_host ? m_host->playlistRowCount() : 0;
    const int rowsVisible = std::max(1, (h - 60) / 14);
    const int maxOffset = std::max(0, count - rowsVisible);
    const int thumbTravel = std::max(0, trackHeight - 18);
    const int thumbY = maxOffset ? (thumbTravel * m_scrollOffset) / maxOffset : 0;
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 15, trackY, 8, trackHeight), src(36, 42, 8, 29));
    drawImage(p, QStringLiteral("pledit.bmp"), QRect(w - 15, trackY + thumbY, 8, 18), src(52, 53, 8, 18));
}

void ClassicPlaylistView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return QWidget::mousePressEvent(event);
    const QPoint point = event->position().toPoint();
    if (point.y() < 20 && point.x() < width() - 22) {
        m_windowDrag = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept(); return;
    }
    if (QRect(width() - 11, 3, 9, 9).contains(point)) { close(); event->accept(); return; }
    if (QRect(width() - 20, 3, 9, 9).contains(point)) { showMinimized(); event->accept(); return; }

    if (point.y() >= height() - 84 && point.y() < height() - 12) {
        if (point.x() >= 14 && point.x() < 36 && m_addFiles) {
            m_addFiles();
        } else if (point.x() >= 43 && point.x() < 65 && m_removeRow && m_selectedRow >= 0) {
            m_removeRow(m_selectedRow);
            m_selectedRow = -1;
        } else if (point.x() >= width() - 44 && point.x() < width() - 22) {
            QMenu menu(this);
            QAction *load = menu.addAction(QStringLiteral("Load playlist..."));
            QAction *save = menu.addAction(QStringLiteral("Save playlist..."));
            menu.addSeparator();
            QAction *clear = menu.addAction(QStringLiteral("Clear playlist"));
            QAction *chosen = menu.exec(mapToGlobal(point));
            if (chosen == load && m_loadPlaylist) m_loadPlaylist();
            else if (chosen == save && m_savePlaylist) m_savePlaylist();
            else if (chosen == clear && m_clearPlaylist) m_clearPlaylist();
        }
        update();
        event->accept(); return;
    }
    const int row = rowAt(point);
    if (row >= 0) setSelectedRow(row);
    QWidget::mousePressEvent(event);
}

void ClassicPlaylistView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_windowDrag && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragOffset); event->accept(); return;
    }
    QWidget::mouseMoveEvent(event);
}

void ClassicPlaylistView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) m_windowDrag = false;
    QWidget::mouseReleaseEvent(event);
}

void ClassicPlaylistView::mouseDoubleClickEvent(QMouseEvent *event)
{
    const int row = rowAt(event->position().toPoint());
    if (row >= 0 && m_host) {
        setSelectedRow(row);
        m_host->playlistPlayRow(row);
        update();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void ClassicPlaylistView::wheelEvent(QWheelEvent *event)
{
    if (!m_host) return;
    const int rowsVisible = std::max(1, (height() - 60) / 14);
    const int maxOffset = std::max(0, m_host->playlistRowCount() - rowsVisible);
    m_scrollOffset = std::clamp(m_scrollOffset - event->angleDelta().y() / 120, 0, maxOffset);
    update();
    event->accept();
}
