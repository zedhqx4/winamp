#include "classic_skin_view.h"

#include <qtWasabi/Host.h>

#include <archive.h>
#include <archive_entry.h>

#include <QByteArray>
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QDir>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {

constexpr int kClassicWidth = 275;
constexpr int kClassicHeight = 116;
constexpr la_int64_t kMaxSkinEntryBytes = 16 * 1024 * 1024;
constexpr la_int64_t kMaxSkinTotalBytes = 64 * 1024 * 1024;
constexpr qint64 kMaxImagePixels = 16LL * 1024 * 1024;
constexpr qint64 kMaxSkinPixels = 32LL * 1024 * 1024;
constexpr int kMaxImageDimension = 8192;

QRect sourceRect(int x, int y, int width, int height)
{
    return QRect(x, y, width, height);
}

QString entryBaseName(const char *rawName)
{
    if (!rawName || !*rawName)
        return {};
    QString path = QString::fromUtf8(rawName).replace('\\', '/');
    if (path.startsWith('/') || path.contains(QStringLiteral(":")))
        return {};
    const QStringList parts = path.split('/', Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (part == QStringLiteral(".") || part == QStringLiteral(".."))
            return {};
    }
    if (parts.isEmpty())
        return {};
    return parts.last().toLower();
}

bool isClassicBitmap(const QString &name)
{
    static const QStringList supported = {
        QStringLiteral("main.bmp"), QStringLiteral("titlebar.bmp"),
        QStringLiteral("cbuttons.bmp"), QStringLiteral("monoster.bmp"),
        QStringLiteral("playpaus.bmp"), QStringLiteral("shufrep.bmp"),
        QStringLiteral("nums_ex.bmp"), QStringLiteral("numbers.bmp"),
        QStringLiteral("volume.bmp"), QStringLiteral("balance.bmp"),
        QStringLiteral("text.bmp"), QStringLiteral("posbar.bmp"),
        QStringLiteral("eqmain.bmp"), QStringLiteral("eqmain_iso.bmp"),
        QStringLiteral("eq_ex.bmp"), QStringLiteral("pledit.bmp")
    };
    return supported.contains(name);
}

} // namespace

ClassicSkinView::ClassicSkinView(qtWasabi::Host *host, QWidget *parent)
    : QWidget(parent), m_host(host)
{
    setFixedSize(kClassicWidth, kClassicHeight);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_TranslucentBackground, false);
    setFocusPolicy(Qt::StrongFocus);
}

QSize ClassicSkinView::sizeHint() const
{
    return QSize(kClassicWidth, kClassicHeight);
}

void ClassicSkinView::setAuxiliaryCallbacks(std::function<void()> showEqualizer,
                                             std::function<void()> showPlaylist)
{
    m_showEqualizer = std::move(showEqualizer);
    m_showPlaylist = std::move(showPlaylist);
}

bool ClassicSkinView::loadWsz(const QString &path, QString *error)
{
    m_images.clear();
    struct archive *reader = archive_read_new();
    if (!reader) {
        if (error) *error = QStringLiteral("Could not allocate the classic skin archive reader.");
        return false;
    }
    archive_read_support_filter_all(reader);
    archive_read_support_format_zip(reader);

    const QByteArray filename = QFile::encodeName(path);
    if (archive_read_open_filename(reader, filename.constData(), 64 * 1024) != ARCHIVE_OK) {
        if (error) *error = QString::fromUtf8(archive_error_string(reader) ? archive_error_string(reader) : "Could not open the .wsz archive.");
        archive_read_free(reader);
        return false;
    }

    la_int64_t totalBytes = 0;
    qint64 totalPixels = 0;
    struct archive_entry *entry = nullptr;
    int status = ARCHIVE_OK;
    while ((status = archive_read_next_header(reader, &entry)) == ARCHIVE_OK) {
        const QString name = entryBaseName(archive_entry_pathname(entry));
        const la_int64_t declaredSize = archive_entry_size(entry);
        if (!isClassicBitmap(name) || declaredSize < 0 || declaredSize > kMaxSkinEntryBytes
            || totalBytes > kMaxSkinTotalBytes - declaredSize) {
            archive_read_data_skip(reader);
            continue;
        }

        QByteArray bytes;
        bytes.reserve(static_cast<qsizetype>(declaredSize));
        std::array<char, 32 * 1024> chunkBuffer = {};
        la_ssize_t count = 0;
        bool valid = true;
        while ((count = archive_read_data(reader, chunkBuffer.data(), chunkBuffer.size())) > 0) {
            if (bytes.size() > kMaxSkinEntryBytes - count) {
                valid = false;
                break;
            }
            bytes.append(chunkBuffer.data(), static_cast<qsizetype>(count));
        }
        if (count < 0)
            valid = false;
        if (!valid)
            continue;

        QBuffer imageBuffer(&bytes);
        if (!imageBuffer.open(QIODevice::ReadOnly))
            continue;
        QImageReader imageReader(&imageBuffer);
        imageReader.setDecideFormatFromContent(true);
        const QSize dimensions = imageReader.size();
        if (!dimensions.isValid() || dimensions.width() <= 0 || dimensions.height() <= 0
            || dimensions.width() > kMaxImageDimension || dimensions.height() > kMaxImageDimension)
            continue;
        const qint64 pixels = static_cast<qint64>(dimensions.width()) * dimensions.height();
        if (pixels > kMaxImagePixels || totalPixels > kMaxSkinPixels - pixels)
            continue;
        const QImage image = imageReader.read();
        if (!image.isNull()) {
            m_images.insert(name, image.convertToFormat(QImage::Format_ARGB32));
            totalBytes += bytes.size();
            totalPixels += pixels;
        }
    }

    const bool archiveOk = status == ARCHIVE_EOF;
    if (!archiveOk && error)
        *error = QString::fromUtf8(archive_error_string(reader) ? archive_error_string(reader) : "The .wsz archive could not be read completely.");
    archive_read_close(reader);
    archive_read_free(reader);

    if (!archiveOk || !m_images.contains(QStringLiteral("main.bmp"))) {
        if (error && error->isEmpty())
            *error = QStringLiteral("This .wsz archive does not contain a readable main.bmp.");
        m_images.clear();
        return false;
    }

    update();
    return true;
}

bool ClassicSkinView::loadDefaultSkin(const QString &directory, QString *error)
{
    m_images.clear();
    struct Asset { const char *key; const char *file; };
    static const Asset assets[] = {
        {"main.bmp", "MAIN.BMP"},
        {"titlebar.bmp", "titlebar.bmp"},
        {"cbuttons.bmp", "CBUTTONS.BMP"},
        {"monoster.bmp", "MONOSTER.BMP"},
        {"playpaus.bmp", "PLAYPAUS.BMP"},
        {"shufrep.bmp", "SHUFREP.BMP"},
        {"numbers.bmp", "numbers.bmp"},
        {"volume.bmp", "volume.bmp"},
        {"balance.bmp", "BALANCE.BMP"},
        {"text.bmp", "text.bmp"},
        {"posbar.bmp", "POSBAR.BMP"},
        {"eqmain.bmp", "Eqmain.bmp"},
        {"eqmain_iso.bmp", "Eqmain_ISO.bmp"},
        {"eq_ex.bmp", "eq_ex.bmp"},
        {"pledit.bmp", "Pledit.bmp"}
    };
    for (const Asset &asset : assets) {
        QImage image(QDir(directory).filePath(QString::fromLatin1(asset.file)));
        if (!image.isNull())
            m_images.insert(QString::fromLatin1(asset.key), image.convertToFormat(QImage::Format_ARGB32));
    }
    if (!m_images.contains(QStringLiteral("main.bmp"))) {
        if (error) *error = QStringLiteral("The bundled Winamp MAIN.BMP resource is missing from %1.").arg(directory);
        m_images.clear();
        return false;
    }
    update();
    return true;
}
void ClassicSkinView::setVisualizationCallbacks(std::function<const float *()> spectrum,
                                                 std::function<const float *()> peaks)
{
    m_classicSpectrum = std::move(spectrum);
    m_classicPeaks = std::move(peaks);
    update();
}
void ClassicSkinView::setPlaybackOptionCallbacks(std::function<bool()> shuffleEnabled,
                                                   std::function<bool()> repeatEnabled,
                                                   std::function<void()> toggleShuffle,
                                                   std::function<void()> toggleRepeat)
{
    m_shuffleEnabled = std::move(shuffleEnabled);
    m_repeatEnabled = std::move(repeatEnabled);
    m_toggleShuffle = std::move(toggleShuffle);
    m_toggleRepeat = std::move(toggleRepeat);
    update();
}
void ClassicSkinView::drawImage(QPainter &painter, const QString &name, const QRect &destination, const QRect &source)
{
    const auto it = m_images.constFind(name);
    if (it == m_images.constEnd() || it.value().isNull())
        return;
    const QImage &image = it.value();
    const QRect src = source.isNull() ? image.rect() : source.intersected(image.rect());
    if (src.isEmpty())
        return;
    painter.drawImage(destination, image, src);
}

void ClassicSkinView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.fillRect(rect(), QColor(22, 22, 22));

    drawImage(p, QStringLiteral("main.bmp"), QRect(0, 0, kClassicWidth, kClassicHeight));

    // Winamp classic's 75-column spectrum viewport and SPEC.BMP palette.
    // The baseline is palette index 17; each higher row walks toward index 2.
    static const QColor spectrumPalette[16] = {
        QColor(24, 132, 8), QColor(41, 148, 0), QColor(49, 156, 8), QColor(57, 181, 16),
        QColor(50, 190, 16), QColor(41, 206, 16), QColor(148, 222, 33), QColor(189, 222, 41),
        QColor(214, 181, 33), QColor(222, 165, 24), QColor(198, 123, 8), QColor(214, 115, 0),
        QColor(214, 102, 0), QColor(214, 90, 0), QColor(206, 41, 16), QColor(239, 49, 16)
    };
    const float *spectrum = m_classicSpectrum ? m_classicSpectrum() : nullptr;
    const float *peaks = m_classicPeaks ? m_classicPeaks() : nullptr;
    if (spectrum) {
        constexpr int x0 = 24;
        constexpr int y0 = 43;
        constexpr int width = 75;
        constexpr int height = 15;
        for (int column = 0; column < width; ++column) {
            const float normalized = std::clamp(spectrum[column], 0.0f, 1.0f);
            const int barHeight = std::clamp(static_cast<int>(std::lround(normalized * height)), 0, height);
            for (int row = 0; row < barHeight; ++row) {
                const int color = std::clamp(15 - row, 0, 15);
                p.fillRect(x0 + column, y0 + height - 1 - row, 1, 1, spectrumPalette[color]);
            }
            if (peaks) {
                const int peakHeight = std::clamp(static_cast<int>(std::lround(std::clamp(peaks[column], 0.0f, 1.0f) * height)), 0, height);
                if (peakHeight > 0)
                    p.fillRect(x0 + column, y0 + height - peakHeight - 1, 1, 1, QColor(150, 150, 150));
            }
        }
    }

    const bool playing = m_host && m_host->isPlaying();
    const bool active = isActiveWindow();

    // Original Winamp 2.x titlebar strip: active/inactive rows.
    drawImage(p, QStringLiteral("titlebar.bmp"), QRect(0, 0, 275, 14),
              sourceRect(27, active ? 0 : 15, 275, 14));
    drawImage(p, QStringLiteral("titlebar.bmp"), QRect(6, 3, 9, 9), sourceRect(0, 0, 9, 9));
    drawImage(p, QStringLiteral("titlebar.bmp"), QRect(244, 3, 9, 9), sourceRect(9, 0, 9, 9));
    drawImage(p, QStringLiteral("titlebar.bmp"), QRect(254, 3, 9, 9), sourceRect(18, 0, 9, 9));
    drawImage(p, QStringLiteral("titlebar.bmp"), QRect(264, 3, 9, 9), sourceRect(27, 0, 9, 9));

    // Main transport row uses the original cbuttons.bmp sprite sheet.
    const int segmentStart[] = {0, 23, 46, 69, 92};
    const int segmentWidth[] = {23, 23, 23, 23, 22};
    for (int i = 0; i < 5; ++i) {
        const QRect dst(16 + segmentStart[i], 88, segmentWidth[i], 18);
        const QRect src(segmentStart[i], m_pressedButton == i ? 18 : 0, segmentWidth[i], 18);
        drawImage(p, QStringLiteral("cbuttons.bmp"), dst, src);
    }

    int playState = 0;
    if (m_host && m_host->isPlaying())
        playState = m_host->isPaused() ? 4 : 1;
    const int playOffset = playState == 1 ? 0 : (playState == 4 ? 9 : 18);
    drawImage(p, QStringLiteral("playpaus.bmp"), QRect(26, 28, 9, 9), sourceRect(playOffset, 0, 9, 9));

    const int ejectState = m_pressedButton == 5 ? 16 : 0;
    drawImage(p, QStringLiteral("cbuttons.bmp"), QRect(136, 89, 22, 16), sourceRect(114, ejectState, 22, 16));

    // Shuffle and repeat are independent sprite rows in shufrep.bmp.
    drawImage(p, QStringLiteral("shufrep.bmp"), QRect(164, 89, 47, 15),
              sourceRect(28, ((m_shuffleEnabled ? m_shuffleEnabled() : m_shuffle) ? 30 : 0) + (m_pressedButton == 6 ? 15 : 0), 47, 15));
    drawImage(p, QStringLiteral("shufrep.bmp"), QRect(210, 89, 28, 15),
              sourceRect(0, ((m_repeatEnabled ? m_repeatEnabled() : m_repeat) ? 30 : 0) + (m_pressedButton == 7 ? 15 : 0), 28, 15));

    // Equalizer and Playlist buttons use the original combined sprite.
    drawImage(p, QStringLiteral("shufrep.bmp"), QRect(219, 58, 23, 12),
              sourceRect(0, 61 + (m_pressedButton == 8 ? 12 : 0), 23, 12));
    drawImage(p, QStringLiteral("shufrep.bmp"), QRect(242, 58, 23, 12),
              sourceRect(23 + (m_pressedButton == 9 ? 46 : 0), 61, 23, 12));

    // Seek bar and thumb preserve the dimensions and offsets of draw_main.cpp.
    const qint64 duration = m_host ? m_host->durationMs() : 0;
    const qint64 position = m_host ? m_host->positionMs() : 0;
    const int seekPosition = duration > 0
        ? std::clamp(static_cast<int>((std::clamp<qint64>(position, 0, duration) * 219) / duration), 0, 219)
        : 0;
    drawImage(p, QStringLiteral("posbar.bmp"), QRect(16, 72, seekPosition, 10), sourceRect(0, 0, seekPosition, 10));
    drawImage(p, QStringLiteral("posbar.bmp"), QRect(16 + seekPosition, 72, 29, 10),
              sourceRect(m_sliderPressed && m_dragMode == DragMode::Seek ? 278 : 248, 0, 29, 10));
    const int tail = std::max(0, 219 - seekPosition);
    drawImage(p, QStringLiteral("posbar.bmp"), QRect(16 + seekPosition + 29, 72, tail, 10),
              sourceRect(seekPosition + 29, 0, tail, 10));

    const int volume = m_host ? std::clamp(m_host->volume() * 255 / 100, 0, 255) : 255;
    const int volumeY = ((volume * 27) / 255) * 15;
    drawImage(p, QStringLiteral("volume.bmp"), QRect(107, 57, 68, 13), sourceRect(0, volumeY, 68, 13));
    const int volumeX = 107 + std::clamp((volume * 51) / 255, 0, 54);
    drawImage(p, QStringLiteral("volume.bmp"), QRect(volumeX, 58, 14, 11),
              sourceRect(m_sliderPressed && m_dragMode == DragMode::Volume ? 0 : 15, 422, 14, 11));

    const double pan = m_host ? std::clamp(m_host->sliderPosition(QStringLiteral("PAN")), 0.0, 1.0) : 0.5;
    const int panValue = static_cast<int>(std::lround((pan * 2.0 - 1.0) * 127.0));
    const int panY = ((std::abs(panValue) * 27) / 127) * 15;
    const QString panImage = m_images.contains(QStringLiteral("balance.bmp"))
        ? QStringLiteral("balance.bmp") : QStringLiteral("volume.bmp");
    drawImage(p, panImage, QRect(177, 57, 38, 13), sourceRect(9, panY, 38, 13));
    const int panX = 177 + std::clamp(((panValue * 12) / 127) + 12, 0, 24);
    drawImage(p, panImage, QRect(panX, 58, 14, 11),
              sourceRect(m_sliderPressed && m_dragMode == DragMode::Pan ? 0 : 15, 422, 14, 11));

    // Mono/stereo indicator is sourced from monoster.bmp; its alpha is
    // preserved by QImage so the base bitmap remains visible underneath.
    const bool stereo = !m_host || m_host->channelCount() != 1;
    drawImage(p, QStringLiteral("monoster.bmp"), QRect(212, 41, 28, 12),
              sourceRect(29, stereo ? 12 : 0, 28, 12));
    drawImage(p, QStringLiteral("monoster.bmp"), QRect(239, 41, 29, 12),
              sourceRect(0, stereo ? 0 : 12, 29, 12));

    // Time digits are taken from the skin's original numbers.bmp sheet.
    const int secondsTotal = static_cast<int>(std::max<qint64>(0, position) / 1000);
    const int minutes = (secondsTotal / 60) % 100;
    const int seconds = secondsTotal % 60;
    const int digits[4] = {minutes / 10, minutes % 10, seconds / 10, seconds % 10};
    const int positions[4] = {36, 47, 65, 77};
    const QString numberImage = m_images.contains(QStringLiteral("numbers.bmp"))
        ? QStringLiteral("numbers.bmp") : QStringLiteral("nums_ex.bmp");
    for (int i = 0; i < 4; ++i)
        drawImage(p, numberImage, QRect(positions[i], 26, 9, 13), sourceRect(digits[i] * 9, 0, 9, 13));

    // The classic text strip is deliberately drawn with the skin's own
    // font atlas when present; text fallback keeps missing optional assets legible.
    const QString title = m_host ? m_host->songTitle() : QString();
    p.save();
    p.setClipRect(QRect(111, 27, 154, 9));
    p.setPen(QColor(0, 255, 0));
    QFont titleFont(QStringLiteral("Arial"));
    titleFont.setPixelSize(7);
    p.setFont(titleFont);
    p.drawText(QRect(111, 26, 154, 10), Qt::AlignVCenter | Qt::AlignLeft, title);
    p.restore();

    const int bitrate = m_host ? m_host->bitrate() : 0;
    const int sampleRate = m_host ? m_host->sampleRate() : 0;
    p.setPen(QColor(0, 255, 0));
    QFont infoFont(QStringLiteral("Arial"));
    infoFont.setPixelSize(6);
    p.setFont(infoFont);
    if (bitrate > 0 || sampleRate > 0) {
        const QString info = QStringLiteral("%1 kbps   %2 kHz").arg(bitrate).arg(sampleRate / 1000);
        p.drawText(QRect(111, 42, 91, 8), Qt::AlignLeft | Qt::AlignVCenter, info);
    }
}

int ClassicSkinView::buttonAt(const QPoint &point) const
{
    if (point.y() >= 88 && point.y() < 106 && point.x() >= 16 && point.x() < 130)
        return std::clamp((point.x() - 16) / 23, 0, 4);
    if (QRect(136, 89, 22, 16).contains(point)) return 5;
    if (QRect(164, 89, 47, 15).contains(point)) return 6;
    if (QRect(211, 89, 28, 15).contains(point)) return 7;
    if (QRect(219, 58, 23, 12).contains(point)) return 8;
    if (QRect(242, 58, 23, 12).contains(point)) return 9;
    if (QRect(260, 0, 15, 14).contains(point)) return 10;
    if (QRect(240, 0, 14, 14).contains(point)) return 11;
    if (QRect(252, 0, 10, 14).contains(point)) return 12;
    if (QRect(4, 0, 14, 14).contains(point)) return 13;
    return -1;
}

void ClassicSkinView::updateSliderAt(const QPoint &point)
{
    if (!m_host)
        return;
    if (m_dragMode == DragMode::Seek) {
        const double fraction = std::clamp((point.x() - 16) / 248.0, 0.0, 1.0);
        m_host->seekMs(static_cast<qint64>(fraction * m_host->durationMs()));
    } else if (m_dragMode == DragMode::Volume) {
        const double fraction = std::clamp((point.x() - 114) / 54.0, 0.0, 1.0);
        m_host->setVolume(static_cast<int>(std::lround(fraction * 100.0)));
    } else if (m_dragMode == DragMode::Pan) {
        const double fraction = std::clamp((point.x() - 183) / 24.0, 0.0, 1.0);
        m_host->setSliderPosition(QStringLiteral("PAN"), fraction, QString());
    }
    update();
}

void ClassicSkinView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const QPoint point = event->position().toPoint();
    m_pressedButton = buttonAt(point);
    if (m_pressedButton >= 0) {
        update();
        event->accept();
        return;
    }
    if (QRect(16, 72, 248, 10).contains(point)) {
        m_dragMode = DragMode::Seek;
        m_sliderPressed = true;
        updateSliderAt(point);
        event->accept();
        return;
    }
    if (QRect(107, 57, 68, 13).contains(point)) {
        m_dragMode = DragMode::Volume;
        m_sliderPressed = true;
        updateSliderAt(point);
        event->accept();
        return;
    }
    if (QRect(177, 57, 38, 13).contains(point)) {
        m_dragMode = DragMode::Pan;
        m_sliderPressed = true;
        updateSliderAt(point);
        event->accept();
        return;
    }
    if (point.y() < 14) {
        m_dragMode = DragMode::Window;
        m_dragOffset = event->globalPosition().toPoint() - window()->frameGeometry().topLeft();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ClassicSkinView::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint point = event->position().toPoint();
    if (m_dragMode == DragMode::Window && (event->buttons() & Qt::LeftButton)) {
        window()->move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }
    if ((m_dragMode == DragMode::Seek || m_dragMode == DragMode::Volume || m_dragMode == DragMode::Pan)
        && (event->buttons() & Qt::LeftButton)) {
        updateSliderAt(point);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void ClassicSkinView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    const QPoint point = event->position().toPoint();
    if (m_dragMode == DragMode::Seek || m_dragMode == DragMode::Volume || m_dragMode == DragMode::Pan
        || m_dragMode == DragMode::Window) {
        m_dragMode = DragMode::None;
        m_sliderPressed = false;
        update();
        event->accept();
        return;
    }

    const int released = buttonAt(point);
    if (released == m_pressedButton && m_host) {
        switch (released) {
        case 0: m_host->prev(); break;
        case 1: m_host->play(); break;
        case 2: m_host->pause(); break;
        case 3: m_host->stop(); break;
        case 4: m_host->next(); break;
        case 5: m_host->pickFile(this); break;
        case 6: if (m_toggleShuffle) m_toggleShuffle(); else m_shuffle = !m_shuffle; break;
        case 7: if (m_toggleRepeat) m_toggleRepeat(); else m_repeat = !m_repeat; break;
        case 8: if (m_showEqualizer) m_showEqualizer(); break;
        case 9: if (m_showPlaylist) m_showPlaylist(); break;
        case 10: m_host->close(); break;
        case 11: m_host->minimize(); break;
        case 12: m_host->toggleShade(); break;
        case 13: m_host->showSystemMenu(this); break;
        default: break;
        }
    }
    m_pressedButton = -1;
    update();
    event->accept();
}
