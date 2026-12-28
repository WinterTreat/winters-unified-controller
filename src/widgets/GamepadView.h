#pragma once
#include <QSvgRenderer>
#include <QWidget>

class ControllerMonitor;
class Theme;

// The app logo turned into a full controller: pressed controls light up in the accent color and the sticks move.
class GamepadView : public QWidget {
    Q_OBJECT
public:
    GamepadView(const ControllerMonitor *monitor, Theme *theme, QWidget *parent = nullptr);
    QSize minimumSizeHint() const override { return {320, 260}; }
    // Height taken by the decoration above this widget, not to count against the size of the controller.
    void setExtraHeight(int h);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    const ControllerMonitor *m_monitor;
    Theme *m_theme;
    QSvgRenderer m_body, m_outline;
    int m_extraHeight = 0;
};
