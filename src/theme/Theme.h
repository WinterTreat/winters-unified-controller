#pragma once
#include <QColor>
#include <QObject>
#include <QString>

class AppSettings;

// Color y opacidad del fondo de la app (se guardan en settings.json) + hoja de estilos derivada.
class Theme : public QObject {
    Q_OBJECT
public:
    static constexpr const char *kDefaultColor = "#141618";        // default background of the dark theme
    static constexpr const char *kDefaultLightColor = "#eef0f3";   // default background of the light theme
    static constexpr int kMinOpacity = 20;
    static constexpr const char *kDefaultAccent = "#3ecf6e";   // accent color of the app (toggles, buttons, sliders...)
    static constexpr const char *kDefaultGamepadSvg = ":/icons/gamepad.svg";   // built in, always available

    explicit Theme(AppSettings *settings, QObject *parent = nullptr);

    QColor color() const { return m_color; }
    bool isLight() const;                             // light theme = the background color is light
    QString defaultColor() const;                     // default background of the current theme
    // Switches between light and dark. Each theme remembers its own background color.
    void setLight(bool light);
    int opacity() const { return m_opacity; }         // 20..100 (%)
    QColor background() const;                        // color con alfa aplicado
    QString styleSheet() const;
    QColor foreground() const;                        // color de texto según el fondo
    // Accent color chosen in Settings. Static because the custom-painted widgets (toggles) have no Theme pointer;
    // there is a single Theme per app. It tints: the controller toggles and shortcut boxes, the add / save
    // buttons, the sliders, focus borders and the icon of a captured controller.
    static QColor accent();
    // Surfaces (cards, fields, buttons, lines, secondary text) get more solid as the window gets more transparent,
    // so they stay readable over whatever is behind. At 100 % opacity both return the plain color and alpha.
    // tint(): `color` at `alpha`, over a veil of the background color. For fills.
    // boost(): a higher alpha, for what has no fill of its own (text, icons, borders); `strength` is 0..1.
    static QColor tint(QColor color, int alpha);
    static int boost(int alpha, double strength);
    // With the desktop blurring behind the elements (see BlurBehind) they need no compensation: tint() and boost()
    // return the plain values. Call before creating the Theme.
    static void setBlurBehind(bool on);
    // Sizes of the opacity slider, both even so the handle is a perfect circle and the groove
    // ends are exact half circles: groove = height of the bar, handle = outer diameter of the knob (border included).
    struct SliderMetrics { int groove; int handle; };
    static SliderMetrics sliderMetrics();
    // Width of the vertical scroll bars: even, so the radius is exactly half of it (a radius above
    // half the width makes Qt draw square corners). The layouts that leave room for the bar use this too.
    static int scrollBarWidth();
    static QColor onAccent();                         // readable text / icon color on top of accent()
    static QColor accentHover();                      // accent() nudged towards onAccent(): visible on any color,
    static QColor accentPressed();                    // even on pure black or pure white
    QColor accentText() const;                        // accent() when it stands out from the background, else the text color

    void setColor(const QColor &c);
    void setOpacity(int percent);
    void reset();

    void setAccent(const QColor &c);
    void resetAccent();

    // ---- Controller icon (cards): the SVG itself (its color while captured is the accent color).

    // The custom SVG is COPIED next to the executable (gamepad-custom.svg), so it does not depend on where it
    // came from. Without that copy (never added, removed, deleted by hand or unreadable) the built-in one is used.
    static QString customGamepadSvgPath();
    bool hasCustomGamepadSvg() const;
    QString customGamepadSvgName() const;     // file name it had when it was added (for display)
    QString gamepadSvgPath() const;           // what the cards must load: the custom copy or the built-in default
    bool setCustomGamepadSvg(const QString &sourceFile, QString *error = nullptr);
    void clearCustomGamepadSvg();             // back to the built-in default

signals:
    void changed();          // background color / opacity / accent color
    void gamepadChanged();   // controller icon SVG

private:
    void save() const;

    AppSettings *m_settings;
    QColor m_color;
    int m_opacity = 100;
};
