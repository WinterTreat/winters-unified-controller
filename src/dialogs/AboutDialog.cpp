#include "dialogs/AboutDialog.h"
#include "theme/Theme.h"
#include "theme/Ui.h"

#include <QApplication>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSvgRenderer>
#include <QVBoxLayout>

static constexpr const char *kProjectUrl = "https://github.com/WinterTreat/winters-unified-controller";

// The app logo with its gamepad painted in `color`. The window and menu icons keep the default color: only
// this dialog follows the user's accent. The logo's color is Theme::kDefaultAccent, so that is what gets replaced.
static QPixmap tintedLogo(const QColor &color, int side, qreal dpr)
{
    QPixmap pm(QSize(side, side) * dpr);
    pm.fill(Qt::transparent);

    QFile file(QStringLiteral(":/icons/winters-unified-controller-gui.svg"));
    if (file.open(QIODevice::ReadOnly)) {
        QByteArray svg = file.readAll();
        svg.replace(Theme::kDefaultAccent, color.name().toLatin1());
        QSvgRenderer renderer(svg);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        renderer.render(&p, QRectF(QPointF(0, 0), QSizeF(pm.size())));
    }
    pm.setDevicePixelRatio(dpr);
    return pm;
}

AboutDialog::AboutDialog(Theme *theme, QWidget *parent) : QDialog(parent), m_theme(theme)
{
    setObjectName("Root");   // the theme's stylesheet is written for #Root
    setWindowTitle(tr("About Winter's Unified Controller"));
    setStyleSheet(m_theme->styleSheet());
    setMinimumWidth(Ui::px(420));

    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin());
    v->setSpacing(Ui::px(6));

    auto *icon = new QLabel;
    icon->setPixmap(tintedLogo(Theme::accent(), Ui::px(96), devicePixelRatioF()));
    icon->setAlignment(Qt::AlignCenter);
    v->addWidget(icon);
    v->addSpacing(Ui::px(8));

    auto *name = new QLabel(QStringLiteral("Winter's Unified Controller"));
    name->setObjectName("title");
    name->setAlignment(Qt::AlignCenter);
    v->addWidget(name);

    auto *version = new QLabel(tr("Version %1").arg(QApplication::applicationVersion()));
    version->setProperty("dim", true);
    version->setAlignment(Qt::AlignCenter);
    version->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(version);
    v->addSpacing(Ui::px(10));

    auto *about = new QLabel(tr("Merges several game controllers into one virtual controller, "
                                "and lets you map keyboard shortcuts to controller combos."));
    about->setWordWrap(true);
    about->setAlignment(Qt::AlignCenter);
    v->addWidget(about);
    v->addSpacing(Ui::px(6));

    auto *link = new QLabel(QStringLiteral("<a href=\"%1\" style=\"color:%2\">%1</a>")
                                .arg(QString::fromLatin1(kProjectUrl), m_theme->accentText().name()));
    link->setTextFormat(Qt::RichText);
    link->setOpenExternalLinks(true);
    link->setAlignment(Qt::AlignCenter);
    v->addWidget(link);
    v->addSpacing(Ui::px(2));

    auto *qt = new QLabel(tr("Built with Qt %1").arg(QString::fromLatin1(qVersion())));
    qt->setProperty("dim", true);
    qt->setAlignment(Qt::AlignCenter);
    v->addWidget(qt);
    v->addSpacing(Ui::px(14));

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
