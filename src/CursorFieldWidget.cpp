#include "CursorFieldWidget.h"

#include <QCursor>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QtMath>

#include <cmath>

namespace {

constexpr int kTrailCount = 28;

QColor lerpColor(const QColor& a, const QColor& b, double t) {
    const double u = qBound(0.0, t, 1.0);
    return QColor(
        qRound(a.red()   + (b.red()   - a.red())   * u),
        qRound(a.green() + (b.green() - a.green()) * u),
        qRound(a.blue()  + (b.blue()  - a.blue())  * u)
    );
}

} // namespace

CursorFieldWidget::CursorFieldWidget(QWidget* parent)
    : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setStyleSheet(QStringLiteral("background: transparent;"));
    setFocusPolicy(Qt::NoFocus);

    m_trail.resize(kTrailCount);

    m_timer.setInterval(16); // ~60 FPS
    connect(&m_timer, &QTimer::timeout, this, &CursorFieldWidget::onTick);
}

void CursorFieldWidget::setActive(bool active) {
    m_active = active;
    if (m_active) {
        if (!m_timer.isActive()) {
            m_timer.start();
        }
    } else {
        m_timer.stop();
        m_presence = 0.0;
        m_cursorInside = false;
        m_trailInitialized = false;
        m_hasSyntheticPreview = false;
        update();
    }
}

void CursorFieldWidget::setSyntheticTrailForPreview(const QVector<QPointF>& points) {
    if (points.isEmpty()) return;
    m_hasSyntheticPreview = true;
    m_cursorInside = true;
    m_trailInitialized = true;
    m_presence = 1.0;

    m_trail.resize(kTrailCount);
    const int n = points.size();
    for (int i = 0; i < kTrailCount; ++i) {
        const double frac = (kTrailCount > 1)
            ? static_cast<double>(i) / static_cast<double>(kTrailCount - 1)
            : 0.0;
        const double idxF = frac * static_cast<double>(n - 1);
        const int idx0 = qBound(0, static_cast<int>(std::floor(idxF)), n - 1);
        const int idx1 = qBound(0, idx0 + 1, n - 1);
        const double u = idxF - static_cast<double>(idx0);
        m_trail[i] = points[idx0] * (1.0 - u) + points[idx1] * u;
    }
    m_cursorRaw = m_trail.first();
    update();
}

QColor CursorFieldWidget::sampleMarrowTrailColor(double t) const {
    // Official Marrow gradient along the trail:
    // Tail (0.0): Lime #C1FF72 -> Leaf #52BE23 -> Spring #7ED957 -> Head (1.0): Lagoon #0097B2
    const QColor lime(0xC1, 0xFF, 0x72);
    const QColor leaf(0x52, 0xBE, 0x23);
    const QColor spring(0x7E, 0xD9, 0x57);
    const QColor lagoon(0x00, 0x97, 0xB2);

    const double u = qBound(0.0, t, 1.0);
    if (u < 0.30) {
        return lerpColor(lime, leaf, u / 0.30);
    }
    if (u < 0.65) {
        return lerpColor(leaf, spring, (u - 0.30) / 0.35);
    }
    return lerpColor(spring, lagoon, (u - 0.65) / 0.35);
}

void CursorFieldWidget::onTick() {
    if (!m_active) return;
    if (m_hasSyntheticPreview) return;

    QWidget* topWin = window();
    if (!isVisible() || !topWin || !topWin->isVisible()) {
        return;
    }

    m_time += 0.025;

    // Safe OS global cursor polling -> local coordinates (never uses QWidget::mapFrom on siblings)
    const QPoint localPt = mapFromGlobal(QCursor::pos());
    const bool inside = rect().contains(localPt);

    if (inside) {
        m_cursorRaw = QPointF(localPt);
        if (!m_trailInitialized || (!m_cursorInside && m_presence < 0.04)) {
            for (QPointF& pt : m_trail) {
                pt = m_cursorRaw;
            }
            m_trailInitialized = true;
        }
        m_cursorInside = true;
    } else {
        m_cursorInside = false;
    }

    const double targetPresence = m_cursorInside ? 1.0 : 0.0;
    const double fadeRate = m_cursorInside ? 0.16 : 0.09;
    m_presence += (targetPresence - m_presence) * fadeRate;

    if (m_presence < 0.008 && !m_cursorInside) {
        m_presence = 0.0;
        m_trailInitialized = false;
        update();
        return;
    }

    if (m_trailInitialized && !m_trail.isEmpty()) {
        // Silky spring-chain follow: head tracks cursor responsively, tail flows behind
        m_trail[0] += (m_cursorRaw - m_trail[0]) * 0.40;
        for (int i = 1; i < m_trail.size(); ++i) {
            const double follow = 0.44 - 0.08 * (static_cast<double>(i) / static_cast<double>(m_trail.size()));
            m_trail[i] += (m_trail[i - 1] - m_trail[i]) * follow;
        }
    }

    update();
}

void CursorFieldWidget::paintEvent(QPaintEvent*) {
    if (!m_active || !m_trailInitialized || m_presence < 0.01 || m_trail.size() < 2) {
        return;
    }

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPointF head = m_trail.first();

    // 1. Soft breathing Marrow aura under the cursor
    const double pulse = 1.0 + 0.04 * std::sin(m_time * 2.2);
    const double auraR = 96.0 * pulse;
    QRadialGradient aura(head, auraR);
    aura.setColorAt(0.0,  QColor(0x00, 0x97, 0xB2, qRound(26.0 * m_presence)));
    aura.setColorAt(0.45, QColor(0x7E, 0xD9, 0x57, qRound(16.0 * m_presence)));
    aura.setColorAt(0.78, QColor(0xC1, 0xFF, 0x72, qRound(8.0 * m_presence)));
    aura.setColorAt(1.0,  QColor(0x52, 0xBE, 0x23, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(aura);
    p.drawEllipse(head, auraR, auraR);

    const int n = m_trail.size();

    // Helper to draw a smooth tapered ribbon pass from tail -> head
    auto drawRibbonPass = [&](double minW, double maxW, double maxAlpha, double widthPow, double alphaPow) {
        p.setBrush(Qt::NoBrush);
        for (int i = n - 2; i >= 0; --i) {
            const QPointF p0 = m_trail[i + 1];
            const QPointF p1 = m_trail[i];
            const double dx = p1.x() - p0.x();
            const double dy = p1.y() - p0.y();
            if (dx * dx + dy * dy < 0.04) continue;

            // t = 1.0 at head, 0.0 at tail
            const double t = 1.0 - (static_cast<double>(i) / static_cast<double>(n - 1));
            const double width = minW + (maxW - minW) * std::pow(t, widthPow);
            const double alpha = maxAlpha * std::pow(t, alphaPow) * m_presence;
            if (alpha < 1.5) continue;

            QColor col = sampleMarrowTrailColor(t);
            col.setAlpha(qBound(0, qRound(alpha), 255));

            QPen pen(col, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);

            // Smooth midpoint quadratic curve between consecutive trail segments
            if (i > 0 && i < n - 2) {
                const QPointF prevMid = (m_trail[i + 2] + m_trail[i + 1]) * 0.5;
                const QPointF nextMid = (m_trail[i + 1] + m_trail[i]) * 0.5;
                QPainterPath seg;
                seg.moveTo(prevMid);
                seg.quadTo(m_trail[i + 1], nextMid);
                p.drawPath(seg);
            } else {
                p.drawLine(p0, p1);
            }
        }
    };

    // 2. Wide atmospheric Marrow color wake
    drawRibbonPass(8.0, 42.0, 30.0, 1.25, 1.55);

    // 3. Silky mid-body Marrow theme ribbon
    drawRibbonPass(3.0, 16.0, 86.0, 1.35, 1.45);

    // 4. Crisp luminous center filament
    drawRibbonPass(1.4, 5.2, 145.0, 1.55, 1.65);
}
