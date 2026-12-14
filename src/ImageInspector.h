#pragma once

#include "Models.h"

#include <QImage>
#include <QPoint>
#include <QWidget>

class ImageInspector : public QWidget {
    Q_OBJECT
public:
    explicit ImageInspector(QWidget* parent = nullptr);

    void setPhoto(const QString& filePath, const OcrResult& result);
    void setImage(const QImage& image, const OcrResult& result);
    void setMode(AppMode mode);
    void clear();

    void setShowOverlays(bool show);
    bool showOverlays() const { return m_showOverlays; }

    void zoomIn();
    void zoomOut();
    void zoomReset();
    void zoomFit();
    double zoomFactor() const { return m_zoom; }

signals:
    void zoomChanged(double zoom);
    void filesDropped(const QStringList& paths);
    void requestAddPhotos();

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    double computeFitZoom() const;
    QColor colorForAlignment(const QString& alignment) const;
    QString badgeForAlignment(const QString& alignment) const;

    QImage m_image;
    OcrResult m_result;
    AppMode m_mode = AppMode::PhotoToText;
    bool m_showOverlays = true;
    bool m_fitMode = true;
    double m_zoom = 1.0;
    QPointF m_panOffset;
    bool m_dragging = false;
    QPoint m_lastMousePos;
};
