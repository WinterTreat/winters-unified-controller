#pragma once
#include <QAbstractButton>
#include <QColor>
#include <QSvgRenderer>
#include <QWidget>

namespace Icons {
// Dibuja un SVG ajustado a `box` (sin deformarlo) usando solo su forma (canal alfa),
// teñido con `color`. Así todos los iconos .svg de resources/ siguen el tema de la app.
// With `trim` the empty margins of the SVG are ignored and only its visible shape is centered in `box`.
void drawTinted(QPainter &p, QSvgRenderer &renderer, const QRectF &box, const QColor &color, bool trim = false);
}

// Icono de mando: por defecto resources/gamepad.svg (incrustado en el ejecutable), o el SVG personalizado
// que indique setSource(). El color lo pone la app (gris, o el elegido en Opciones si el mando está capturado).
class GamepadIcon : public QWidget {
    Q_OBJECT
public:
    explicit GamepadIcon(QWidget *parent = nullptr);
    void setColor(const QColor &c) { m_color = c; update(); }
    void setSource(const QString &svgPath);   // reloads; falls back to the built-in icon if it cannot be read
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QSvgRenderer m_renderer;
    QColor m_color;
};

// The controller icon as a button (Settings): under the pointer, or with the keyboard focus, the icon dims and the
// button splits in two halves: the left one (gray, pencil) chooses another icon, the right one (red, restart)
// restores the default one. With the keyboard, Left / Right pick the half and Space activates it.
class GamepadPicker : public QAbstractButton {
    Q_OBJECT
public:
    explicit GamepadPicker(QWidget *parent = nullptr);
    void setColor(const QColor &c) { m_color = c; update(); }
    void setOverlayColor(const QColor &c) { m_overlay = c; update(); }   // the pencil and the gray background
    void setSource(const QString &svgPath);   // reloads; falls back to the built-in icon if it cannot be read
    void setTips(const QString &edit, const QString &reset);   // tooltip and accessible name of each half
    void setResetEnabled(bool on);   // off: the red half is faded and does nothing

signals:
    void editRequested();
    void resetRequested();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void focusInEvent(QFocusEvent *) override;
    bool hitButton(const QPoint &pos) const override;

private:
    enum Half { Edit, Reset };
    Half halfAt(const QPoint &pos) const { return pos.x() < width() / 2 ? Edit : Reset; }
    void setHalf(Half h);

    QSvgRenderer m_renderer, m_pencil, m_restart;
    QColor m_color, m_overlay;
    QString m_editTip, m_resetTip;
    Half m_half = Edit;
    bool m_resetEnabled = true;
};

// Botón que solo muestra un SVG de resources/ (sin texto), con fondo opcional.
class SvgButton : public QAbstractButton {
    Q_OBJECT
public:
    enum Shape { Rounded, Circle };

    // `resource`: alias dentro de resources.qrc, ej. "settings.svg".
    explicit SvgButton(const QString &resource, QWidget *parent = nullptr);

    void setIconResource(const QString &resource);
    void setIconSize(int px) { m_iconSize = px; update(); }
    void setShape(Shape s) { m_shape = s; update(); }
    void setRadius(int px) { m_radius = px; update(); }
    void setIconOffset(const QPointF &px) { m_iconOffset = px; update(); }   // shifts the icon inside the button
    void setTrimToContent(bool on) { m_trim = on; update(); }   // centers the visible shape, not the SVG's viewBox
    // Standard look of the header buttons: icon in `fg`, faint background.
    void setNeutral(const QColor &fg);
    // Colores del icono y del fondo (transparente = sin fondo). `hover`/`pressed` se usan al interactuar.
    void setColors(const QColor &icon, const QColor &bg, const QColor &hover, const QColor &pressed,
                   const QColor &border = Qt::transparent);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QSvgRenderer m_renderer;
    Shape m_shape = Rounded;
    int m_iconSize = 20;
    int m_radius = 4;
    bool m_trim = false;
    QPointF m_iconOffset;
    QColor m_icon, m_bg, m_hover, m_pressed, m_border;
};
