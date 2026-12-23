#include "theme/BlurBehind.h"
#include "theme/Theme.h"
#include "theme/Ui.h"
#include "widgets/Icons.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QLineEdit>
#include <QPainterPath>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#ifdef WINTERS_BLUR
#include <KWindowEffects>
#endif

bool BlurBehind::available()
{
#ifdef WINTERS_BLUR
    return KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
#else
    return false;
#endif
}

BlurBehind::BlurBehind(QWidget *window, const Theme *theme) : QObject(window), m_window(window), m_theme(theme)
{
    window->installEventFilter(this);
    schedule();
}

// UpdateRequest arrives at the window whenever anything inside repaints: scrolling, changing screen, adding or
// removing a row... so it is the only thing to watch besides the window itself being shown or resized.
bool BlurBehind::eventFilter(QObject *obj, QEvent *ev)
{
    if (ev->type() == QEvent::UpdateRequest || ev->type() == QEvent::Resize || ev->type() == QEvent::Show) schedule();
    return QObject::eventFilter(obj, ev);
}

void BlurBehind::schedule()
{
    if (m_pending) return;
    m_pending = true;
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        update();
    });
}

static bool isElement(const QWidget *w)
{
    if (w->objectName() == "card" || w->objectName() == "panel" || w->objectName() == "banner") return true;
    if (qobject_cast<const QCheckBox *>(w) || qobject_cast<const GamepadPicker *>(w)) return false;   // no box of their own
    return qobject_cast<const QAbstractButton *>(w) || qobject_cast<const QLineEdit *>(w)
        || qobject_cast<const QComboBox *>(w);
}

QRegion BlurBehind::elements() const
{
    QRegion out;
    for (const QWidget *w : m_window->findChildren<QWidget *>()) {
        // Separate windows (dialogs, popups) have their own surface.
        if (w->window() != m_window || !w->isVisible() || !isElement(w)) continue;
        QPainterPath path;
        const int radius = Ui::px(w->objectName() == "card" || w->objectName() == "panel" ? 6 : 4);
        path.addRoundedRect(QRectF(w->rect()), radius, radius);
        QRegion r(path.toFillPolygon().toPolygon());
        // Cut to what is really shown: every parent clips its children (scroll areas), and may have a mask.
        QPoint offset;
        for (const QWidget *c = w; c != m_window; c = c->parentWidget()) {
            offset += c->pos();
            const QWidget *p = c->parentWidget();
            QRegion shown(p->rect());
            if (!p->mask().isEmpty()) shown &= p->mask();
            r &= shown.translated(-offset);
        }
        out += r.translated(offset);
    }
    return out;
}

void BlurBehind::update()
{
    const QRegion region = m_theme->opacity() < 100 ? elements() : QRegion();
    if (region == m_region || !m_window->windowHandle()) return;
    m_region = region;
#ifdef WINTERS_BLUR
    // An empty region would mean "blur the whole window", so it has to turn the effect off instead.
    KWindowEffects::enableBlurBehind(m_window->windowHandle(), !region.isEmpty(), region);
#endif
    m_window->update();   // the compositor applies the new region with the next frame
}
