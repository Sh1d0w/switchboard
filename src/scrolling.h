#pragma once

#include <QAbstractAnimation>
#include <QPointer>
#include <QWheelEvent>
#include <QWindow>

// How far a mouse wheel's notch scrolls, app-wide: 5 lines (120 px in a ListView or
// Flickable) rather than the platform's usual 3 (72 px), which would make long chats
// hundreds of notches. The chat transcript and a pull request's Overview write contentY
// themselves, the same 120 px (TranscriptWheel.qml, PullDetail.qml); most other views use
// Qt's native wheel handling, scaled by this (Qt 6.8's Flickable also scales a touchpad's
// steps by it).
// Set before any view is made (a Flickable reads it when created, WebEngine only once).
namespace Scrolling {
constexpr int WheelLines = 5;

// Wayland touchpad swipes: QtWayland adds no momentum after the lift (macOS sends its own) and
// Omarchy's Hyprland scales the pixels by 0.4. This boosts a swipe's pixels and glides on with
// ScrollMomentum events after the lift, for every view. Phase-less events (wheels; X11 and
// Windows touchpads) pass untouched. Resting fingers can't stop a glide: QtWayland gets no
// hold gestures.
class TouchpadMomentum : public QObject {
public:
    static constexpr double Gain = 1.5;
    static constexpr double TauMs = 325;   // decays as e^(-t/τ): travels v·τ
    static constexpr double MinStart = 150; // px/s at the lift
    static constexpr double MaxSpeed = 8000;
    static constexpr double StopSpeed = 30;
    static constexpr qint64 SampleMs = 100; // the lift's velocity: the swipe's last 100 ms
    static constexpr qint64 RestMs = 50;    // fingers resting this long before the lift: no glide

    explicit TouchpadMomentum(QObject *parent = nullptr);
    bool gliding() const { return m_glide.state() == QAbstractAnimation::Running; }

protected:
    bool eventFilter(QObject *watched, QEvent *e) override;

private:
    struct Sample { qint64 at; qint64 dt; QPoint d; };
    // (Qt Quick's animation driver: a step a frame)
    struct Glide : QAbstractAnimation {
        TouchpadMomentum *owner;
        explicit Glide(TouchpadMomentum *o) : owner(o) {}
        int duration() const override { return -1; }
        void updateCurrentTime(int ms) override { owner->tick(ms); }
    };

    void record(qint64 at, QPoint d);
    QPointF liftVelocity(qint64 end) const;
    void tick(int ms);
    void stop();
    void send(QWindow *w, Qt::ScrollPhase phase, QPoint pixels, qint64 stamp);

    static constexpr int N = 16;
    Sample m_samples[N] = {};
    int m_count = 0;
    qint64 m_last = 0;
    QPointF m_rest, m_angleRest;
    QPointer<QWindow> m_window;
    QPointF m_pos, m_global;
    QPointer<const QPointingDevice> m_device;
    Qt::KeyboardModifiers m_modifiers;
    bool m_inverted = false;
    bool m_sending = false;
    Glide m_glide{this};
    QPointF m_v0;
    double m_t = 0;
    qint64 m_stamp = 0;
};

void apply();
} // namespace Scrolling
