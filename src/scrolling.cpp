#include "scrolling.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QScopedValueRollback>
#include <QStyleHints>
#include <cmath>

namespace Scrolling {

TouchpadMomentum::TouchpadMomentum(QObject *parent) : QObject(parent) {}

bool TouchpadMomentum::eventFilter(QObject *watched, QEvent *e) {
    if (m_sending)
        return false;
    switch (e->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::TouchBegin:
    case QEvent::KeyPress:
        stop();
        return false;
    case QEvent::Wheel:
        break;
    default:
        return false;
    }
    auto *w = qobject_cast<QWindow *>(watched);
    if (!w)
        return false;
    auto *we = static_cast<QWheelEvent *>(e);
    if (we->phase() == Qt::NoScrollPhase || we->phase() == Qt::ScrollMomentum) {
        stop();
        return false;
    }
    m_pos = we->position();
    m_global = we->globalPosition();
    m_device = we->pointingDevice();
    m_modifiers = we->modifiers();
    m_inverted = we->inverted();
    if (we->phase() == Qt::ScrollBegin) {
        stop();
        m_window = w;
        m_rest = m_angleRest = {};
        m_count = 0;
        m_last = we->timestamp();
        return false;
    }
    if (we->phase() == Qt::ScrollUpdate) {
        if (we->pixelDelta().isNull()) {
            // QtWayland's sub-pixel frame (its rounding carries over, its angle is < 12) would
            // make the WheelHandlers jump by the angle; anything larger is a real step (a notch)
            const QPoint a = we->angleDelta();
            if (qAbs(a.x()) >= 12 || qAbs(a.y()) >= 12)
                return false;
            record(we->timestamp(), {});
            return true;
        }
        const QPointF want = QPointF(we->pixelDelta()) * Gain + m_rest;
        const QPoint out = want.toPoint();
        m_rest = want - out;
        record(we->timestamp(), out);
        if (!out.isNull())
            send(w, Qt::ScrollUpdate, out, we->timestamp());
        return true;
    }
    // ScrollEnd: the lift (no glide with Ctrl, a zoom, or another modifier held)
    const QPointF v = liftVelocity(we->timestamp());
    const auto held = Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier;
    if (std::hypot(v.x(), v.y()) < MinStart || w != m_window || (m_modifiers & held))
        return false;
    m_v0 = v;
    m_rest = {};
    m_t = 0;
    m_stamp = we->timestamp();
    m_glide.start();
    return true;
}

void TouchpadMomentum::record(qint64 at, QPoint d) {
    m_samples[m_count++ % N] = {at, qMax<qint64>(at - m_last, 0), d};
    m_last = at;
}

QPointF TouchpadMomentum::liftVelocity(qint64 end) const {
    QPointF sum;
    qint64 span = 0;
    const int n = qMin(m_count, N);
    for (int i = 1; i <= n; ++i) {
        const Sample &s = m_samples[(m_count - i) % N];
        if (i == 1 && end - s.at > RestMs)
            return {};
        if (end - s.at > SampleMs)
            break;
        sum += QPointF(s.d);
        span += s.dt;
    }
    if (span <= 0)
        return {};
    QPointF v = sum * (1000.0 / span);
    const double speed = std::hypot(v.x(), v.y());
    if (speed > MaxSpeed)
        v *= MaxSpeed / speed;
    return v;
}

void TouchpadMomentum::tick(int ms) {
    if (!m_window) {
        m_glide.stop();
        return;
    }
    const double t1 = ms;
    // the travel since the last frame: ∫ v0·e^(-t/τ) dt
    const double k = TauMs / 1000.0 * (std::exp(-m_t / TauMs) - std::exp(-t1 / TauMs));
    m_t = t1;
    const QPointF want = m_v0 * k + m_rest;
    const QPoint out = want.toPoint();
    m_rest = want - out;
    if (!out.isNull())
        send(m_window, Qt::ScrollMomentum, out, m_stamp + ms);
    if (std::hypot(m_v0.x(), m_v0.y()) * std::exp(-t1 / TauMs) < StopSpeed)
        stop();
}

void TouchpadMomentum::stop() {
    if (!gliding())
        return;
    const qint64 at = m_stamp + m_glide.currentTime() + 1;
    m_glide.stop();
    if (m_window)
        send(m_window, Qt::ScrollEnd, {}, at);
}

void TouchpadMomentum::send(QWindow *w, Qt::ScrollPhase phase, QPoint pixels, qint64 stamp) {
    // the angle: what QtWebEngine scrolls by (angle / 120 × lines × 20 CSS px, it reads no
    // pixels), so a web view moves as far as the pixels; every other view reads the pixels
    const QPointF angle = QPointF(pixels) * (120.0 / (QGuiApplication::styleHints()->wheelScrollLines() * 20)) + m_angleRest;
    const QPoint a = angle.toPoint();
    m_angleRest = angle - a;
    QWheelEvent ev(m_pos, m_global, pixels, a, Qt::NoButton, m_modifiers, phase, m_inverted, Qt::MouseEventSynthesizedBySystem,
                   m_device ? m_device.get() : QPointingDevice::primaryPointingDevice());
    ev.setTimestamp(ulong(stamp));
    const QScopedValueRollback<bool> guard(m_sending, true);
    QCoreApplication::sendEvent(w, &ev);
}

void apply() {
    QGuiApplication::styleHints()->setWheelScrollLines(WheelLines);
#ifndef Q_OS_MACOS // (macOS sends its own momentum, and its pixels are the finger's)
    qApp->installEventFilter(new TouchpadMomentum(qApp));
#endif
}

} // namespace Scrolling
