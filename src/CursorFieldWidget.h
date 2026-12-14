#pragma once

#include <QColor>
#include <QPointF>
#include <QTimer>
#include <QVector>
#include <QWidget>

// Silky 60 FPS Marrow-themed background cursor trail.
// Sits behind the Main Menu cards and renders a smooth Lagoon -> Spring -> Leaf -> Lime
// fluid light ribbon that follows the user's cursor and dissolves gracefully at rest.
// Completely transparent to mouse events so it never blocks clicks or drag-and-drop.
class CursorFieldWidget : public QWidget {
    Q_OBJECT
public:
    explicit CursorFieldWidget(QWidget* parent = nullptr);

    void setActive(bool active);
    void setSyntheticTrailForPreview(const QVector<QPointF>& points);

protected:
    void paintEvent(QPaintEvent* event) override;

private slots:
    void onTick();

private:
    QColor sampleMarrowTrailColor(double t) const;

    QTimer m_timer;
    QVector<QPointF> m_trail;

    bool m_active = false;
    bool m_hasSyntheticPreview = false;
    bool m_cursorInside = false;
    bool m_trailInitialized = false;
    QPointF m_cursorRaw;
    double m_presence = 0.0; // Smooth 0..1 fade as cursor enters/leaves
    double m_time = 0.0;
};
