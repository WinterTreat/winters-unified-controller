#include "app/Tray.h"
#include "theme/Theme.h"
#include "widgets/Icons.h"

#include <QApplication>
#include <QEvent>
#include <QPainter>
#include <QPalette>
#include <QSvgRenderer>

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
    refreshIcon();
    qApp->installEventFilter(this);   // the desktop's color scheme may change while running
    m_icon.setToolTip(QApplication::applicationDisplayName());
    m_icon.setContextMenu(&m_menu);
    connect(&m_icon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) emit openRequested();
    });
    retranslate();
    m_icon.show();
}

// gamepad.svg in the text color of the desktop's color scheme, so it is visible on light and dark panels.
void Tray::refreshIcon()
{
    QSvgRenderer svg(QString::fromLatin1(Theme::kDefaultGamepadSvg));
    const QColor color = QApplication::palette().color(QPalette::WindowText);
    QIcon icon;
    for (int size : {16, 22, 24, 32, 48, 64}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        Icons::drawTinted(p, svg, QRectF(0, 0, size, size), color, true);
        p.end();
        icon.addPixmap(pm);
    }
    m_icon.setIcon(icon);
}

bool Tray::eventFilter(QObject *obj, QEvent *ev)
{
    if (obj == qApp && ev->type() == QEvent::ApplicationPaletteChange) refreshIcon();
    return QObject::eventFilter(obj, ev);
}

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
