#include "OptionsPage.h"
#include "AboutDialog.h"
#include "ConfigStore.h"
#include "I18n.h"
#include "Icons.h"
#include "ScrollBar.h"
#include "Theme.h"

#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

static constexpr const char *kDefaultVirtualName = "Winter's Unified Controller";
static constexpr int kBtnSize = 38;

// The color square itself opens the color dialog.
static QPushButton *makeSwatch(const QString &tip)
{
    auto *b = new QPushButton;
    b->setFixedSize(34, 34);
    b->setCursor(Qt::PointingHandCursor);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    return b;
}

static const QString swatchCss = QStringLiteral(
    "QPushButton { background:%1; border:1px solid rgba(128,128,128,160); border-radius:4px; padding:0; }"
    "QPushButton:hover, QPushButton:focus { border:2px solid rgba(128,128,128,230); }");

static SvgButton *makeResetButton(const QString &tip)
{
    auto *b = new SvgButton("restart.svg");
    b->setFixedSize(34, 34);
    b->setIconSize(20);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    return b;
}

OptionsPage::OptionsPage(ConfigStore *store, Theme *theme, I18n *i18n, QWidget *parent)
    : QWidget(parent), m_store(store), m_theme(theme), m_i18n(i18n)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(28, 24, 28, 20);
    v->setSpacing(16);

    // Header: back (icon only) · title · [restart] [start/stop] [logs]
    auto *head = new QHBoxLayout;
    head->setSpacing(10);
    m_back = new SvgButton("back.svg");
    m_back->setFixedSize(kBtnSize, kBtnSize);
    m_back->setIconSize(22);
    m_back->setTrimToContent(true);
    m_back->setIconOffset(QPointF(-1, 0));   // the chevron looks better 2 px further left
    m_back->setToolTip(tr("Back"));
    auto *title = new QLabel(tr("Settings"));
    title->setObjectName("title");
    head->addWidget(m_back, 0, Qt::AlignVCenter);
    head->addSpacing(2);
    head->addWidget(title, 1, Qt::AlignVCenter);
    m_headerButtons = new QHBoxLayout;
    m_headerButtons->setSpacing(10);
    head->addLayout(m_headerButtons);
    v->addLayout(head);

    // The panels live in a scroll area: with four of them the page is taller than the minimum window.
    auto *scroll = new QScrollArea;
    scroll->setVerticalScrollBar(new ScrollBar(Qt::Vertical, scroll));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget;
    scroll->viewport()->setAutoFillBackground(false);
    auto *body = new QVBoxLayout(host);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(16);
    scroll->setWidget(host);
    host->setAutoFillBackground(false);   // after setWidget(), which turns it on
    v->addWidget(scroll, 1);
    // Standard air (12 px) between the panels and the scroll bar, only while the bar is there.
    connect(scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, [body](int, int max) {
        const int right = max > 0 ? 12 : 0;
        if (body->contentsMargins().right() != right) body->setContentsMargins(0, 0, right, 0);
    });

    // ---- Virtual controller (first option)
    auto *namePanel = new QFrame;
    namePanel->setObjectName("panel");
    auto *nv = new QVBoxLayout(namePanel);
    nv->setContentsMargins(18, 16, 18, 16);
    nv->setSpacing(12);

    auto *nh2 = new QLabel(tr("Virtual controller"));
    nh2->setObjectName("h2");
    nv->addWidget(nh2);

    auto *nameRow = new QHBoxLayout;
    nameRow->setSpacing(10);
    auto *lblName = new QLabel(tr("Name"));
    lblName->setMinimumWidth(70);
    m_name = new QLineEdit;
    m_name->setMaxLength(64);   // uinput names are limited to 79 bytes and the shortcuts keyboard adds " Keyboard"
    m_name->setPlaceholderText(kDefaultVirtualName);
    nameRow->addWidget(lblName);
    nameRow->addWidget(m_name, 1);
    nv->addLayout(nameRow);

    body->addWidget(namePanel);

    // ---- Language
    auto *langPanel = new QFrame;
    langPanel->setObjectName("panel");
    auto *lgv = new QVBoxLayout(langPanel);
    lgv->setContentsMargins(18, 16, 18, 16);
    lgv->setSpacing(12);
    auto *lgh = new QLabel(tr("Language"));
    lgh->setObjectName("h2");
    lgv->addWidget(lgh);
    auto *lgRow = new QHBoxLayout;
    lgRow->setSpacing(10);
    m_language = new QComboBox;
    m_language->setItemDelegate(new QStyledItemDelegate(m_language));   // same reason as in the editor: the stylesheet paints the rows
    m_language->addItem(tr("System default"), I18n::kSystem);
    for (const I18n::Language &l : m_i18n->languages()) m_language->addItem(l.name, l.code);
    m_language->setCurrentIndex(qMax(0, m_language->findData(m_i18n->choice())));
    lgRow->addWidget(m_language, 1);
    lgv->addLayout(lgRow);

    body->addWidget(langPanel);

    // ---- Application background
    auto *panel = new QFrame;
    panel->setObjectName("panel");
    auto *pv = new QVBoxLayout(panel);
    pv->setContentsMargins(18, 16, 18, 16);
    pv->setSpacing(14);

    auto *h2 = new QLabel(tr("Application background"));
    h2->setObjectName("h2");
    pv->addWidget(h2);

    // Color
    auto *colorRow = new QHBoxLayout;
    colorRow->setSpacing(10);
    auto *lblColor = new QLabel(tr("Color"));
    lblColor->setMinimumWidth(70);
    m_swatch = makeSwatch(tr("Pick color…"));
    m_reset = makeResetButton(tr("Restore default color and opacity (%1, 100 %)").arg(Theme::kDefaultColor));
    colorRow->addWidget(lblColor);
    colorRow->addWidget(m_swatch);
    colorRow->addWidget(m_reset);
    colorRow->addStretch(1);
    pv->addLayout(colorRow);

    // Opacidad
    auto *opRow = new QHBoxLayout;
    opRow->setSpacing(10);
    auto *lblOp = new QLabel(tr("Opacity"));
    lblOp->setMinimumWidth(70);
    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setRange(Theme::kMinOpacity, 100);
    m_pct = new QLabel;
    m_pct->setMinimumWidth(44);
    m_pct->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opRow->addWidget(lblOp);
    opRow->addWidget(m_slider, 1);
    opRow->addWidget(m_pct);
    pv->addLayout(opRow);


    body->addWidget(panel);

    // ---- Accent color
    auto *gcPanel = new QFrame;
    gcPanel->setObjectName("panel");
    auto *gcv = new QVBoxLayout(gcPanel);
    gcv->setContentsMargins(18, 16, 18, 16);
    gcv->setSpacing(14);
    auto *gch = new QLabel(tr("Accent color"));
    gch->setObjectName("h2");
    gcv->addWidget(gch);

    auto *gcRow = new QHBoxLayout;
    gcRow->setSpacing(10);
    auto *lblGc = new QLabel(tr("Color"));
    lblGc->setMinimumWidth(70);
    m_gpSwatch = makeSwatch(tr("Pick color…"));
    m_gpReset = makeResetButton(tr("Restore default accent color (%1)").arg(QString::fromLatin1(Theme::kDefaultAccent)));
    gcRow->addWidget(lblGc);
    gcRow->addWidget(m_gpSwatch);
    gcRow->addWidget(m_gpReset);
    gcRow->addStretch(1);
    gcv->addLayout(gcRow);

    body->addWidget(gcPanel);

    // ---- Controller icon (SVG)
    auto *svgPanel = new QFrame;
    svgPanel->setObjectName("panel");
    auto *sv = new QVBoxLayout(svgPanel);
    sv->setContentsMargins(18, 16, 18, 16);
    sv->setSpacing(14);
    auto *sh = new QLabel(tr("Controller icon"));
    sh->setObjectName("h2");
    sv->addWidget(sh);

    auto *svgRow = new QHBoxLayout;
    svgRow->setSpacing(14);
    m_gpPreview = new GamepadIcon;
    m_gpPreview->setFixedSize(105, 63);
    auto *svgChoose = new QPushButton(tr("Choose icon…"));
    m_svgRemove = makeResetButton(tr("Restore default icon"));
    auto *svgBtns = new QHBoxLayout;
    svgBtns->setSpacing(10);
    svgBtns->addWidget(svgChoose);
    svgBtns->addWidget(m_svgRemove);
    svgBtns->addStretch(1);
    auto *svgInfo = new QVBoxLayout;
    svgInfo->setSpacing(8);
    svgInfo->addLayout(svgBtns);
    svgRow->addWidget(m_gpPreview, 0, Qt::AlignVCenter);
    svgRow->addLayout(svgInfo, 1);
    sv->addLayout(svgRow);

    body->addWidget(svgPanel);

    // ---- About
    auto *aboutPanel = new QFrame;
    aboutPanel->setObjectName("panel");
    auto *abv = new QHBoxLayout(aboutPanel);
    abv->setContentsMargins(18, 16, 18, 16);
    abv->setSpacing(10);
    auto *abh = new QLabel(tr("About"));
    abh->setObjectName("h2");
    auto *abBtn = new QPushButton(tr("About Winter's Unified Controller…"));
    abv->addWidget(abh, 1);
    abv->addWidget(abBtn);
    body->addWidget(aboutPanel);

    body->addStretch(1);

    connect(m_back, &QAbstractButton::clicked, this, &OptionsPage::backRequested);
    connect(m_name, &QLineEdit::editingFinished, this, &OptionsPage::applyName);
    connect(m_name, &QLineEdit::textEdited, this, &OptionsPage::applyNameLive);
    connect(m_swatch, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_theme->color(), window(), tr("Background color"));
        if (c.isValid()) m_theme->setColor(c);
    });
    connect(m_slider, &QSlider::valueChanged, m_theme, &Theme::setOpacity);
    connect(m_reset, &QAbstractButton::clicked, m_theme, &Theme::reset);
    connect(m_theme, &Theme::changed, this, &OptionsPage::refresh);
    connect(m_gpSwatch, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(Theme::accent(), window(), tr("Accent color"));
        if (c.isValid()) m_theme->setAccent(c);
    });
    connect(m_gpReset, &QAbstractButton::clicked, m_theme, &Theme::resetAccent);
    connect(svgChoose, &QPushButton::clicked, this, &OptionsPage::chooseSvg);
    connect(m_svgRemove, &QAbstractButton::clicked, m_theme, &Theme::clearCustomGamepadSvg);
    connect(m_theme, &Theme::gamepadChanged, this, &OptionsPage::refreshGamepad);
    connect(m_language, &QComboBox::activated, this, &OptionsPage::languageChosen);
    connect(abBtn, &QPushButton::clicked, this, [this] { AboutDialog(m_theme, window()).exec(); });

    m_name->setText(m_store->virtualName());
    m_name->setEnabled(!m_store->readOnly());
    refresh();
    refreshGamepad();
}

// Saves while typing, so the restart button is highlighted with the very first changed letter (and back to normal if
// the original name is typed again). An empty box is saved as the default name, but the text is left alone: it is
// only filled in when the field loses focus (applyName), so typing is never interrupted.
void OptionsPage::applyNameLive(const QString &text)
{
    QString name = text.trimmed();
    if (name.isEmpty()) name = kDefaultVirtualName;
    if (name == m_store->virtualName()) return;
    m_store->setVirtualName(name);
}

void OptionsPage::applyName()
{
    QString name = m_name->text().trimmed();
    if (name.isEmpty()) name = kDefaultVirtualName;
    m_name->setText(name);
    if (name == m_store->virtualName()) return;
    m_store->setVirtualName(name);
}

void OptionsPage::refresh()
{
    m_back->setNeutral(m_theme->foreground());
    for (SvgButton *b : {m_reset, m_gpReset, m_svgRemove}) b->setNeutral(m_theme->foreground());

    m_swatch->setStyleSheet(swatchCss
                                .arg(m_theme->color().name()));
    QSignalBlocker b(m_slider);
    m_slider->setValue(m_theme->opacity());
    m_pct->setText(QString("%1 %").arg(m_theme->opacity()));

    const QColor acc = Theme::accent();
    m_gpSwatch->setStyleSheet(swatchCss
                                  .arg(acc.name()));
    m_gpPreview->setColor(m_theme->accentText());
}

void OptionsPage::chooseSvg()
{
    const QString file = QFileDialog::getOpenFileName(window(), tr("Choose controller icon"), QString(),
                                                      tr("SVG images (*.svg);;All files (*)"));
    if (file.isEmpty()) return;
    QString error;
    if (!m_theme->setCustomGamepadSvg(file, &error))
        QMessageBox::warning(window(), tr("Cannot use this icon"), error);
}

void OptionsPage::refreshGamepad()
{
    m_gpPreview->setSource(m_theme->gamepadSvgPath());
    m_gpPreview->setColor(m_theme->accentText());
    const bool custom = m_theme->hasCustomGamepadSvg();
    m_svgRemove->setEnabled(custom);
}

// Saving and applying the language swaps the translators; MainWindow then rebuilds every screen (this one too).
void OptionsPage::languageChosen()
{
    m_i18n->setChoice(m_language->currentData().toString());
}
