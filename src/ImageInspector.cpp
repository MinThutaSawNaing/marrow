#include "ImageInspector.h"
#include "Icons.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>
#include <QWheelEvent>

ImageInspector::ImageInspector(QWidget* parent)
    : QWidget(parent) {
    setAcceptDrops(true);
    setMouseTracking(true);
    setCursor(Qt::ArrowCursor);
}

void ImageInspector::setPhoto(const QString& filePath, const OcrResult& result) {
    QImageReader reader(filePath);
    reader.setAutoTransform(true); // Respect EXIF orientation
    setImage(reader.read(), result);
}

void ImageInspector::setImage(const QImage& image, const OcrResult& result) {
    m_image = image;
    m_result = result;
    m_fitMode = true;
    m_panOffset = QPointF(0, 0);
    m_zoom = computeFitZoom();
    emit zoomChanged(m_zoom);
    update();
}

void ImageInspector::setMode(AppMode mode) {
    m_mode = mode;
    update();
}

void ImageInspector::clear() {
    m_image = QImage();
    m_result = OcrResult{};
    m_fitMode = true;
    m_zoom = 1.0;
    m_panOffset = QPointF(0, 0);
    emit zoomChanged(m_zoom);
    update();
}

void ImageInspector::setShowOverlays(bool show) {
    m_showOverlays = show;
    update();
}

double ImageInspector::computeFitZoom() const {
    if (m_image.isNull() || width() <= 32 || height() <= 32) {
        return 1.0;
    }
    const double pad = 28.0;
    const double availW = qMax(40.0, width() - pad * 2.0);
    const double availH = qMax(40.0, height() - pad * 2.0);
    const double zx = availW / double(m_image.width());
    const double zy = availH / double(m_image.height());
    return qBound(0.08, qMin(zx, zy), 2.0);
}

void ImageInspector::zoomIn() {
    if (m_image.isNull()) return;
    m_fitMode = false;
    m_zoom = qBound(0.1, m_zoom * 1.2, 4.0);
    emit zoomChanged(m_zoom);
    update();
}

void ImageInspector::zoomOut() {
    if (m_image.isNull()) return;
    m_fitMode = false;
    m_zoom = qBound(0.1, m_zoom / 1.2, 4.0);
    emit zoomChanged(m_zoom);
    update();
}

void ImageInspector::zoomReset() {
    if (m_image.isNull()) return;
    m_fitMode = false;
    m_zoom = 1.0;
    m_panOffset = QPointF(0, 0);
    emit zoomChanged(m_zoom);
    update();
}

void ImageInspector::zoomFit() {
    if (m_image.isNull()) return;
    m_fitMode = true;
    m_panOffset = QPointF(0, 0);
    m_zoom = computeFitZoom();
    emit zoomChanged(m_zoom);
    update();
}

QColor ImageInspector::colorForAlignment(const QString& alignment) const {
    if (alignment == "center") return QColor("#1D1D1D");  // Marrow Ink
    if (alignment == "right") return QColor("#B45309");   // Warm Amber
    if (alignment == "justify") return QColor("#52BE23"); // Marrow Leaf
    return QColor("#0097B2");                             // Marrow Lagoon (left)
}

QString ImageInspector::badgeForAlignment(const QString& alignment) const {
    if (alignment == "center") return QStringLiteral("CENTER");
    if (alignment == "right") return QStringLiteral("RIGHT");
    if (alignment == "justify") return QStringLiteral("JUSTIFY");
    return QStringLiteral("LEFT");
}

void ImageInspector::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // Subtle Marrow warm drafting surface
    p.fillRect(rect(), QColor("#F2F4EE"));

    if (m_image.isNull()) {
        // Perfectly centered drop-zone card
        const double cardW = 368.0;
        const double cardH = 216.0;
        const QRectF card((width() - cardW) * 0.5, (height() - cardH) * 0.5, cardW, cardH);

        // Soft elevation shadow
        QPainterPath shadowPath;
        shadowPath.addRoundedRect(card.adjusted(0, 2, 0, 3), 12, 12);
        p.fillPath(shadowPath, QColor(29, 29, 29, 12));

        QPainterPath path;
        path.addRoundedRect(card, 12, 12);
        p.fillPath(path, QColor("#FFFFFF"));

        QPen dashPen(QColor("#CFD4C8"), 1.4, Qt::DashLine);
        p.setPen(dashPen);
        p.drawPath(path);

        // Mode-aware icon & copy (unified Marrow palette: Ink on Lime CTA 14.3:1 AAA)
        QString iconSvg = Icons::uploadCloud();
        QString dropTitle = QStringLiteral("Drop photos here to extract");
        QString dropSub = QStringLiteral("Multi-photo batches · PNG, JPG, WEBP, BMP, TIFF\nPreserves paragraphs, lines & clean LLM Markdown");
        QString ctaText = QStringLiteral("Browse Photos");

        if (m_mode == AppMode::PdfToMd) {
            iconSvg = Icons::pdfFile();
            dropTitle = QStringLiteral("Drop PDF files here to convert");
            dropSub = QStringLiteral("Multi-page PDFs · Rendered natively & OCR'd with PP-OCRv6\nGenerates clean, token-efficient Markdown for LLMs");
            ctaText = QStringLiteral("Browse PDFs");
        } else if (m_mode == AppMode::WordToMd) {
            iconSvg = Icons::wordFile();
            dropTitle = QStringLiteral("Drop Word documents here to convert");
            dropSub = QStringLiteral("DOCX, DOC, RTF · Headings, tables, lists & links\nEmbedded screenshots automatically OCR'd by PP-OCRv6");
            ctaText = QStringLiteral("Browse Word Files");
        }

        // Icon badge container
        const QRectF iconBox(card.center().x() - 24, card.top() + 26, 48, 48);
        p.setPen(QPen(QColor("#E2E5DC"), 1.0));
        p.setBrush(QColor("#F0F2EC"));
        p.drawRoundedRect(iconBox, 12, 12);

        const QPixmap iconPm = Icons::pixmapFromSvg(iconSvg, QColor("#1D1D1D"), 24);
        p.drawPixmap(QPointF(iconBox.center().x() - 12, iconBox.center().y() - 12), iconPm);

        QFont titleFont("Segoe UI", 10.5, QFont::DemiBold);
        p.setFont(titleFont);
        p.setPen(QColor("#1D1D1D"));
        p.drawText(QRectF(card.left() + 20, card.top() + 86, card.width() - 40, 22),
                   Qt::AlignCenter, dropTitle);

        QFont subFont("Segoe UI", 8.5);
        p.setFont(subFont);
        p.setPen(QColor("#5C6157"));
        p.drawText(QRectF(card.left() + 20, card.top() + 111, card.width() - 40, 38),
                   Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                   dropSub);

        // Marrow signature CTA pill: Ink (#1D1D1D) on Lime (#C1FF72) — 14.3:1 AAA
        const QRectF ctaRect(card.center().x() - 72, card.top() + 162, 144, 30);
        p.setPen(QPen(QColor("#7ED957"), 1.0));
        p.setBrush(QColor("#C1FF72"));
        p.drawRoundedRect(ctaRect, 6, 6);

        QFont ctaFont("Segoe UI", 9, QFont::Bold);
        p.setFont(ctaFont);
        p.setPen(QColor("#1D1D1D"));
        p.drawText(ctaRect, Qt::AlignCenter, ctaText);
        return;
    }

    const double drawW = m_image.width() * m_zoom;
    const double drawH = m_image.height() * m_zoom;
    const double originX = (width() - drawW) * 0.5 + m_panOffset.x();
    const double originY = (height() - drawH) * 0.5 + m_panOffset.y();
    const QRectF imgRect(originX, originY, drawW, drawH);

    // Subtle elevation shadow under document page
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(15, 23, 42, 18));
    p.drawRoundedRect(imgRect.adjusted(-1, 2, 2, 4), 4, 4);

    p.drawImage(imgRect, m_image);

    // Crisp 1px border around photo
    p.setPen(QPen(QColor("#CBD5E1"), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(imgRect);

    // Layout overlays (paragraphs + alignment pills)
    if (m_showOverlays && m_result.valid && !m_result.paragraphs.isEmpty()) {
        p.save();
        p.setClipRect(imgRect.adjusted(-4, -18, 4, 4));

        // Optional faint document text-column guide
        if (m_result.docFrame.isValid()) {
            const QRectF frameRect(
                originX + m_result.docFrame.x() * m_zoom,
                originY + m_result.docFrame.y() * m_zoom,
                m_result.docFrame.width() * m_zoom,
                m_result.docFrame.height() * m_zoom
            );
            p.setPen(QPen(QColor(100, 116, 139, 90), 1.0, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(frameRect);
        }

        QFont badgeFont("Segoe UI", 7, QFont::Bold);
        p.setFont(badgeFont);

        for (const ParagraphInfo& para : m_result.paragraphs) {
            const QColor c = colorForAlignment(para.alignment);
            const QRectF pr(
                originX + para.bbox.x() * m_zoom,
                originY + para.bbox.y() * m_zoom,
                para.bbox.width() * m_zoom,
                para.bbox.height() * m_zoom
            );

            // Paragraph translucent fill + crisp stroke
            QColor fill = c;
            fill.setAlpha(24);
            p.setBrush(fill);
            p.setPen(QPen(c, 1.4));
            p.drawRoundedRect(pr.adjusted(-2, -2, 2, 2), 3, 3);

            // Individual line underlines
            QColor lineC = c;
            lineC.setAlpha(95);
            p.setPen(QPen(lineC, 0.8, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            for (const LineInfo& ln : para.lines) {
                const QRectF lr(
                    originX + ln.bbox.x() * m_zoom,
                    originY + ln.bbox.y() * m_zoom,
                    ln.bbox.width() * m_zoom,
                    ln.bbox.height() * m_zoom
                );
                p.drawRect(lr);
            }

            // Alignment pill tag at top-left of paragraph box
            const QString tag = QStringLiteral("P%1 · %2").arg(para.index + 1).arg(badgeForAlignment(para.alignment));
            const QFontMetrics fm(badgeFont);
            const int tw = fm.horizontalAdvance(tag) + 10;
            const int th = 14;
            const QRectF tagRect(pr.left() - 2, qMax(originY, pr.top() - th - 2), tw, th);

            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawRoundedRect(tagRect, 3, 3);
            p.setPen(Qt::white);
            p.drawText(tagRect, Qt::AlignCenter, tag);
        }

        p.restore();
    }
}

void ImageInspector::wheelEvent(QWheelEvent* event) {
    if (m_image.isNull()) return;
    if (event->angleDelta().y() > 0) {
        zoomIn();
    } else if (event->angleDelta().y() < 0) {
        zoomOut();
    }
    event->accept();
}

void ImageInspector::mousePressEvent(QMouseEvent* event) {
    if (m_image.isNull()) {
        if (event->button() == Qt::LeftButton) {
            emit requestAddPhotos();
        }
        return;
    }
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastMousePos = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
}

void ImageInspector::mouseMoveEvent(QMouseEvent* event) {
    if (m_dragging) {
        const QPoint delta = event->pos() - m_lastMousePos;
        m_lastMousePos = event->pos();
        m_panOffset += QPointF(delta.x(), delta.y());
        update();
    } else if (!m_image.isNull()) {
        setCursor(Qt::OpenHandCursor);
    } else {
        setCursor(Qt::PointingHandCursor);
    }
}

void ImageInspector::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        setCursor(Qt::OpenHandCursor);
    }
}

void ImageInspector::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void ImageInspector::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            paths.append(url.toLocalFile());
        }
    }
    if (!paths.isEmpty()) {
        emit filesDropped(paths);
        event->acceptProposedAction();
    }
}

void ImageInspector::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_fitMode && !m_image.isNull()) {
        m_zoom = computeFitZoom();
        emit zoomChanged(m_zoom);
    }
}
