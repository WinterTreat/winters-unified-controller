#include "app/Tray.h"

#include <QApplication>

bool Tray::supported()
{
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(':').contains(QLatin1String("KDE"), Qt::CaseInsensitive);
}

Tray::Tray(QObject *parent) : QObject(parent)
{
    m_open = m_menu.addAction(QString(), this, &Tray::openRequested);
    m_toggle = m_menu.addAction(QString(), this, &Tray::toggleRequested);
    m_menu.addSeparator();
    m_quit = m_menu.addAction(QString(), this, &Tray::quitRequested);
    m_icon.setIcon(QApplication::windowIcon());
    m_icon.setToolTip(QApplication::applicationDisplayName());
    m_icon.setContextMenu(&m_menu);
    connect(&m_icon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) emit openRequested();
    });
    retranslate();
    m_icon.show();
}

bool Tray::usable() const { return QSystemTrayIcon::isSystemTrayAvailable() && m_icon.isVisible(); }

void Tray::retranslate()
{
    m_open->setText(tr("Open"));
    m_toggle->setText(m_capturing ? tr("Pause") : tr("Play"));
    m_quit->setText(tr("Close"));
}

void Tray::setCapturing(bool capturing, bool busy, bool canStart)
{
    m_capturing = capturing;
    m_toggle->setEnabled(!busy && (capturing || canStart));
    retranslate();
}
