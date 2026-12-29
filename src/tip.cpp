#include "tip.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

Tip::Tip(QObject *parent) : QObject(parent), m_item(qobject_cast<QQuickItem *>(parent)) {
    if (!m_item)
        return;
    connect(m_item, &QQuickItem::visibleChanged, this, &Tip::tell);
    connect(m_item, &QQuickItem::windowChanged, this, &Tip::tell);
}

Tip::~Tip() {
    if (m_host)
        m_host->drop(this);
}

void Tip::registerType() {
    qmlRegisterUncreatableType<Tip>("Switchboard", 1, 0, "Tip", QStringLiteral("Tip is only attached: Tip.text"));
}

void Tip::setShown(bool on) {
    if (m_shown == on)
        return;
    m_shown = on;
    // (a control that hides its tip while it works still has the pointer: its tip stays closed)
    if (!on && !(m_host && m_host->pointerOn(this)))
        m_dismissed = false;
    emit changed();
    tell();
}

bool Tip::wanted() const { return m_shown && !m_dismissed && !(m_text.isEmpty() && m_keys.isEmpty()) && m_item && m_item->isVisible() && m_item->window(); }

void Tip::tell() {
    if (!m_host) {
        // (most tips never show: nothing is made for them until one does)
        QQmlEngine *engine = m_shown && m_item ? qmlEngine(m_item) : nullptr;
        if (!engine)
            return;
        m_host = TipHost::of(engine);
    }
    m_host->update(this);
}

TipHost *TipHost::of(QQmlEngine *engine) {
    if (auto *host = engine->findChild<TipHost *>(QString(), Qt::FindDirectChildrenOnly))
        return host;
    return new TipHost(engine);
}

TipHost::TipHost(QQmlEngine *engine) : QObject(engine), m_engine(engine) {
    m_delay.setSingleShot(true);
    m_leave.setSingleShot(true);
    m_leave.setInterval(LeaveMs);
    connect(&m_delay, &QTimer::timeout, this, [this] { if (m_next) show(m_next); });
    connect(&m_leave, &QTimer::timeout, this, &TipHost::hide);
    qGuiApp->installEventFilter(this);
}

void TipHost::update(Tip *tip) {
    const bool in = m_wanted.contains(tip);
    if (tip->wanted() != in) {
        if (in)
            m_wanted.removeOne(tip);
        else
            m_wanted.append(tip);
    }
    if (tip == m_current && tip->wanted())
        show(tip); // (its words changed)
    settle();
}

void TipHost::drop(Tip *tip) {
    m_wanted.removeOne(tip);
    m_quiet.removeOne(tip);
    if (m_next == tip)
        m_next = nullptr;
    if (m_current == tip)
        hide();
    settle();
}

bool TipHost::pointerOn(const Tip *tip) const {
    QQuickItem *item = tip->item();
    return item && m_window && item->window() == m_window && item->contains(item->mapFromScene(m_at));
}

void TipHost::pointerAt(QQuickWindow *window, const QPointF &at) {
    m_window = window;
    m_at = at;
    for (Tip *t : QList<Tip *>(m_quiet)) {
        if (pointerOn(t))
            continue;
        m_quiet.removeOne(t);
        if (!t->m_shown)
            t->m_dismissed = false;
    }
}

Tip *TipHost::innermost() const {
    Tip *best = nullptr;
    for (int i = m_wanted.size() - 1; i >= 0; --i) {
        QQuickItem *item = m_wanted[i]->item(); // (null while it is being destroyed)
        if (item && (!best || best->item()->isAncestorOf(item)))
            best = m_wanted[i];
    }
    return best;
}

void TipHost::settle() {
    // (held on the tip itself, unless its item went away under it)
    if (m_held && m_current && m_current->item() && m_current->item()->isVisible())
        return;
    m_held = false;
    Tip *tip = innermost();
    if (tip && tip == m_current) {
        m_next = nullptr;
        m_delay.stop();
        m_leave.stop();
    } else if (tip) {
        m_leave.stop();
        if (tip == m_next && m_delay.isActive())
            return;
        m_next = tip;
        const bool moving = m_current || (m_closed.isValid() && m_closed.elapsed() < DelayMs);
        m_delay.start(moving ? SwitchMs : DelayMs);
    } else {
        m_next = nullptr;
        m_delay.stop();
        if (m_current && !m_leave.isActive())
            m_leave.start();
    }
}

void TipHost::show(Tip *tip) {
    if (!m_popup) {
        QQmlComponent c(m_engine, QUrl(QStringLiteral("qrc:/TipPopup.qml")));
        m_popup = c.create(m_engine->rootContext());
        if (!m_popup) {
            qWarning("TipPopup.qml: %s", qPrintable(c.errorString()));
            return;
        }
        m_popup->setParent(this);
    }
    m_next = nullptr;
    m_leave.stop();
    Tip *before = m_current;
    m_current = tip;
    m_popup->setProperty("parent", QVariant::fromValue(tip->item()));
    m_popup->setProperty("text", tip->text());
    m_popup->setProperty("keys", tip->keys());
    m_popup->setProperty("link", tip->link());
    m_popup->setProperty("note", tip->note());
    m_popup->setProperty("beside", tip->beside());
    m_popup->setProperty("visible", true);
    if (before != tip) {
        if (before) {
            before->m_open = false;
            emit before->openChanged();
        }
        tip->m_open = true;
        emit tip->openChanged();
    }
}

void TipHost::hide() {
    m_held = false;
    m_leave.stop();
    if (!m_current)
        return;
    Tip *tip = m_current;
    m_current = nullptr;
    m_closed.start();
    if (m_popup)
        m_popup->setProperty("visible", false);
    tip->m_open = false;
    emit tip->openChanged();
}

void TipHost::dismiss() {
    const QList<Tip *> all = m_wanted;
    m_wanted.clear();
    m_next = nullptr;
    m_delay.stop();
    for (Tip *t : all) {
        t->m_dismissed = true;
        if (pointerOn(t) && !m_quiet.contains(t))
            m_quiet.append(t);
    }
    hide();
    m_closed.invalidate(); // (the next tip waits its full delay)
}

bool TipHost::onPopup(QObject *window, const QPointF &at) const {
    auto *content = m_popup ? qvariant_cast<QQuickItem *>(m_popup->property("contentItem")) : nullptr;
    QQuickItem *box = content ? content->parentItem() : nullptr;
    return box && box->window() == window && box->contains(box->mapFromScene(at));
}

bool TipHost::eventFilter(QObject *o, QEvent *e) {
    if (e->type() == QEvent::MouseMove || e->type() == QEvent::MouseButtonPress) {
        if (auto *window = qobject_cast<QQuickWindow *>(o))
            pointerAt(window, static_cast<QMouseEvent *>(e)->position());
    } else if (e->type() == QEvent::Leave && o == m_window) {
        pointerAt(nullptr, {});
    }
    if (m_wanted.isEmpty() && !m_current)
        return false;
    switch (e->type()) {
    case QEvent::MouseMove: {
        if (!m_current || !qobject_cast<QQuickWindow *>(o))
            break;
        // On the tip itself it stays (to read it, or to reach a note's link), whatever lies under it.
        const bool on = onPopup(o, static_cast<QMouseEvent *>(e)->position());
        if (on == m_held)
            break;
        m_held = on;
        if (on) {
            m_leave.stop();
            m_delay.stop();
            m_next = nullptr;
        } else {
            settle();
        }
        break;
    }
    case QEvent::MouseButtonPress:
        // (a note's own link takes its click)
        if (qobject_cast<QQuickWindow *>(o) && !(m_current && m_current->note() && onPopup(o, static_cast<QMouseEvent *>(e)->position())))
            dismiss();
        break;
    case QEvent::ShortcutOverride: // (a window's own Esc shortcut waits while a note is open)
        if (qobject_cast<QQuickWindow *>(o) && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape) {
            if (m_current && m_current->note()) {
                e->accept();
                return true;
            }
            dismiss(); // (the shortcut may take the key press)
        }
        break;
    case QEvent::KeyPress:
        if (qobject_cast<QQuickWindow *>(o) && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape) {
            // A note covers what is under it, so Esc closes it alone; a tooltip goes along with
            // whatever Esc closes.
            const bool note = m_current && m_current->note();
            dismiss();
            return note;
        }
        break;
    case QEvent::WindowDeactivate:
    case QEvent::Leave:
        if (m_held && qobject_cast<QQuickWindow *>(o)) {
            m_held = false;
            settle();
        }
        break;
    default:
        break;
    }
    return false;
}
