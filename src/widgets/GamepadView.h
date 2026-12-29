#pragma once
#include <QElapsedTimer>
#include <QPixmap>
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

    // Body and outline already rasterized: rendering the SVGs on every report is too slow.
    QPixmap m_bodyLayer, m_outlineLayer;
    QRectF m_layerRect;
    QRgb m_bodyColor = 0, m_outlineColor = 0;

    // Diagnostics, printed about once per second when the WINTERS_FPS environment variable is set.
    const bool m_stats = qEnvironmentVariableIsSet("WINTERS_FPS");
    QElapsedTimer m_statsClock;
    int m_reports = 0, m_frames = 0;
    qint64 m_paintNs = 0;
};
