#pragma once
#include "core/ConfigStore.h"

#include <QStringList>
#include <QWidget>

class ControllerMonitor;
class GamepadView;
class CaptureController;
class SvgButton;
class Theme;
class QComboBox;
class QFrame;
class QHBoxLayout;
class QLabel;
class QTimer;

// Screen to check the inputs of a controller: any available one (the virtual one first).
class TestPage : public QWidget {
    Q_OBJECT
public:
    TestPage(ConfigStore *store, CaptureController *capture, Theme *theme, QWidget *parent = nullptr);

    QHBoxLayout *headerButtons() const { return m_headerButtons; }
    QString selected() const;              // physical controller name; empty = the virtual one
    void select(const QString &name);

signals:
    void backRequested();

protected:
    void showEvent(QShowEvent *ev) override;
    void hideEvent(QHideEvent *ev) override;

private:
    void tick();
    void refreshList(bool force);
    void listen();

    ConfigStore *m_store;
    CaptureController *m_capture;
    ControllerMonitor *m_monitor;
    QComboBox *m_combo;
    QFrame *m_panel;
    QLabel *m_heading;
    GamepadView *m_view;
    QHBoxLayout *m_headerButtons;
    QString m_wanted;  // what the user chose; empty = the virtual controller
    QTimer *m_timer;
    QStringList m_detected, m_nodes;
};
