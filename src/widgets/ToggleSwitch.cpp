#include "widgets/ToggleSwitch.h"
#include "theme/Theme.h"

#include <QPainter>

ToggleSwitch::ToggleSwitch(QWidget *parent) : QAbstractButton(parent), m_anim(this, "offset")
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(sizeHint());
    m_anim.setDuration(140);
    m_anim.setEasingCurve(QEasingCurve::InOutQuad);
    // toggled() cubre tanto los clics como setChecked(); checkStateSet() no se llama en los clics.
    connect(this, &QAbstractButton::toggled, this, &ToggleSwitch::animateTo);
}

void ToggleSwitch::animateTo(bool on)
{
    const qreal target = on ? 1.0 : 0.0;
    if (!isVisible()) { setOffset(target); return; }   // estado inicial: sin animación
    m_anim.stop();
    m_anim.setStartValue(m_offset);
    m_anim.setEndValue(target);
    m_anim.start();
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.45);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);

    const QColor off = Theme::tint(QColor(128, 128, 128), 120), on = Theme::accent();
    auto mix = [&](int a, int b) { return int(a + (b - a) * m_offset); };
    const QColor track(mix(off.red(), on.red()), mix(off.green(), on.green()),
                       mix(off.blue(), on.blue()), mix(off.alpha(), on.alpha()));

    // A faint outline keeps the track visible when the accent color is close to the window background.
    p.setPen(QPen(QColor(128, 128, 128, 110), 1));
    p.setBrush(track);
    p.drawRoundedRect(r, r.height() / 2, r.height() / 2);

    // The knob is white while off and takes the readable color for the accent while on (dark on a white or yellow
    // track, so it never disappears into it).
    const QColor knobOn = Theme::onAccent();
    const QColor knob(mix(255, knobOn.red()), mix(255, knobOn.green()), mix(255, knobOn.blue()));
    const qreal m = Ui::px(3);   // gap between the track and the knob
    const qreal d = r.height() - 2 * m;
    const qreal x = r.left() + m + m_offset * (r.width() - d - 2 * m);
    p.setPen(Qt::NoPen);
    p.setBrush(knob);
    p.drawEllipse(QRectF(x, r.top() + m, d, d));
}

// ---------------------------------------------------------------------------------------------

ToggleBox::ToggleBox(QWidget *parent) : QAbstractButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::TabFocus);
    setFixedSize(sizeHint());
}

void ToggleBox::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.45);

    // The grey box is always the full size of the widget; when enabled, the accent-colored square is drawn inside it,
    // a few pixels smaller, so the grey shows around it like a frame.
    const QRectF box(rect());
    QColor base = Theme::tint(QColor(128, 128, 128), 110);
    if (!isDown() && underMouse()) base = Theme::tint(QColor(128, 128, 128), 150);

    p.setPen(Qt::NoPen);
    p.setBrush(base);
    p.drawRoundedRect(box, Ui::px(6), Ui::px(6));

    if (isChecked()) {
        QColor fill = Theme::accent();
        if (isDown()) fill = Theme::accentPressed();
        else if (underMouse()) fill = Theme::accentHover();
        p.setBrush(fill);
        const int inset = boxInset();
        p.drawRoundedRect(box.adjusted(inset, inset, -inset, -inset), Ui::px(3), Ui::px(3));
    }
}
