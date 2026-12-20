#pragma once
#include "ConfigStore.h"

#include <QColor>
#include <QFrame>
#include <QPoint>

class GamepadIcon;
class QLabel;
class SvgButton;
class Theme;
class ToggleSwitch;

// Recuadro cuadrado de un mando: nombre arriba, icono al centro,
// editar/eliminar abajo a la izquierda, toggle abajo a la derecha.
// El icono toma el color elegido en Opciones (verde por defecto) cuando el servicio anuncia que capturó el mando.
class DeviceCard : public QFrame {
    Q_OBJECT
public:
    static int baseSize();   // side of a card at the current zoom (216 px at 100 %)

    DeviceCard(const DeviceInfo &d, const Theme *theme, QWidget *parent = nullptr);
    void setCardSize(int side) { setFixedSize(side, side); }   // cards shrink a little while the scroll bar is shown
    void setConnected(bool connected);
    void setForeground(const QColor &fg);

signals:
    void toggled(bool enabled);
    void editRequested();
    void deleteRequested();
    // The card is being dragged to another position (positions are global).
    void dragStarted(const QPoint &grabbedAt);   // grabbedAt: where the card was taken, in card coordinates
    void dragMoved(const QPoint &pos);
    void dragFinished(const QPoint &pos);

protected:
    void mouseDoubleClickEvent(QMouseEvent *) override { emit editRequested(); }
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    void updateLook();
    void reloadGamepad();

    QLabel *m_name;
    GamepadIcon *m_icon;
    ToggleSwitch *m_toggle;
    SvgButton *m_edit;
    const Theme *m_theme;
    QColor m_fg;
    bool m_enabled = true;
    bool m_connected = false;
    QPoint m_pressAt;
    bool m_pressed = false;
    bool m_dragging = false;
};
