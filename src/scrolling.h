#pragma once

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QStyleHints>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <cmath>

// How far a mouse wheel's notch scrolls, app-wide: 5 lines (120 px in a ListView or
// Flickable) rather than the platform's usual 3 (72 px), which would make long chats
// hundreds of notches. The chat transcript's wheel no longer scrolls this way:
// TranscriptWheel.qml handles it, writing contentY directly. Every other view
// still uses Qt's native wheel handling, scaled by this (Qt 6.8's Flickable also scales
// a touchpad's steps by it).
// Set before any view is made (a Flickable reads it when created).
namespace Scrolling {
constexpr int WheelLines = 5;

// A touchpad gesture on Wayland (ScrollBegin, ScrollUpdate…, ScrollEnd at the lift) moves the
// view by the compositor's pixels and stops dead at the lift: Qt adds no momentum there (macOS
// sends its own ScrollMomentum events), and Omarchy's Hyprland scales the pixels by 0.4. This
// filter boosts a gesture's pixels and, at the lift, glides on with ScrollMomentum events the
// way macOS does, so every view (native Flickables and the WheelHandlers alike) gets it.
// Mouse wheels (NoScrollPhase) pass untouched.
class TouchpadMomentum : public QObject {
public:
    static constexpr double Gain = 1.5;
    static constexpr double TauMs = 325;      // momentum decays as e^(-t/τ): it travels v·τ
    static constexpr double MinStart = 150;   // px/s at the lift to glide at all
    static constexpr double MaxSpeed = 8000;  // px/s
    static constexpr double StopSpeed = 30;   // px/s
    static constexpr qint64 SampleMs = 100;   // the lift's velocity: the gesture's last 100 ms
    static constexpr qint64 RestMs = 50;      // fingers resting this long before the lift: no glide

    explicit TouchpadMomentum(QObject *parent = nullptr) : QObject(parent) {
        m_timer.setTimerType(Qt::PreciseTimer);
        connect(&m_timer, &QTimer::timeout, this, [this] { tick(); });
    }

    bool gliding() const { return m_timer.isActive(); }

protected:
    bool eventFilter(QObject *watched, QEvent *e) override {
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
            m_rest = {};
            m_count = 0;
            m_last = we->timestamp();
            m_pixels = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
            return false;
        }
        if (we->phase() == Qt::ScrollUpdate) {
            if (!we->pixelDelta().isNull())
                m_pixels = true;
            else if (!m_pixels) // (a phased gesture with angles only: left as it is)
                return false;
            const QPointF want = QPointF(we->pixelDelta()) * Gain + m_rest;
            const QPoint out = want.toPoint();
            m_rest = want - out;
            record(we->timestamp(), out);
            if (out.isNull()) // a sub-pixel frame: its angle delta would jump 12× the travel
                return true;
            send(w, Qt::ScrollUpdate, out, we->timestamp());
            return true;
        }
        // ScrollEnd: the lift
        const QPointF v = liftVelocity(we->timestamp());
        if (std::hypot(v.x(), v.y()) < MinStart || w != m_window || m_modifiers != Qt::NoModifier) // (Ctrl: a zoom)
            return false;
        m_v0 = v;
        m_rest = {};
        m_t = 0;
        m_stamp = we->timestamp();
        m_clock.start();
        const qreal hz = w->screen() ? w->screen()->refreshRate() : 60;
        m_timer.start(qBound(4, int(1000 / qMax<qreal>(hz, 1)), 16));
        return true;
    }

private:
    struct Sample { qint64 at; qint64 dt; QPoint d; };

    void record(qint64 at, QPoint d) {
        m_samples[m_count++ % N] = {at, qMax<qint64>(at - m_last, 0), d};
        m_last = at;
    }

    QPointF liftVelocity(qint64 end) const {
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

    void tick() {
        if (!m_window) {
            m_timer.stop();
            return;
        }
        const double t1 = double(m_clock.elapsed());
        // the travel between the last tick and now: ∫ v0·e^(-t/τ) dt
        const double k = TauMs / 1000.0 * (std::exp(-m_t / TauMs) - std::exp(-t1 / TauMs));
        m_t = t1;
        const QPointF want = m_v0 * k + m_rest;
        const QPoint out = want.toPoint();
        m_rest = want - out;
        const bool done = std::hypot(m_v0.x(), m_v0.y()) * std::exp(-t1 / TauMs) < StopSpeed;
        if (!out.isNull())
            send(m_window, Qt::ScrollMomentum, out, m_stamp + qint64(t1));
        if (done)
            stop();
    }

    void stop() {
        if (!m_timer.isActive())
            return;
        m_timer.stop();
        if (m_window)
            send(m_window, Qt::ScrollEnd, {}, m_stamp + m_clock.elapsed() + 1);
    }

    void send(QWindow *w, Qt::ScrollPhase phase, QPoint pixels, qint64 stamp) {
        // as QtWayland sends a touchpad's: angle = pixels × 12, synthesized (Flickable's pixel path)
        QWheelEvent ev(m_pos, m_global, pixels, pixels * 12, Qt::NoButton, m_modifiers, phase, m_inverted, Qt::MouseEventSynthesizedBySystem,
                       m_device ? m_device.get() : QPointingDevice::primaryPointingDevice());
        ev.setTimestamp(ulong(stamp));
        m_sending = true;
        QCoreApplication::sendEvent(w, &ev);
        m_sending = false;
    }

    static constexpr int N = 16;
    Sample m_samples[N] = {};
    int m_count = 0;
    bool m_pixels = false;
    qint64 m_last = 0;
    QPointF m_rest;
    QPointer<QWindow> m_window;
    QPointF m_pos, m_global;
    QPointer<const QPointingDevice> m_device;
    Qt::KeyboardModifiers m_modifiers;
    bool m_inverted = false;
    bool m_sending = false;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QPointF m_v0;
    double m_t = 0;
    qint64 m_stamp = 0;
};

inline void apply() {
    QGuiApplication::styleHints()->setWheelScrollLines(WheelLines);
#ifndef Q_OS_MACOS // (macOS sends its own momentum, and its pixels are the finger's)
    qApp->installEventFilter(new TouchpadMomentum(qApp));
#endif
}
} // namespace Scrolling
