#include "AboutDialog.h"
#include "Theme.h"
#include "Zoom.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

static constexpr const char *kProjectUrl = "https://github.com/WinterTreat/winters-unified-controller";

AboutDialog::AboutDialog(Theme *theme, QWidget *parent) : QDialog(parent), m_theme(theme)
{
    setObjectName("Root");   // the theme's stylesheet is written for #Root
    setWindowTitle(tr("About Winter's Unified Controller"));
    setStyleSheet(m_theme->styleSheet());
    setMinimumWidth(Zoom::px(420));

    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Zoom::px(28), Zoom::px(24), Zoom::px(28), Zoom::px(20));
    v->setSpacing(Zoom::px(6));

    auto *icon = new QLabel;
    icon->setPixmap(QIcon(":/icons/winters-unified-controller-gui.svg").pixmap(Zoom::px(96), Zoom::px(96)));
    icon->setAlignment(Qt::AlignCenter);
    v->addWidget(icon);
    v->addSpacing(Zoom::px(8));

    auto *name = new QLabel(QStringLiteral("Winter's Unified Controller"));
    name->setObjectName("title");
    name->setAlignment(Qt::AlignCenter);
    v->addWidget(name);

    auto *version = new QLabel(tr("Version %1").arg(QApplication::applicationVersion()));
    version->setProperty("dim", true);
    version->setAlignment(Qt::AlignCenter);
    version->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(version);
    v->addSpacing(Zoom::px(10));

    auto *about = new QLabel(tr("Merges several game controllers into one virtual controller, "
                                "and lets you map keyboard shortcuts to controller combos."));
    about->setWordWrap(true);
    about->setAlignment(Qt::AlignCenter);
    v->addWidget(about);
    v->addSpacing(Zoom::px(6));

    auto *link = new QLabel(QStringLiteral("<a href=\"%1\" style=\"color:%2\">%1</a>")
                                .arg(QString::fromLatin1(kProjectUrl), m_theme->accentText().name()));
    link->setTextFormat(Qt::RichText);
    link->setOpenExternalLinks(true);
    link->setAlignment(Qt::AlignCenter);
    v->addWidget(link);
    v->addSpacing(Zoom::px(2));

    auto *qt = new QLabel(tr("Built with Qt %1").arg(QString::fromLatin1(qVersion())));
    qt->setProperty("dim", true);
    qt->setAlignment(Qt::AlignCenter);
    v->addWidget(qt);
    v->addSpacing(Zoom::px(14));

    auto *close = new QPushButton(tr("Close"));
    close->setObjectName("primary");
    close->setDefault(true);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(close);
    row->addStretch(1);
    v->addLayout(row);

    connect(close, &QPushButton::clicked, this, &QDialog::accept);
}

void AboutDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), m_theme->color());   // opaque, like the logs window
}
