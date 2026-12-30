#include "pages/OptionsPage.h"
#include "app/Tray.h"
#include "dialogs/AboutDialog.h"
#include "core/AppSettings.h"
#include "core/ConfigStore.h"
#include "core/I18n.h"
#include "widgets/Icons.h"
#include "widgets/ScrollBar.h"
#include "theme/Theme.h"
#include "widgets/ThemedComboBox.h"
#include "widgets/ToggleSwitch.h"
#include "theme/Ui.h"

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
#include <QShowEvent>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

static constexpr const char *kDefaultVirtualName = "Winter's Unified Controller";
static int btnSize() { return Ui::px(38); }
static int swatchSize() { return Ui::px(34); }

// The color square itself opens the color dialog.
static QPushButton *makeSwatch(const QString &tip)
{
    auto *b = new QPushButton;
    b->setFixedSize(swatchSize(), swatchSize());
    b->setCursor(Qt::PointingHandCursor);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    return b;
}

static QString swatchCss(const QColor &color)
{
    return Ui::scaleCss(QStringLiteral(
        "QPushButton { background:%1; border:1px solid rgba(128,128,128,160); border-radius:4px; padding:0; }"
        "QPushButton:hover, QPushButton:focus { border:2px solid rgba(128,128,128,230); }").arg(color.name()));
}

static SvgButton *makeResetButton(const QString &tip)
{
    auto *b = new SvgButton("restart.svg");
    b->setFixedSize(swatchSize(), swatchSize());
    b->setIconSize(Ui::px(20));
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    return b;
}

OptionsPage::OptionsPage(ConfigStore *store, AppSettings *settings, Theme *theme, I18n *i18n, QWidget *parent)
    : QWidget(parent), m_store(store), m_theme(theme), m_i18n(i18n)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin());
    v->setSpacing(Ui::px(16));

    // Header: back (icon only) · title · [restart] [start/stop] [logs]
    auto *head = new QHBoxLayout;
    head->setSpacing(Ui::px(10));
    m_back = new SvgButton("back.svg");
    m_back->setFixedSize(btnSize(), btnSize());
    m_back->setIconSize(Ui::px(22));
    m_back->setTrimToContent(true);
    m_back->setIconOffset(QPointF(-Ui::px(1), 0));   // the chevron looks better 2 px further left
    m_back->setToolTip(tr("Back"));
    auto *title = new QLabel(tr("Settings"));
    title->setObjectName("title");
    head->addWidget(m_back, 0, Qt::AlignVCenter);
    head->addSpacing(Ui::px(2));
    head->addWidget(title, 1, Qt::AlignVCenter);
    m_headerButtons = new QHBoxLayout;
    m_headerButtons->setSpacing(Ui::px(10));
    head->addLayout(m_headerButtons);
    v->addLayout(head);

    // The panels live in a scroll area: together they can be taller than the window.
    auto *scroll = new QScrollArea;
    scroll->setVerticalScrollBar(new ScrollBar(Qt::Vertical, scroll));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget;
    scroll->viewport()->setAutoFillBackground(false);
    auto *body = new QVBoxLayout(host);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(Ui::px(16));
    scroll->setWidget(host);
    host->setAutoFillBackground(false);   // after setWidget(), which turns it on
    v->addWidget(scroll, 1);
    // Standard air (12 px) between the panels and the scroll bar, only while the bar is there.
    connect(scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, [body](int, int max) {
        const int right = max > 0 ? Ui::px(12) : 0;
        if (body->contentsMargins().right() != right) body->setContentsMargins(0, 0, right, 0);
    });

    // ---- Virtual controller (first option)
    auto *namePanel = new QFrame;
    namePanel->setObjectName("panel");
    auto *nv = new QVBoxLayout(namePanel);
    nv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    nv->setSpacing(Ui::px(12));

    auto *nh2 = new QLabel(tr("Virtual controller"));
    nh2->setObjectName("h2");
    // "Name changed" goes next to the title, so showing it does not move anything.
    m_nameStatus = new QLabel(tr("Name changed"));
    m_nameStatus->setProperty("ok", true);
    m_nameStatus->hide();
    m_nameStatusTimer = new QTimer(this);
    m_nameStatusTimer->setSingleShot(true);
    m_nameStatusTimer->setInterval(3000);
    connect(m_nameStatusTimer, &QTimer::timeout, m_nameStatus, &QWidget::hide);
    auto *nameTitle = new QHBoxLayout;
    nameTitle->addWidget(nh2);
    nameTitle->addStretch(1);
    nameTitle->addWidget(m_nameStatus);
    nv->addLayout(nameTitle);

    auto *nameRow = new QHBoxLayout;
    nameRow->setSpacing(Ui::px(10));
    auto *lblName = new QLabel(tr("Name"));
    lblName->setMinimumWidth(Ui::px(70));
    m_rowLabels.push_back(lblName);
    m_name = new QLineEdit;
    m_name->setMaxLength(64);   // uinput names are limited to 79 bytes and the shortcuts keyboard adds " Keyboard"
    m_name->setPlaceholderText(kDefaultVirtualName);
    nameRow->addWidget(lblName);
    nameRow->addWidget(m_name, 1);
    nv->addLayout(nameRow);
    body->addWidget(namePanel);

    // ---- Language · Theme (always side by side, also at the smallest window)
    auto *generalRow = new QHBoxLayout;
    generalRow->setSpacing(Ui::px(16));
    body->addLayout(generalRow);

    // ---- Language
    auto *langPanel = new QFrame;
    langPanel->setObjectName("panel");
    auto *lgv = new QVBoxLayout(langPanel);
    lgv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    lgv->setSpacing(Ui::px(12));
    auto *lgh = new QLabel(tr("Language"));
    lgh->setObjectName("h2");
    lgv->addStretch(1);   // with the one at the end: content centered vertically
    lgv->addWidget(lgh);
    auto *lgRow = new QHBoxLayout;
    lgRow->setSpacing(Ui::px(10));
    auto *language = new ThemedComboBox;
    language->setWheelEnabled(false);
    language->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    language->setMinimumContentsLength(8);
    m_language = language;
    m_language->addItem(tr("System default"), I18n::kSystem);
    for (const I18n::Language &l : m_i18n->languages()) m_language->addItem(l.name, l.code);
    m_language->setCurrentIndex(qMax(0, m_language->findData(m_i18n->choice())));
    lgRow->addWidget(m_language, 1);
    lgv->addLayout(lgRow);
    lgv->addStretch(1);
    generalRow->addWidget(langPanel, 1);

    // ---- Theme (light / dark)
    auto *modePanel = new QFrame;
    modePanel->setObjectName("panel");
    auto *mdv = new QVBoxLayout(modePanel);
    mdv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    mdv->setSpacing(Ui::px(12));
    auto *mdh = new QLabel(tr("Theme"));
    mdh->setObjectName("h2");
    mdv->addStretch(1);   // with the one at the end: content centered vertically
    mdv->addWidget(mdh);
    auto *mode = new ThemedComboBox;
    mode->setWheelEnabled(false);
    mode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    mode->setMinimumContentsLength(8);
    m_mode = mode;
    m_mode->addItem(tr("Light"));   // index 0 = light (see refresh and themeChosen)
    m_mode->addItem(tr("Dark"));
    m_mode->setAccessibleName(tr("Theme"));
    mdv->addWidget(m_mode);
    mdv->addStretch(1);
    generalRow->addWidget(modePanel, 1);

    // ---- Application background
    auto *panel = new QFrame;
    panel->setObjectName("panel");
    auto *pv = new QVBoxLayout(panel);
    pv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    pv->setSpacing(Ui::px(14));

    auto *h2 = new QLabel(tr("Application background"));
    h2->setObjectName("h2");
    pv->addStretch(1);   // with the one at the end: content centered vertically
    pv->addWidget(h2);

    // Color
    auto *colorRow = new QHBoxLayout;
    colorRow->setSpacing(Ui::px(10));
    auto *lblColor = new QLabel(tr("Color"));
    lblColor->setMinimumWidth(Ui::px(70));
    m_rowLabels.push_back(lblColor);
    m_swatch = makeSwatch(tr("Pick color…"));
    m_reset = makeResetButton(QString());   // its tooltip depends on the theme: see refresh()
    colorRow->addWidget(lblColor);
    colorRow->addWidget(m_swatch);
    colorRow->addWidget(m_reset);
    colorRow->addStretch(1);
    pv->addLayout(colorRow);

    // Opacidad
    auto *opRow = new QHBoxLayout;
    opRow->setSpacing(Ui::px(10));
    auto *lblOp = new QLabel(tr("Opacity"));
    lblOp->setMinimumWidth(Ui::px(70));
    m_rowLabels.push_back(lblOp);
    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setRange(Theme::kMinOpacity, 100);
    // The widget must be taller than the handle, or the style clips it (and the circle turns into an oval).
    m_slider->setFixedHeight(Theme::sliderMetrics().handle + Ui::px(4));
    m_pct = new QLabel;
    m_pct->setMinimumWidth(Ui::px(44));
    m_pct->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opRow->addWidget(lblOp);
    opRow->addWidget(m_slider, 1);
    opRow->addWidget(m_pct);
    pv->addLayout(opRow);
    pv->addStretch(1);
    body->addWidget(panel);

    // ---- Accent color · Controller icon (always side by side)
    auto *lookRow = new QHBoxLayout;
    lookRow->setSpacing(Ui::px(16));
    body->addLayout(lookRow);

    // ---- Accent color
    auto *gcPanel = new QFrame;
    gcPanel->setObjectName("panel");
    auto *gcv = new QVBoxLayout(gcPanel);
    gcv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    gcv->setSpacing(Ui::px(14));
    auto *gch = new QLabel(tr("Accent color"));
    gch->setObjectName("h2");
    gcv->addStretch(1);   // with the one at the end: content centered vertically
    gcv->addWidget(gch);

    auto *gcRow = new QHBoxLayout;
    gcRow->setSpacing(Ui::px(10));
    auto *lblGc = new QLabel(tr("Color"));
    lblGc->setMinimumWidth(Ui::px(70));
    m_rowLabels.push_back(lblGc);
    m_gpSwatch = makeSwatch(tr("Pick color…"));
    m_gpReset = makeResetButton(tr("Restore default accent color (%1)").arg(QString::fromLatin1(Theme::kDefaultAccent)));
    gcRow->addWidget(lblGc);
    gcRow->addWidget(m_gpSwatch);
    gcRow->addWidget(m_gpReset);
    gcRow->addStretch(1);
    gcv->addLayout(gcRow);
    gcv->addStretch(1);
    lookRow->addWidget(gcPanel, 1);

    // ---- Controller icon (SVG)
    auto *svgPanel = new QFrame;
    svgPanel->setObjectName("panel");
    auto *sv = new QVBoxLayout(svgPanel);
    // The title sits higher than in the other panels and there is little air around the icon, to give it a big preview.
    sv->setContentsMargins(Ui::px(18), Ui::px(8), Ui::px(18), Ui::px(6));
    auto *sh = new QLabel(tr("Controller icon"));
    sh->setObjectName("h2");

    // Title and icon are centered in the card. They share a column, so the hover background of the icon is as wide as
    // the title, whatever the length of the translation.
    auto *column = new QVBoxLayout;
    column->setSpacing(Ui::px(2));
    m_gpPreview = new GamepadPicker;
    m_gpPreview->setFixedHeight(Ui::px(72));
    m_gpPreview->setMinimumWidth(Ui::px(72));   // for very short translations
    m_gpPreview->setTips(tr("Choose icon…"), tr("Restore default icon"));
    column->addWidget(sh, 0, Qt::AlignHCenter);
    column->addWidget(m_gpPreview);
    auto *centered = new QHBoxLayout;   // equal air at both sides of the column
    centered->addStretch(1);
    centered->addLayout(column);
    centered->addStretch(1);
    sv->addLayout(centered);
    sv->addStretch(1);
    lookRow->addWidget(svgPanel, 1);

    // ---- Tray icon · Run in the background
    auto *windowPanel = new QFrame;
    windowPanel->setObjectName("panel");
    auto *wv = new QVBoxLayout(windowPanel);
    wv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    wv->setSpacing(Ui::px(14));

    // Title and explanation on the left, the switch on the right.
    auto addSwitch = [wv](const QString &name, const QString &help) {
        auto *row = new QHBoxLayout;
        row->setSpacing(Ui::px(12));
        auto *texts = new QVBoxLayout;
        texts->setSpacing(Ui::px(2));
        auto *title = new QLabel(name);
        title->setObjectName("h2");
        title->setWordWrap(true);
        auto *info = new QLabel(help);
        info->setProperty("dim", true);
        info->setWordWrap(true);
        texts->addWidget(title);
        texts->addWidget(info);
        auto *toggle = new ToggleSwitch;
        toggle->setAccessibleName(name);
        row->addLayout(texts, 1);
        row->addWidget(toggle, 0, Qt::AlignVCenter);
        wv->addLayout(row);
        return toggle;
    };

    const bool tray = Tray::supported();
    auto *trayToggle = addSwitch(tr("Tray icon"), tray ? tr("Show the icon in the system tray.")
                                                       : tr("Only available on KDE Plasma for now."));
    trayToggle->setChecked(tray && settings->value(AppSettings::kTrayIcon, true).toBool());
    trayToggle->setEnabled(tray);
    connect(trayToggle, &QAbstractButton::toggled, this, [this, settings](bool on) {
        settings->setValue(AppSettings::kTrayIcon, on);
        emit trayIconChanged();
    });

    auto *backgroundToggle = addSwitch(tr("Keep running in the background"),
                                       tr("When the window is closed. Open the app again to show it. "
                                          "If off, closing also stops the capture."));
    backgroundToggle->setChecked(settings->value(AppSettings::kRunInBackground, tray).toBool());
    connect(backgroundToggle, &QAbstractButton::toggled, this,
            [settings](bool on) { settings->setValue(AppSettings::kRunInBackground, on); });
    body->addWidget(windowPanel);

    // ---- Pause while these applications are running
    auto *appsPanel = new QFrame;
    appsPanel->setObjectName("panel");
    auto *apv = new QVBoxLayout(appsPanel);
    apv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    apv->setSpacing(Ui::px(12));
    auto *aph = new QLabel(tr("Pause for applications"));
    aph->setObjectName("h2");
    // Confirmation next to the title, like the one of the virtual controller's name.
    m_appsStatus = new QLabel;
    m_appsStatus->setProperty("ok", true);
    m_appsStatus->hide();
    m_appsStatusTimer = new QTimer(this);
    m_appsStatusTimer->setSingleShot(true);
    m_appsStatusTimer->setInterval(3000);
    connect(m_appsStatusTimer, &QTimer::timeout, m_appsStatus, &QWidget::hide);
    auto *appsTitle = new QHBoxLayout;
    appsTitle->addWidget(aph);
    appsTitle->addStretch(1);
    appsTitle->addWidget(m_appsStatus);
    apv->addLayout(appsTitle);
    auto *apHelp = new QLabel(tr("Pauses while any is open. Separate with commas."));
    apHelp->setProperty("dim", true);
    apHelp->setWordWrap(true);
    apv->addWidget(apHelp);
    m_pauseApps = new QLineEdit;
    m_pauseApps->setPlaceholderText("retroarch, eldenring.exe");
    apv->addWidget(m_pauseApps);
    body->addWidget(appsPanel);

    // ---- About
    auto *aboutPanel = new QFrame;
    aboutPanel->setObjectName("panel");
    auto *abv = new QHBoxLayout(aboutPanel);
    abv->setContentsMargins(Ui::px(18), Ui::px(16), Ui::px(18), Ui::px(16));
    abv->setSpacing(Ui::px(10));
    auto *abh = new QLabel(tr("About"));
    abh->setObjectName("h2");
    auto *abBtn = new QPushButton(tr("About Winter's Unified Controller…"));
    abv->addWidget(abh, 1);
    abv->addWidget(abBtn);
    body->addWidget(aboutPanel);

    body->addStretch(1);

    connect(m_back, &QAbstractButton::clicked, this, &OptionsPage::backRequested);
    connect(m_name, &QLineEdit::editingFinished, this, &OptionsPage::applyName);
    connect(m_name, &QLineEdit::returnPressed, m_name, &QWidget::clearFocus);   // the border goes away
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
    connect(m_gpPreview, &GamepadPicker::editRequested, this, &OptionsPage::chooseSvg);
    connect(m_gpPreview, &GamepadPicker::resetRequested, m_theme, &Theme::clearCustomGamepadSvg);
    connect(m_theme, &Theme::gamepadChanged, this, &OptionsPage::refreshGamepad);
    connect(m_language, &QComboBox::activated, this, &OptionsPage::languageChosen);
    connect(m_mode, &QComboBox::activated, this, &OptionsPage::themeChosen);
    connect(abBtn, &QPushButton::clicked, this, [this] { AboutDialog(m_theme, window()).exec(); });

    connect(m_pauseApps, &QLineEdit::textEdited, this, &OptionsPage::applyPauseApps);
    connect(m_pauseApps, &QLineEdit::editingFinished, this, &OptionsPage::confirmPauseApps);
    connect(m_pauseApps, &QLineEdit::returnPressed, m_pauseApps, &QWidget::clearFocus);

    m_pauseApps->setText(m_store->pauseApps().join(", "));
    m_pauseApps->setEnabled(!m_store->readOnly());
    m_confirmedApps = m_store->pauseApps();
    m_name->setText(m_store->virtualName());
    m_name->setEnabled(!m_store->readOnly());
    refresh();
    refreshGamepad();
}

// The labels of the rows (Name, Color, Opacity, Color) get the same width, the one the longest needs: a long word in
// another language grows the column instead of being cut off, and the controls next to them still line up.
void OptionsPage::showEvent(QShowEvent *ev)
{
    QWidget::showEvent(ev);
    int w = Ui::px(70);
    for (QLabel *l : std::as_const(m_rowLabels)) {
        l->ensurePolished();   // the font comes from the style sheet
        w = qMax(w, l->fontMetrics().horizontalAdvance(l->text()) + 2 * l->margin() + 2);
    }
    for (QLabel *l : std::as_const(m_rowLabels)) l->setMinimumWidth(w);
}

// Applied when the field is left or Enter is pressed, never while typing: the running capture creates the virtual
// controller again for every new name.
// Leaving the page or closing the window does not always end the editing of the field.
void OptionsPage::hideEvent(QHideEvent *ev)
{
    if (m_name->isModified()) applyName();
    m_nameStatusTimer->stop();
    m_nameStatus->hide();
    m_appsStatusTimer->stop();
    m_appsStatus->hide();
    m_confirmedApps = m_store->pauseApps();   // already saved while typing
    QWidget::hideEvent(ev);
}

void OptionsPage::applyName()
{
    QString name = m_name->text().trimmed();
    if (name.isEmpty()) name = kDefaultVirtualName;
    m_name->setText(name);
    if (name == m_store->virtualName()) return;
    if (!m_store->setVirtualName(name)) return;
    m_nameStatus->show();
    m_nameStatusTimer->start();
}

// Saved while typing. The text is left as typed.
void OptionsPage::applyPauseApps(const QString &text)
{
    QStringList apps;
    for (const QString &part : text.split(',')) {
        const QString app = part.trimmed();
        if (!app.isEmpty()) apps << app;
    }
    m_store->setPauseApps(apps);
}

// Enter, or leaving the field: says what changed since the last time.
void OptionsPage::confirmPauseApps()
{
    const QStringList apps = m_store->pauseApps();
    if (apps == m_confirmedApps) return;
    bool added = false;
    for (const QString &app : apps) added = added || !m_confirmedApps.contains(app, Qt::CaseInsensitive);
    m_confirmedApps = apps;
    m_appsStatus->setText(added ? tr("Application added") : tr("List updated"));
    m_appsStatus->show();
    m_appsStatusTimer->start();
}

void OptionsPage::refresh()
{
    m_back->setNeutral(m_theme->foreground());
    for (SvgButton *b : {m_reset, m_gpReset}) b->setNeutral(m_theme->foreground());

    const QString resetTip = tr("Restore default color and opacity (%1, 100 %)").arg(m_theme->defaultColor());
    m_reset->setToolTip(resetTip);
    m_reset->setAccessibleName(resetTip);
    {
        QSignalBlocker block(m_mode);
        m_mode->setCurrentIndex(m_theme->isLight() ? 0 : 1);
    }
    m_swatch->setStyleSheet(swatchCss(m_theme->color()));
    QSignalBlocker b(m_slider);
    m_slider->setValue(m_theme->opacity());
    m_pct->setText(QString("%1 %").arg(m_theme->opacity()));

    const QColor acc = Theme::accent();
    m_gpSwatch->setStyleSheet(swatchCss(acc));
    m_gpPreview->setColor(m_theme->accentText());
    m_gpPreview->setOverlayColor(m_theme->foreground());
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
    m_gpPreview->setResetEnabled(custom);
}

// Saving and applying the language swaps the translators; MainWindow then rebuilds every screen (this one too).
void OptionsPage::languageChosen()
{
    m_i18n->setChoice(m_language->currentData().toString());
}

void OptionsPage::themeChosen()
{
    m_theme->setLight(m_mode->currentIndex() == 0);
}
