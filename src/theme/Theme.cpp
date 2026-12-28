#include "theme/Theme.h"
#include "core/AppSettings.h"
#include "theme/Ui.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QtGlobal>
#include <cmath>

static QColor &accentRef()
{
    static QColor c(Theme::kDefaultAccent);
    return c;
}

QColor Theme::accent() { return accentRef(); }

// Copy of the current background, for tint() / boost(): the custom-painted widgets have no Theme pointer.
static QColor s_backdrop(Theme::kDefaultColor);
static double s_transparency = 0.0;   // 0 = opaque window (or nothing to compensate)
static bool s_blurBehind = false;

void Theme::setBlurBehind(bool on) { s_blurBehind = on; }

static constexpr double kVeil = 0.85;   // how much the surfaces compensate the transparency (0 = not at all)

QColor Theme::tint(QColor color, int alpha)
{
    const double a = alpha / 255.0, veil = kVeil * s_transparency;
    const double out = a + veil * (1 - a);   // `color` composited over the veil
    if (out <= 0) { color.setAlpha(0); return color; }
    auto mix = [&](int c, int b) { return qRound((c * a + b * veil * (1 - a)) / out); };
    return QColor(mix(color.red(), s_backdrop.red()), mix(color.green(), s_backdrop.green()),
                  mix(color.blue(), s_backdrop.blue()), qRound(out * 255));
}

int Theme::boost(int alpha, double strength)
{
    return qRound(alpha + (255 - alpha) * strength * s_transparency);
}

// WCAG relative luminance (linear light, 0 = black .. 1 = white). The channels must be linearized first: weighing the
// raw sRGB values (as an earlier version did) misjudges the mid-tones, e.g. it picked black text on orange.
static double luminance(const QColor &c)
{
    auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

static double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = luminance(a), lb = luminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

static QColor mixColors(const QColor &a, const QColor &b, double t)
{
    return QColor(qRound(a.red() + (b.red() - a.red()) * t), qRound(a.green() + (b.green() - a.green()) * t),
                  qRound(a.blue() + (b.blue() - a.blue()) * t));
}

// White on any accent except the light ones (yellow, light green, cyan, white...): white is the convention for
// saturated mid-tones such as orange or green, even where a strict contrast ratio would slightly favor black.
QColor Theme::onAccent()
{
    return luminance(accentRef()) > 0.5 ? QColor("#14171a") : QColor(Qt::white);
}

QColor Theme::accentHover() { return mixColors(accentRef(), onAccent(), 0.14); }
QColor Theme::accentPressed() { return mixColors(accentRef(), onAccent(), 0.28); }

QColor Theme::accentText() const
{
    return contrastRatio(accentRef(), m_color) >= 2.5 ? accentRef() : foreground();
}

Theme::Theme(AppSettings *settings, QObject *parent) : QObject(parent), m_settings(settings)
{
    QColor c(m_settings->value("background/color", kDefaultColor).toString());
    m_color = c.isValid() ? c : QColor(kDefaultColor);
    m_opacity = qBound(kMinOpacity, m_settings->value("background/opacity", 100).toInt(100), 100);
    // "accent/color"; older versions called the same value "gamepad/color" (captured controller icon): keep it.
    QJsonValue stored = m_settings->value("accent/color");
    if (stored.isUndefined() || stored.isNull()) stored = m_settings->value("gamepad/color", kDefaultAccent);
    QColor g(stored.toString());
    accentRef() = g.isValid() ? QColor(g.red(), g.green(), g.blue()) : QColor(kDefaultAccent);
    save();   // makes sure the keys exist in settings.json
}

void Theme::save() const
{
    s_backdrop = m_color;   // every change of color / opacity ends here
    s_transparency = s_blurBehind ? 0.0 : 1.0 - m_opacity / 100.0;

    m_settings->setValue("background/color", m_color.name());
    m_settings->setValue("background/opacity", m_opacity);
    m_settings->setValue("accent/color", accent().name());
}

// ---------------------------------------------------------------- controller icon

void Theme::setAccent(const QColor &c)
{
    if (!c.isValid()) return;
    const QColor n(c.red(), c.green(), c.blue());
    if (n == accentRef()) return;
    accentRef() = n;
    save();
    emit changed();   // the stylesheet, the toggles and the controller icons all follow it
}

void Theme::resetAccent() { setAccent(QColor(kDefaultAccent)); }

QString Theme::customGamepadSvgPath()
{
    return QDir(AppSettings::configDir()).filePath("gamepad-custom.svg");
}

static bool validSvg(const QByteArray &data)
{
    QSvgRenderer r(data);
    return r.isValid() && !r.viewBoxF().size().isEmpty();
}

bool Theme::hasCustomGamepadSvg() const
{
    QFile f(customGamepadSvgPath());
    return f.open(QIODevice::ReadOnly) && validSvg(f.readAll());
}

QString Theme::customGamepadSvgName() const
{
    const QString n = m_settings->value("gamepad/custom_name").toString();
    return n.isEmpty() ? QFileInfo(customGamepadSvgPath()).fileName() : n;
}

QString Theme::gamepadSvgPath() const
{
    return hasCustomGamepadSvg() ? customGamepadSvgPath() : QString::fromLatin1(kDefaultGamepadSvg);
}

bool Theme::setCustomGamepadSvg(const QString &sourceFile, QString *error)
{
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };

    QFile in(sourceFile);
    if (!in.open(QIODevice::ReadOnly)) return fail(in.errorString());
    if (in.size() > 8 * 1024 * 1024) return fail(QObject::tr("The file is too big for an icon (over 8 MB)."));
    const QByteArray data = in.readAll();
    in.close();
    if (!validSvg(data)) return fail(QObject::tr("The file is not a valid SVG image."));

    // Choosing the copy itself again changes nothing.
    const QString dest = customGamepadSvgPath();
    if (QFileInfo(sourceFile).canonicalFilePath() != QFileInfo(dest).canonicalFilePath()) {
        QSaveFile out(dest);   // atomic: a failure never leaves a half-written icon
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit())
            return fail(QObject::tr("Could not save a copy in the config folder (%1): %2")
                            .arg(QDir::toNativeSeparators(dest), out.errorString()));
    }
    m_settings->setValue("gamepad/custom_name", QFileInfo(sourceFile).fileName());
    emit gamepadChanged();
    return true;
}

void Theme::clearCustomGamepadSvg()
{
    QFile::remove(customGamepadSvgPath());
    m_settings->setValue("gamepad/custom_name", QString());
    emit gamepadChanged();
}

QColor Theme::background() const
{
    QColor c = m_color;
    c.setAlpha(qRound(255.0 * m_opacity / 100.0));
    return c;
}

void Theme::setColor(const QColor &c)
{
    if (!c.isValid() || c == m_color) return;
    m_color = QColor(c.red(), c.green(), c.blue());
    save();
    emit changed();
}

void Theme::setOpacity(int percent)
{
    percent = qBound(kMinOpacity, percent, 100);
    if (percent == m_opacity) return;
    m_opacity = percent;
    save();
    emit changed();
}

void Theme::reset()
{
    m_color = QColor(defaultColor());
    m_opacity = 100;
    save();
    emit changed();
}

static bool isLightColor(const QColor &c)
{
    return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF() > 0.55;
}

bool Theme::isLight() const { return isLightColor(m_color); }

QString Theme::defaultColor() const
{
    return QString::fromLatin1(isLight() ? kDefaultLightColor : kDefaultColor);
}

// The theme is not stored on its own: it follows from the background color, so it can never disagree with a color
// picked by hand. What is stored is the color each theme had when it was last left.
void Theme::setLight(bool light)
{
    if (light == isLight()) return;
    m_settings->setValue(isLight() ? "background/light_color" : "background/dark_color", m_color.name());
    const QString fallback = QString::fromLatin1(light ? kDefaultLightColor : kDefaultColor);
    QColor c(m_settings->value(light ? "background/light_color" : "background/dark_color", fallback).toString());
    if (!c.isValid() || isLightColor(c) != light) c = QColor(fallback);   // settings.json edited by hand
    m_color = c;
    save();
    emit changed();
}

Theme::SliderMetrics Theme::sliderMetrics()
{
    return {2 * qMax(1, qRound(3 * Ui::kScale)), 2 * qMax(2, qRound(8 * Ui::kScale))};
}

int Theme::scrollBarWidth() { return 2 * qMax(1, qRound(3 * Ui::kScale)); }

static QString rgba(const QColor &c, int a)
{
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
}

// Flecha de los QComboBox: al estilizarlos Qt la quita, así que se genera un PNG con el color del texto.
static QString arrowImage(const QColor &fg)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    const QString path = dir + "/arrow-" + fg.name().mid(1) + ".png";
    if (!QFile::exists(path)) {
        QImage img(24, 16, QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(fg, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({QPointF(5, 4.5), QPointF(12, 11.5), QPointF(19, 4.5)}));
        p.end();
        img.save(path);
    }
    return path;
}

QColor Theme::foreground() const
{
    return isLight() ? QColor("#1b1e23") : QColor("#e9ebee");
}

QString Theme::styleSheet() const
{
    const QColor fg = foreground();
    // Fondo opaco para las listas desplegables (los popups no pueden ser translúcidos)
    const QColor popup(
        qRound(m_color.red() * 0.88 + fg.red() * 0.12),
        qRound(m_color.green() * 0.88 + fg.green() * 0.12),
        qRound(m_color.blue() * 0.88 + fg.blue() * 0.12));
    const QColor acc = accent();

    QString css = QStringLiteral(R"(
QWidget#Root { background: transparent; }
#Root QLabel { color: @FG@; background: transparent; font-size: 13px; }
#Root QLabel[dim="true"], #Root QLabel[off="true"] { color: @DIM@; }
#Root QLabel#title { font-size: 22px; font-weight: 600; }
#Root QLabel#h2 { font-size: 15px; font-weight: 600; }
#Root QLabel#groupTitle { font-size: 12px; font-weight: 600; color: @DIM@; }
#Root QLabel#paused { font-weight: 600; color: @ACCT@; }
#Root QLabel#cardName { font-size: 15px; font-weight: 600; }
#Root QLabel#cardName[off="true"] { color: @DIM@; }
#Root QLabel[error="true"] { color: @ERR@; }
#Root QLabel[ok="true"] { color: @OK@; }
#Root QLabel#banner { background: rgba(224,70,70,60); border: 1px solid #e04646; border-radius: 4px; padding: 8px 12px; }

#Root QFrame#card, #Root QFrame#panel {
    background: @CARD@; border: none; border-radius: 6px;
}
#Root QFrame#card:hover { background: @CARDH@; }

#Root QPushButton {
    color: @FG@; background: @FIELD@; border: none;
    border-radius: 4px; padding: @BTNPAD@; font-size: 13px;
}
#Root QPushButton:hover { background: @HOVER@; }
#Root QPushButton:pressed { background: @PRESSED@; }
#Root QPushButton#primary { background: @ACC@; color: @ONACC@; border: none; padding: 7px 14px; font-weight: 600; }
#Root QPushButton#primary:hover { background: @ACCH@; }
#Root QPushButton[danger="true"]:hover { background: rgba(224,70,70,70); border: 1px solid #e04646; padding: 7px 14px; }
#Root QPushButton[small="true"] { padding: @SMALLPAD@; font-size: 12px; }

#Root QLineEdit, #Root QComboBox {
    color: @FG@; background: @FIELD@; border: none; border-radius: 4px;
    padding: @FIELDPAD@; font-size: 13px; selection-background-color: @ACC@; selection-color: @ONACC@;
}
#Root QLineEdit:focus, #Root QComboBox:focus { border: 1px solid @ACC@; padding: 6px 8px; }
#Root QLineEdit[invalid="true"] { border: 1px solid #e04646; padding: 6px 8px; }
#Root QComboBox { combobox-popup: 0; }   /* the list opens right below the field, not over it */
#Root QComboBox[open="true"] { border-bottom-left-radius: 0; border-bottom-right-radius: 0; }
#Root QComboBox::drop-down { border: none; width: 24px; }
#Root QComboBox::down-arrow { image: url(@ARROW@); width: 12px; height: 8px; }
/* The list is joined to the open field: square top corners, rounded bottom ones (see ThemedComboBox). The border
   is a frame drawn over the list; the field's own bottom border is the line between the two. */
#Root QComboBox QAbstractItemView {
    background: @POPUP@; color: @FG@; border: none;
    selection-background-color: @ACC@; selection-color: @ONACC@; outline: 0;
}
#Root QFrame#comboPopupFrame {
    background: transparent; border: 1px solid @POPBORDER@; border-top: none;
    border-bottom-left-radius: 4px; border-bottom-right-radius: 4px;
}
#Root QComboBox QAbstractItemView::item { min-height: 24px; padding: 2px 8px; border: none; color: @FG@; }
#Root QComboBox QAbstractItemView::item:hover,
#Root QComboBox QAbstractItemView::item:selected { background: @ACC@; color: @ONACC@; }

/* Click-to-capture fields of the shortcuts screen (CaptureField) */
#Root QPushButton#capture {
    text-align: left; padding: @CAPPAD@; background: @FIELD@; border: none; font-size: 13px;
}
#Root QPushButton#capture:hover { background: @HOVER@; }
#Root QPushButton#capture[empty="true"] { color: @DIM@; }
#Root QPushButton#capture[listening="true"] { border: 1px solid @ACC@; padding: 6px 10px; color: @ACCT@; background: @FIELD@; }
#Root QPushButton#capture[invalid="true"] { border: 1px solid #e04646; padding: 6px 10px; }
#Root QPushButton#capture[error="true"] { color: @ERR@; }

#Root QCheckBox { color: @FG@; spacing: 6px; }
#Root QCheckBox:disabled { color: @DIM@; }
#Root QCheckBox::indicator { width: 16px; height: 16px; border-radius: 3px; border: 1px solid @BORDER@; background: @FIELD@; }
#Root QCheckBox::indicator:checked { background: @ACC@; border-color: @ACC@; }

/* Slider: its sizes are not plain "<n>px" (they are filled in after scaling, see sliderMetrics) so that the handle is
   always a perfect circle: even diameter, radius exactly half of it, border that does not scale. */
#Root QSlider::groove:horizontal { height: @SLG@px; border-radius: @SLGR@px; background: @HOVER@; }
#Root QSlider::sub-page:horizontal { background: @ACC@; border-radius: @SLGR@px; }
#Root QSlider::handle:horizontal { background: @ONACC@; border: 1px solid rgba(128,128,128,150); width: @SLC@px; height: @SLC@px; margin: @SLM@px 0; border-radius: @SLR@px; }

#Root QScrollArea { background: transparent; border: none; }
#Root QScrollBar:vertical { background: @CARD@; width: @SBW@px; margin: 0; border-radius: @SBR@px; }
#Root QScrollBar::handle:vertical { background: @HOVER@; border-radius: @SBR@px; min-height: 30px; }
#Root QScrollBar::add-line:vertical, #Root QScrollBar::sub-line:vertical { height: 0; }
#Root QScrollBar::add-page:vertical, #Root QScrollBar::sub-page:vertical { background: none; }
)");

    css = Ui::scaleCss(css);   // every "<n>px" is scaled (before any path is inserted)
    // Boxes have no border (a transparent one leaves their edges blurry). Their padding is 1 screen px bigger instead,
    // so they keep the same size when a state (focus, invalid...) adds its 1 px colored border.
    auto pad = [](int v, int h) { return QString("%1px %2px").arg(Ui::px(v) + 1).arg(Ui::px(h) + 1); };
    css.replace("@BTNPAD@", pad(7, 14));
    css.replace("@SMALLPAD@", pad(4, 10));
    css.replace("@FIELDPAD@", pad(6, 8));
    css.replace("@CAPPAD@", pad(6, 10));
    {
        const SliderMetrics sm = Theme::sliderMetrics();
        css.replace("@SBW@", QString::number(Theme::scrollBarWidth()));
        css.replace("@SBR@", QString::number(Theme::scrollBarWidth() / 2));
        css.replace("@SLGR@", QString::number(sm.groove / 2));
        css.replace("@SLG@", QString::number(sm.groove));
        css.replace("@SLC@", QString::number(sm.handle - 2));   // content; the 1 px border is on top of it
        css.replace("@SLM@", QString::number((sm.groove - sm.handle) / 2));
        css.replace("@SLR@", QString::number(sm.handle / 2));
    }

    css.replace("@ARROW@", arrowImage(fg));
    css.replace("@FG@", fg.name());
    css.replace("@OK@", QString::fromLatin1(isLight() ? "#1b7f3b" : "#5fd47f"));
    css.replace("@ERR@", QString::fromLatin1(isLight() ? "#b3261e" : "#ff6b6b"));
    auto surface = [&fg](int alpha) {
        const QColor c = tint(fg, alpha);
        return rgba(c, c.alpha());
    };
    css.replace("@DIM@", rgba(fg, boost(150, 0.75)));
    css.replace("@CARDH@", surface(31));   // card under the mouse: a slightly lighter grey
    css.replace("@CARD@", surface(18));
    css.replace("@POPBORDER@", mixColors(m_color, fg, 30 / 255.0).name());   // @BORDER@ over the window, as a solid color
    css.replace("@BORDER@", rgba(fg, boost(30, 0.3)));
    css.replace("@PRESSED@", surface(35));
    css.replace("@FIELD@", surface(25));
    css.replace("@HOVER@", surface(47));
    css.replace("@POPUP@", popup.name());
    css.replace("@ONACC@", onAccent().name());
    css.replace("@ACCT@", accentText().name());
    css.replace("@ACCH@", accentHover().name());
    css.replace("@ACC@", acc.name());
    return css;
}
