#pragma once
#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

// Tray icon (gamepad.svg) with Open, Play / Pause and Close. KDE Plasma only for now.
class Tray : public QObject {
    Q_OBJECT
public:
    static bool supported();                  // running on Plasma
    explicit Tray(QObject *parent = nullptr);
    void retranslate();
    void setCapturing(bool capturing, bool busy, bool canStart);

signals:
    void openRequested();
    void toggleRequested();
    void quitRequested();

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    void refreshIcon();

    QMenu m_menu;
    QSystemTrayIcon m_icon;
    QAction *m_open, *m_toggle, *m_quit;
    bool m_capturing = false;
};
