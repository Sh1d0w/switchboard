#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <qqml.h>

class QQmlEngine;
class TipHost;

// The app's tooltip, attached to the item it is about:
//   Tip.shown: hover.hovered; Tip.text: qsTr("Settings"); Tip.keys: "Ctrl+,"
// One popup (TipPopup.qml) shows them all, one at a time: with the pointer on a chip in a card,
// the chip's, not the card's. note: a help note instead (InfoTip.qml), with a link to the docs.
class Tip : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY changed)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
    Q_PROPERTY(QString keys READ keys WRITE setKeys NOTIFY changed)
    Q_PROPERTY(bool note READ note WRITE setNote NOTIFY changed)
    Q_PROPERTY(bool beside READ beside WRITE setBeside NOTIFY changed) // (to its right: in a column of icons)
    Q_PROPERTY(QString link READ link WRITE setLink NOTIFY changed)
    Q_PROPERTY(bool open READ open NOTIFY openChanged) // (on screen now)
public:
    explicit Tip(QObject *parent);
    ~Tip() override;
    static Tip *qmlAttachedProperties(QObject *o) { return new Tip(o); }
    static void registerType();

    bool shown() const { return m_shown; }
    void setShown(bool on);
    QString text() const { return m_text; }
    void setText(const QString &text) { set(m_text, text); }
    QString keys() const { return m_keys; }
    void setKeys(const QString &keys) { set(m_keys, keys); }
    bool note() const { return m_note; }
    void setNote(bool on) { set(m_note, on); }
    bool beside() const { return m_beside; }
    void setBeside(bool on) { set(m_beside, on); }
    QString link() const { return m_link; }
    void setLink(const QString &link) { set(m_link, link); }
    bool open() const { return m_open; }
    QQuickItem *item() const { return m_item; }

signals:
    void changed();
    void openChanged();

private:
    friend class TipHost;
    template <typename T> void set(T &field, const T &value) {
        if (field == value)
            return;
        field = value;
        emit changed();
        tell();
    }
    bool wanted() const;
    void tell();
    QPointer<QQuickItem> m_item;
    QPointer<TipHost> m_host;
    bool m_shown = false, m_note = false, m_beside = false, m_open = false;
    bool m_dismissed = false; // (a click or Esc closed it: not again until the pointer has left)
    QString m_text, m_keys, m_link;
};

QML_DECLARE_TYPEINFO(Tip, QML_HAS_ATTACHED_PROPERTIES)

// Shows an engine's tips in its one popup.
class TipHost : public QObject {
    Q_OBJECT
public:
    static constexpr int DelayMs = 500;  // before the first
    static constexpr int SwitchMs = 80;  // from one to the next (the pointer may only be crossing it)
    static constexpr int LeaveMs = 200;  // after the pointer left: time to reach the tip itself
    static TipHost *of(QQmlEngine *engine);
    void update(Tip *tip);
    void drop(Tip *tip);
    bool pointerOn(const Tip *tip) const;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    explicit TipHost(QQmlEngine *engine);
    void settle();
    Tip *innermost() const;
    void show(Tip *tip);
    void hide();
    void dismiss();
    bool onPopup(QObject *window, const QPointF &at) const;
    QQmlEngine *m_engine;
    QPointer<QObject> m_popup;
    void pointerAt(QQuickWindow *window, const QPointF &at);
    QList<Tip *> m_wanted; // the latest last
    QList<Tip *> m_quiet;  // dismissed, the pointer still on them
    QPointer<QQuickWindow> m_window; // where the pointer is
    QPointF m_at;
    Tip *m_current = nullptr, *m_next = nullptr;
    bool m_held = false; // the pointer is on the tip itself
    QTimer m_delay, m_leave;
    QElapsedTimer m_closed;
};
