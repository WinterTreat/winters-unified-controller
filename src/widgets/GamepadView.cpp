#include "widgets/GamepadView.h"
#include "input/ControllerMonitor.h"
#include "theme/Theme.h"
#include "widgets/Icons.h"

#include <QPainter>
#include <QPainterPath>

#include <linux/input-event-codes.h>

#include <QtMath>

#include <cmath>

// ---- Layout -------------------------------------------------------------------------------------------------
// Everything is in the coordinates of pad-*.svg (1024 x 1024): x grows to the right, y downwards; the controller is
// centered on x = 512. At the default window size 4 units are about 3 pixels.
namespace {
const QRectF kView(24, 136, 976, 754);    // visible area: the controller plus LT / LB / RT / RB

const QPointF kFace(755, 437);            // center of the A / B / X / Y diamond
const qreal kFaceSpread = 56;             // distance from that center to each button
const qreal kFaceRadius = 29;

const QPointF kCenter(512, 367);          // the Home button; Minus and Plus are at the same height
const qreal kCenterSpacing = 74;          // distance from Home to Minus and to Plus
const qreal kCenterRadius = 25;

const QPointF kDpad(406.5, 572);
const qreal kDpadArm = 64;                // from the center to the tip of an arm
const qreal kDpadHalf = 22;               // half the width of an arm

const QPointF kLeftStick(269, 437), kRightStick(617.5, 572);
const qreal kStickRing = 64, kStickCap = 43, kStickTravel = 26;

// Exact position of each stick, under the controller.
const QPointF kLeftDot(442, 768), kRightDot(582, 768);
const qreal kDotRing = 58, kDot = 9, kRingDot = 7;

const QRectF kLT(34, 201, 104, 66);       // x, y, width, height. RT / RB are mirrored
const QRectF kLB(34, 278, 104, 54);       // LB ends at the ear's base, LT sits right above it

const int kButtonFont = 29, kShoulderFont = 32;

const qreal kSize = 0.81;                 // the whole controller, relative to the biggest it could be drawn
const qreal kDotsDrop = 18, kDotsGap = 18;   // screen pixels: the two dots, this much lower and further apart
const qreal kShouldersLift = 18;          // screen pixels: LT / LB / RT / RB, this much higher

const qreal kEdge = 3;                    // width of the border of every control
const qreal kEdgeMix = 0.41;              // its grey: this much of the foreground over the background
}  // namespace

GamepadView::GamepadView(const ControllerMonitor *monitor, Theme *theme, QWidget *parent)
    : QWidget(parent), m_monitor(monitor), m_theme(theme),
      m_body(QStringLiteral(":/icons/pad-body.svg")), m_outline(QStringLiteral(":/icons/pad-outline.svg"))
{
    connect(monitor, &ControllerMonitor::inspected, this, QOverload<>::of(&QWidget::update));
    if (m_stats) connect(monitor, &ControllerMonitor::inspected, this, [this] { ++m_reports; });
    connect(theme, &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

void GamepadView::setExtraHeight(int h)
{
    if (h == m_extraHeight) return;
    m_extraHeight = h;
    update();
}

void GamepadView::paintEvent(QPaintEvent *)
{
    QElapsedTimer paintClock;
    paintClock.start();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF &view = kView;
    // Sized against the height the widget would have without the frame around the list above it, and never
    // bigger than what really fits.
    const qreal fit = qMin(width() / view.width(), height() / view.height());
    const qreal full = qMin(width() / view.width(), (height() + m_extraHeight) / view.height());
    const qreal k = qMin(fit, kSize * full);
    const QRectF box((width() - view.width() * k) / 2, (height() - view.height() * k) / 2,
                     view.width() * k, view.height() * k);

    const QColor fg = m_theme->foreground(), accent = Theme::accent();
    auto alpha = [&fg](int a) { QColor c = fg; c.setAlpha(a); return c; };
    const QColor bg = m_theme->background();
    auto blend = [&](qreal t) {   // opaque mix of the background and the foreground
        return QColor(qRound(bg.red() + (fg.red() - bg.red()) * t), qRound(bg.green() + (fg.green() - bg.green()) * t),
                      qRound(bg.blue() + (fg.blue() - bg.blue()) * t));
    };
    // Opaque and the same whether pressed or not: it is drawn over the accent, which therefore stays inside it.
    const QPen edge(blend(kEdgeMix), kEdge);
    // The SVGs are 1024 x 1024: where that whole square falls on the widget.
    const QRectF svg(box.topLeft() - view.topLeft() * k, QSizeF(1024, 1024) * k);

    // The two SVG layers are rebuilt only when the size, the screen scale or the colors change.
    const qreal dpr = devicePixelRatioF();
    const QSize pixels(qCeil(width() * dpr), qCeil(height() * dpr));
    const QColor bodyColor = alpha(22), outlineColor = blend(1.0 / 3);
    if (m_bodyLayer.size() != pixels || m_bodyLayer.devicePixelRatio() != dpr || m_layerRect != svg
        || m_bodyColor != bodyColor.rgba() || m_outlineColor != outlineColor.rgba()) {
        auto layer = [&](QSvgRenderer &renderer, const QColor &color) {
            QPixmap pm(pixels);
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::transparent);
            QPainter lp(&pm);
            Icons::drawTinted(lp, renderer, svg, color);
            return pm;
        };
        m_bodyLayer = layer(m_body, bodyColor);
        m_outlineLayer = layer(m_outline, outlineColor);
        m_layerRect = svg;
        m_bodyColor = bodyColor.rgba();
        m_outlineColor = outlineColor.rgba();
    }
    p.drawPixmap(0, 0, m_bodyLayer);

    p.translate(box.topLeft());
    p.scale(k, k);
    p.translate(-view.topLeft());
    QFont font = p.font();
    font.setBold(true);
    font.setPixelSize(kButtonFont);
    p.setFont(font);

    auto down = [this](const char *n) { return m_monitor->isDown(QLatin1String(n)); };
    auto style = [&](bool on) {
        p.setPen(edge);
        p.setBrush(on ? accent : alpha(40));
    };
    auto label = [&](const QRectF &r, const QString &text, bool on) {
        p.setPen(on ? Theme::onAccent() : fg);
        p.drawText(r, Qt::AlignCenter, text);
    };
    auto button = [&](QPointF c, qreal r, const char *name, const QString &text) {
        const bool on = down(name);
        const QRectF rect(c.x() - r, c.y() - r, 2 * r, 2 * r);
        style(on);
        p.drawEllipse(rect);
        label(rect, text, on);
    };

    // Face buttons (Xbox layout, as the virtual controller)
    button(kFace + QPointF(0, kFaceSpread), kFaceRadius, "SOUTH", "A");
    button(kFace + QPointF(kFaceSpread, 0), kFaceRadius, "EAST", "B");
    button(kFace - QPointF(kFaceSpread, 0), kFaceRadius, "WEST", "X");
    button(kFace - QPointF(0, kFaceSpread), kFaceRadius, "NORTH", "Y");
    auto centerButton = [&](qreal dx, const char *name, const QPainterPath &icon) {
        const QPointF c = kCenter + QPointF(dx, 0);
        button(c, kCenterRadius, name, {});
        p.fillPath(icon.translated(c), down(name) ? Theme::onAccent() : fg);
    };
    QPainterPath minus, plus, home;
    minus.addRect(-11, -2.5, 22, 5);
    plus.setFillRule(Qt::WindingFill);
    plus.addRect(-11, -2.5, 22, 5);
    plus.addRect(-2.5, -11, 5, 22);
    home.addPolygon(QPolygonF({{0, -13}, {14, -1}, {10, -1}, {10, 12}, {3, 12}, {3, 3}, {-3, 3}, {-3, 12},
                               {-10, 12}, {-10, -1}, {-14, -1}}));
    home.closeSubpath();
    centerButton(-kCenterSpacing, "SELECT", minus);
    centerButton(0, "GUIDE", home);
    centerButton(kCenterSpacing, "START", plus);

    // D-pad: a cross; a pressed arm is filled following the cross's own rounded edges
    const QPointF d = kDpad;
    const qreal a = kDpadArm, h = kDpadHalf;
    QPainterPath cross;
    cross.setFillRule(Qt::WindingFill);
    cross.addRoundedRect(QRectF(d.x() - h, d.y() - a, 2 * h, 2 * a), 10, 10);
    cross.addRoundedRect(QRectF(d.x() - a, d.y() - h, 2 * a, 2 * h), 10, 10);
    cross = cross.simplified();
    style(false);
    p.setPen(Qt::NoPen);
    p.drawPath(cross);
    // Each arm reaches half a border past the corner of the cross: up to where the neighboring border's inner edge is.
    const qreal in = h - kEdge / 2, len = a - in;
    const struct { const char *name; QRectF arm; } arms[] = {
        {"DPAD_UP", {d.x() - h, d.y() - a, 2 * h, len}}, {"DPAD_DOWN", {d.x() - h, d.y() + in, 2 * h, len}},
        {"DPAD_LEFT", {d.x() - a, d.y() - h, len, 2 * h}}, {"DPAD_RIGHT", {d.x() + in, d.y() - h, len, 2 * h}}};
    p.save();
    p.setClipPath(cross);
    for (const auto &arm : arms)
        if (down(arm.name)) p.fillRect(arm.arm, accent);
    p.restore();
    p.setPen(edge);
    p.setBrush(Qt::NoBrush);
    p.drawPath(cross);

    // Sticks: the cap follows the axes and lights up when clicked (L3 / R3). Below, the exact position.
    auto stick = [&](QPointF c, QPointF dot, int xCode, int yCode, const char *click, const QString &text) {
        const QPointF v(m_monitor->axis(xCode), m_monitor->axis(yCode));
        const bool on = down(click);
        p.setPen(QPen(alpha(90), 3));
        p.setBrush(alpha(20));
        p.drawEllipse(c, kStickRing, kStickRing);
        const QPointF cap = c + v * kStickTravel;
        style(on);
        if (!on) p.setBrush(alpha(70));
        p.drawEllipse(cap, kStickCap, kStickCap);
        label(QRectF(cap.x() - kStickCap, cap.y() - kStickCap, 2 * kStickCap, 2 * kStickCap), text, on);

        p.setPen(QPen(alpha(90), 3, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(dot, kDotRing, kDotRing);
        p.setPen(Qt::NoPen);
        // A stick reaches past the circle on the diagonals. The grey dot is the same position held to the circle;
        // it goes underneath, so it shows only where the two differ.
        const qreal length = std::hypot(v.x(), v.y());
        p.setBrush(edge.color());
        p.drawEllipse(dot + v / qMax(1.0, length) * kDotRing, kRingDot, kRingDot);
        p.setBrush(accent);
        p.drawEllipse(dot + v * kDotRing, kDot, kDot);
    };
    const QPointF drop(0, kDotsDrop / k), apart(kDotsGap / 2 / k, 0);
    stick(kLeftStick, kLeftDot + drop - apart, ABS_X, ABS_Y, "L3", "L");
    stick(kRightStick, kRightDot + drop + apart, ABS_RX, ABS_RY, "R3", "R");

    // Bumpers, and triggers that fill up with how far they are pulled
    auto shoulder = [&](const QRectF &base, const QString &text, bool on, double fill) {
        const QRectF r = base.translated(0, -kShouldersLift / k);
        style(false);
        p.drawRoundedRect(r, 16, 16);
        QPainterPath clip;
        clip.addRoundedRect(r, 16, 16);
        p.save();
        p.setClipPath(clip);
        p.fillRect(QRectF(r.left(), r.bottom() - r.height() * fill, r.width(), r.height() * fill), accent);
        p.restore();
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 16, 16);   // the border again, over the fill
        label(r, text, on);
    };
    const double lt = m_monitor->axis(ABS_Z), rt = m_monitor->axis(ABS_RZ);
    auto mirrored = [](const QRectF &r) { return QRectF(2 * kCenter.x() - r.right(), r.y(), r.width(), r.height()); };
    font.setPixelSize(kShoulderFont);
    p.setFont(font);
    shoulder(kLT, "LT", down("LT"), lt);
    shoulder(mirrored(kLT), "RT", down("RT"), rt);
    shoulder(kLB, "LB", down("LB"), down("LB") ? 1 : 0);
    shoulder(mirrored(kLB), "RB", down("RB"), down("RB") ? 1 : 0);

    // Last, and opaque: the outline stays on top of everything.
    p.resetTransform();
    p.drawPixmap(0, 0, m_outlineLayer);

    if (m_stats) {
        ++m_frames;
        m_paintNs += paintClock.nsecsElapsed();
        if (!m_statsClock.isValid()) m_statsClock.start();
        if (m_statsClock.elapsed() >= 1000) {
            const double seconds = m_statsClock.restart() / 1000.0;
            qInfo("input: %.0f reports/s | screen: %.0f fps | paint: %.1f ms",
                  m_reports / seconds, m_frames / seconds, m_paintNs / 1e6 / m_frames);
            m_reports = m_frames = 0;
            m_paintNs = 0;
        }
    }
}
