#include "widgets/DeviceCard.h"
#include "widgets/Icons.h"
#include "theme/Theme.h"
#include "widgets/ToggleSwitch.h"
#include "theme/Ui.h"

#include <QApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QResizeEvent>
#include <QStyle>
#include <QVBoxLayout>

static int actionBtn() { return Ui::px(28); }   // lado del cuadrado coloreado de editar / eliminar
static int actionGap() { return Ui::px(2); }    // separación entre esos cuadrados

int DeviceCard::baseSize() { return Ui::px(216); }

// Label that always shows ONE line: what does not fit is replaced by "…" ("8BitDo Ultimate 2C Wir…").
// Keeping the name at a constant height is what keeps the controller icon in the same place in every card.
class ElidedLabel : public QLabel {
public:
    explicit ElidedLabel(const QString &text, QWidget *parent = nullptr) : QLabel(text, parent), m_full(text)
    {
        setWordWrap(false);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // the width comes from the card, not from the text
        setToolTip(text);                                          // the full name is still one hover away
    }

protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QLabel::resizeEvent(e);
        refresh();
    }
    bool event(QEvent *e) override
    {
        const bool r = QLabel::event(e);
        // The font comes from the stylesheet, so it can change after construction (polish, theme, "off" state).
        if (e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange || e->type() == QEvent::Polish)
            refresh();
        return r;
    }

private:
    void refresh()
    {
        const QString t = fontMetrics().elidedText(m_full, Qt::ElideRight, contentsRect().width());
        if (t != text()) setText(t);
    }

    QString m_full;
};

static void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

// Botón de solo icono (SVG) con fondo tenue al pasar el ratón. El fondo es un cuadrado.
static void tintIconButton(SvgButton *b, const QColor &color)
{
    QColor hover = color, pressed = color;
    hover.setAlpha(42);
    pressed.setAlpha(70);
    b->setColors(color, Qt::transparent, hover, pressed);
}

static SvgButton *makeIconButton(const QString &svg, const QColor &color)
{
    auto *b = new SvgButton(svg);
    b->setFixedSize(actionBtn(), actionBtn());
    b->setIconSize(Ui::px(26));
    tintIconButton(b, color);
    return b;
}

DeviceCard::DeviceCard(const DeviceInfo &d, const Theme *theme, QWidget *parent)
    : QFrame(parent), m_theme(theme), m_fg(theme->foreground()), m_enabled(d.enabled)
{
    setObjectName("card");
    setFixedSize(baseSize(), baseSize());

    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Ui::px(14), Ui::px(12), Ui::px(14), Ui::px(10));
    v->setSpacing(Ui::px(4));

    // Arriba: nombre
    m_name = new ElidedLabel(d.name);
    m_name->setObjectName("cardName");
    v->addWidget(m_name, 0, Qt::AlignTop);

    // Centro: icono
    m_icon = new GamepadIcon;
    m_icon->setSource(m_theme->gamepadSvgPath());
    m_icon->setFixedSize(Ui::px(140), Ui::px(84));                 // mismo tamaño en todos los recuadros
    v->addStretch(1);
    v->addWidget(m_icon, 0, Qt::AlignHCenter);
    v->addStretch(1);

    // Abajo: editar / eliminar a la izquierda, toggle a la derecha
    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(actionGap());
    auto *edit = m_edit = makeIconButton("edit.svg", m_theme->accentText());
    edit->setToolTip(tr("Edit"));
    auto *del = makeIconButton("delete.svg", QColor("#e5534b"));
    del->setToolTip(tr("Delete"));
    m_toggle = new ToggleSwitch;
    m_toggle->setToolTip(tr("Enable / disable this controller"));
    m_toggle->setChecked(d.enabled);
    bottom->addWidget(edit);
    bottom->addWidget(del);
    bottom->addStretch(1);
    bottom->addWidget(m_toggle);
    v->addLayout(bottom);

    connect(edit, &QAbstractButton::clicked, this, &DeviceCard::editRequested);
    connect(del, &QAbstractButton::clicked, this, &DeviceCard::deleteRequested);
    connect(m_toggle, &QAbstractButton::toggled, this, [this](bool on) {
        m_enabled = on;
        updateLook();
        emit toggled(on);
    });

    connect(m_theme, &Theme::gamepadChanged, this, &DeviceCard::reloadGamepad);   // color / SVG chosen in Options

    updateLook();
}

void DeviceCard::reloadGamepad()
{
    m_icon->setSource(m_theme->gamepadSvgPath());
    updateLook();
}

void DeviceCard::updateLook()
{
    m_name->setProperty("off", !m_enabled);
    repolish(m_name);
    QColor c = m_connected ? m_theme->accentText() : m_fg;
    c.setAlpha(Theme::boost(m_enabled ? (m_connected ? 255 : 150) : 70, 0.65));
    m_icon->setColor(c);
    tintIconButton(m_edit, m_theme->accentText());
    m_icon->setToolTip(m_connected ? tr("Captured by Winter's Unified Controller") : tr("Not captured"));
}

void DeviceCard::setForeground(const QColor &fg)
{
    m_fg = fg;
    updateLook();
}

void DeviceCard::setConnected(bool connected)
{
    if (m_connected == connected) return;
    m_connected = connected;
    updateLook();
}

// Buttons and toggle keep their own clicks: a drag only starts on the rest of the card.
void DeviceCard::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return QFrame::mousePressEvent(e);
    m_pressed = true;
    m_pressAt = e->position().toPoint();
    e->accept();
}

void DeviceCard::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_pressed) return;
    if (!m_dragging) {
        if ((e->position().toPoint() - m_pressAt).manhattanLength() < QApplication::startDragDistance()) return;
        m_dragging = true;
        setCursor(Qt::ClosedHandCursor);
        emit dragStarted(m_pressAt);
    }
    emit dragMoved(e->globalPosition().toPoint());
}

void DeviceCard::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return QFrame::mouseReleaseEvent(e);
    m_pressed = false;
    if (!m_dragging) return;
    m_dragging = false;
    unsetCursor();
    emit dragFinished(e->globalPosition().toPoint());   // may rebuild the cards (this one included)
}
