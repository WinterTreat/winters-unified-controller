#include "Icons.h"

#include "Ui.h"

#include <QImage>
#include <QPainter>

// Visible shape of an image: bounding box and alpha-weighted centroid, in image pixels.
struct InkMetrics { bool valid = false; QPointF bboxCenter, centroid; };

static InkMetrics measureInk(const QImage &img)
{
    int x0 = img.width(), y0 = img.height(), x1 = -1, y1 = -1;
    double sx = 0, sy = 0, sw = 0;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const int a = qAlpha(line[x]);
            if (a < 8) continue;
            x0 = qMin(x0, x); x1 = qMax(x1, x);
            y0 = qMin(y0, y); y1 = qMax(y1, y);
            sx += a * (x + 0.5); sy += a * (y + 0.5); sw += a;
        }
    }
    InkMetrics m;
    if (x1 < 0 || sw <= 0) return m;
    m.valid = true;
    m.bboxCenter = QPointF((x0 + x1 + 1) / 2.0, (y0 + y1 + 1) / 2.0);
    m.centroid = QPointF(sx / sw, sy / sw);
    return m;
}

// Renders the SVG into an image of `size` device pixels, fitted (keeping its aspect) and shifted by `shift`.
static QImage renderTinted(QSvgRenderer &r, const QSizeF &vb, const QSize &size, const QPointF &shift,
                           const QColor &color, qreal dpr)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter ip(&img);
        ip.setRenderHint(QPainter::Antialiasing);
        const QSizeF fit = vb.scaled(QSizeF(size), Qt::KeepAspectRatio);
        r.render(&ip, QRectF(QPointF((size.width() - fit.width()) / 2 + shift.x(),
                                     (size.height() - fit.height()) / 2 + shift.y()), fit));
        ip.setCompositionMode(QPainter::CompositionMode_SourceIn);
        ip.fillRect(img.rect(), color);
    }
    img.setDevicePixelRatio(dpr);
    return img;
}

void Icons::drawTinted(QPainter &p, QSvgRenderer &r, const QRectF &box, const QColor &color, bool trim)
{
    const QSizeF vb = r.viewBoxF().size();
    if (!r.isValid() || vb.isEmpty() || box.isEmpty()) return;

    const qreal dpr = p.device()->devicePixelRatioF();

    if (trim) {
        // Center the VISIBLE shape, not the SVG's viewBox (icons such as the back chevron are drawn off-center
        // inside it). Measure the shape, then render the vector again already shifted by the exact (fractional)
        // amount: snapping to whole pixels would leave it up to half a pixel off. The target is halfway between
        // the bounding-box center and the center of mass, so it looks balanced whatever the shape.
        const QSize size = (box.size() * dpr).toSize();
        const InkMetrics m = measureInk(renderTinted(r, vb, size, QPointF(0, 0), color, dpr));
        if (!m.valid) return;
        const QPointF ink = (m.bboxCenter + m.centroid) / 2.0;
        const QPointF shift(size.width() / 2.0 - ink.x(), size.height() / 2.0 - ink.y());
        p.drawImage(box.topLeft(), renderTinted(r, vb, size, shift, color, dpr));
        return;
    }

    const QSizeF target = vb.scaled(box.size(), Qt::KeepAspectRatio);
    QImage img = renderTinted(r, vb, (target * dpr).toSize(), QPointF(0, 0), color, dpr);
    p.drawImage(QPointF(box.x() + (box.width() - target.width()) / 2,
                        box.y() + (box.height() - target.height()) / 2), img);
}

// ------------------------------------------------------------- mando

GamepadIcon::GamepadIcon(QWidget *parent)
    : QWidget(parent), m_renderer(QStringLiteral(":/icons/gamepad.svg")), m_color(200, 200, 200, 140)
{
    if (!m_renderer.isValid()) qWarning("No se pudo cargar :/icons/gamepad.svg");
}

QSize GamepadIcon::sizeHint() const { return {Ui::px(120), Ui::px(80)}; }

void GamepadIcon::setSource(const QString &svgPath)
{
    if (!m_renderer.load(svgPath) || !m_renderer.isValid()) {
        qWarning("No se pudo cargar %s: se usa el icono por defecto", qPrintable(svgPath));
        m_renderer.load(QStringLiteral(":/icons/gamepad.svg"));
    }
    update();
}

void GamepadIcon::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    Icons::drawTinted(p, m_renderer, QRectF(rect()), m_color);
}

// ------------------------------------------------------- icon picker

GamepadPicker::GamepadPicker(QWidget *parent)
    : QAbstractButton(parent), m_renderer(QStringLiteral(":/icons/gamepad.svg")),
      m_pencil(QStringLiteral(":/icons/edit.svg")), m_color(200, 200, 200, 140), m_overlay(Qt::white)
{
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover);   // repaints when the pointer enters / leaves
    setFocusPolicy(Qt::TabFocus);
}

void GamepadPicker::setSource(const QString &svgPath)
{
    if (!m_renderer.load(svgPath) || !m_renderer.isValid()) {
        qWarning("Could not load %s: using the default icon", qPrintable(svgPath));
        m_renderer.load(QStringLiteral(":/icons/gamepad.svg"));
    }
    update();
}

void GamepadPicker::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool active = underMouse() || hasFocus();
    QColor icon = m_color;
    if (active) {
        QColor back = m_overlay;
        back.setAlpha(isDown() ? 42 : 20);
        p.setPen(Qt::NoPen);
        p.setBrush(back);
        p.drawRoundedRect(QRectF(rect()), Ui::px(6), Ui::px(6));
        icon.setAlphaF(icon.alphaF() * 0.3f);
    }
    const qreal m = Ui::px(2);   // air between the icon and the edge of the hover background
    Icons::drawTinted(p, m_renderer, QRectF(rect()).adjusted(m, m, -m, -m), icon);
    if (active) {
        const qreal side = Ui::px(24);
        const QRectF box((width() - side) / 2, (height() - side) / 2, side, side);
        Icons::drawTinted(p, m_pencil, box, m_overlay, true);
    }
}

// ------------------------------------------------------- botones SVG

SvgButton::SvgButton(const QString &resource, QWidget *parent) : QAbstractButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::TabFocus);
    setIconResource(resource);
    setFixedSize(Ui::px(36), Ui::px(36));
    m_iconSize = Ui::px(m_iconSize);   // the defaults in the header are for 100 %
    m_radius = Ui::px(m_radius);
    setColors(QColor(200, 200, 200), Qt::transparent, QColor(255, 255, 255, 40), QColor(255, 255, 255, 70));
}

void SvgButton::setIconResource(const QString &resource)
{
    const QString path = ":/icons/" + resource;
    if (!m_renderer.load(path)) qWarning("No se pudo cargar %s", qPrintable(path));
    update();
}

void SvgButton::setColors(const QColor &icon, const QColor &bg, const QColor &hover, const QColor &pressed,
                          const QColor &border)
{
    m_icon = icon;
    m_bg = bg;
    m_hover = hover;
    m_pressed = pressed;
    m_border = border;
    update();
}

void SvgButton::setNeutral(const QColor &fg)
{
    auto a = [](QColor c, int alpha) { c.setAlpha(alpha); return c; };
    setColors(fg, a(fg, 20), a(fg, 42), a(fg, 64), a(fg, 30));
}

void SvgButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.45);

    QColor fill = m_bg;
    if (isDown()) fill = m_pressed;
    else if (underMouse()) fill = m_hover;

    // Without a border the background fills the whole button (so its edges are exactly the widget's
    // edges); with a border the 1 px line is centered half a pixel inside.
    const bool hasBorder = m_border.alpha() > 0;
    const QRectF r = hasBorder ? QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5) : QRectF(rect());
    p.setPen(hasBorder ? QPen(m_border, 1) : QPen(Qt::NoPen));
    p.setBrush(fill);
    if (m_shape == Circle) p.drawEllipse(r);
    else p.drawRoundedRect(r, m_radius, m_radius);

    const QSizeF box(m_iconSize, m_iconSize);
    Icons::drawTinted(p, m_renderer, QRectF(QPointF((width() - box.width()) / 2, (height() - box.height()) / 2) + m_iconOffset, box), m_icon, m_trim);
}
