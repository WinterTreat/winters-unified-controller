#pragma once
#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

// Tray icon with Open, Play / Pause and Close. KDE Plasma only for now.
class Tray : public QObject {
    Q_OBJECT
public:
    static bool supported();                  // running on Plasma
    explicit Tray(QObject *parent = nullptr);
    bool usable() const;                      // there is a tray to go to right now
    void retranslate();
    void setCapturing(bool capturing, bool busy, bool canStart);

signals:
    void openRequested();
    void toggleRequested();
    void quitRequested();

private:
    QMenu m_menu;
    QSystemTrayIcon m_icon;
    QAction *m_open, *m_toggle, *m_quit;
    bool m_capturing = false;
};
