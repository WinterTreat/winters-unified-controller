#include "widgets/ThemedComboBox.h"
#include "theme/Ui.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QFrame>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QWheelEvent>

namespace {

// Drawn over the list. First it makes the two bottom corners transparent (the list's own background is a plain
// rectangle), then the style sheet paints the border (QFrame#comboPopupFrame: no top edge, rounded bottom corners).
class PopupFrame : public QFrame {
public:
    explicit PopupFrame(QWidget *parent) : QFrame(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent *e) override
    {
        const qreal r = Ui::px(4);   // same radius as the field (Theme.cpp)
        const QRectF box(rect());
        QPainterPath inside;           // the rectangle with its bottom corners rounded
        inside.moveTo(box.left(), box.top());
        inside.lineTo(box.right(), box.top());
        inside.lineTo(box.right(), box.bottom() - r);
        inside.arcTo(QRectF(box.right() - 2 * r, box.bottom() - 2 * r, 2 * r, 2 * r), 0, -90);
        inside.lineTo(box.left() + r, box.bottom());
        inside.arcTo(QRectF(box.left(), box.bottom() - 2 * r, 2 * r, 2 * r), 270, -90);
        inside.closeSubpath();
        QPainterPath outside;
        outside.addRect(box);
        outside = outside.subtracted(inside);

        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing);
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.fillPath(outside, Qt::black);
        }
        QFrame::paintEvent(e);
    }
};

}  // namespace

ThemedComboBox::ThemedComboBox(QWidget *parent) : QComboBox(parent)
{
    // With a plain item delegate the style sheet paints the rows; otherwise the desktop style (e.g. Breeze) draws
    // its own light blue hover instead of the accent color.
    setItemDelegate(new QStyledItemDelegate(this));
}

void ThemedComboBox::showPopup()
{
    preparePopup();
    QComboBox::showPopup();
}

// An ignored wheel event goes on to the parent, so the page keeps scrolling.
void ThemedComboBox::wheelEvent(QWheelEvent *ev)
{
    if (m_wheelEnabled) QComboBox::wheelEvent(ev);
    else ev->ignore();
}

// Done once, before the list is shown for the first time (window flags and translucency cannot change afterwards).
void ThemedComboBox::preparePopup()
{
    if (m_container) return;
    QWidget *container = view()->window();   // the popup that holds the list is a window of its own
    if (!container || container == window()) return;
    m_container = container;
    m_container->setWindowFlags(m_container->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    m_container->setAttribute(Qt::WA_TranslucentBackground);
    m_container->setObjectName(QStringLiteral("comboPopup"));
    m_container->setStyleSheet(QStringLiteral("#comboPopup { background: transparent; border: none; }"));

    m_frame = new PopupFrame(m_container);
    m_frame->setObjectName(QStringLiteral("comboPopupFrame"));
    m_frame->setGeometry(m_container->rect());
    m_frame->raise();
    m_container->installEventFilter(this);
}

void ThemedComboBox::setOpen(bool on)
{
    if (property("open").toBool() == on) return;
    setProperty("open", on);
    style()->unpolish(this);
    style()->polish(this);
    update();
}

bool ThemedComboBox::eventFilter(QObject *obj, QEvent *ev)
{
    if (obj == m_container && m_container) {
        switch (ev->type()) {
        case QEvent::Show:
            setOpen(true);
            m_frame->setGeometry(m_container->rect());
            m_frame->raise();
            break;
        case QEvent::Resize:
            m_frame->setGeometry(m_container->rect());
            break;
        case QEvent::Hide:
            setOpen(false);
            break;
        default:
            break;
        }
    }
    return QComboBox::eventFilter(obj, ev);
}
