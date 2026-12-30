#include "app/MainWindow.h"
#include "core/AppSettings.h"
#include "widgets/ScrollBar.h"
#include "core/ConfigStore.h"
#include "widgets/DeviceCard.h"
#include "pages/EditorPage.h"
#include <memory>
#include "core/I18n.h"
#include "widgets/Icons.h"
#include "input/InputProbe.h"
#include "dialogs/LogWindow.h"
#include "pages/OptionsPage.h"
#include "core/CaptureController.h"
#include "app/Tray.h"
#include "pages/ShortcutsPage.h"
#include "pages/TestPage.h"
#include "theme/Theme.h"
#include "theme/Ui.h"

#include <QApplication>
#include <QCloseEvent>
#include <QFile>
#include <QShowEvent>
#include <QEvent>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QScrollBar>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

// Sizes of the interface (see Ui.h).
static int gap() { return Ui::px(16); }
static int fabSize() { return Ui::px(56); }        // botón + (agregar control)
static int btnSize() { return Ui::px(38); }        // botones de la cabecera

MainWindow::MainWindow(ConfigStore *store, AppSettings *settings, Theme *theme, I18n *i18n, const QString &loadError,
                       QWidget *parent)
    : QWidget(parent), m_store(store), m_settings(settings), m_theme(theme), m_i18n(i18n), m_loadError(loadError)
{
    setWindowTitle("Winter's Unified Controller");
    setAttribute(Qt::WA_TranslucentBackground);
    resize(Ui::px(940), Ui::px(740));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    m_root = new QWidget;
    m_root->setObjectName("Root");
    outer->addWidget(m_root);

    auto *rl = new QVBoxLayout(m_root);
    rl->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget;
    rl->addWidget(m_stack);

    m_capture = new CaptureController(this);
    m_logs = new LogWindow(theme);   // ventana independiente (ver LogWindow.cpp)
    buildPages();

    connect(m_store, &ConfigStore::changed, this, &MainWindow::rebuildCards);
    connect(m_store, &ConfigStore::saveFailed, this, [this](const QString &msg) {
        QMessageBox::critical(this, tr("Save error"), msg);
    });
    connect(m_theme, &Theme::changed, this, &MainWindow::applyTheme);

    // Captura: los logs del daemon alimentan la ventana de logs y deciden qué mandos se pintan con el color de acento.
    connect(m_capture, &CaptureController::logLine, m_logs, &LogWindow::appendLine);
    connect(m_capture, &CaptureController::connectedChanged, this, &MainWindow::refreshConnected);
    connect(m_capture, &CaptureController::stateChanged, this, [this](CaptureController::State st) {
        if (st == CaptureController::Running) rememberCapture(true);
        updateButtons();
    });
    connect(m_capture, &CaptureController::authenticationCancelled, this, [this] { rememberCapture(false); });
    connect(m_capture, &CaptureController::pausedChanged, this, [this] { updateButtons(); });
    connect(m_capture, &CaptureController::commandFailed, this, [this](const QString &output) {
        open();
        QMessageBox::warning(this, tr("Capture error"),
                             tr("The capture stopped with an error.\n\n%1")
                                 .arg(output.isEmpty() ? tr("(no output)") : output));
    });

    // Logging out closes the windows: that must not be turned into "go to the tray".
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] { m_sessionEnding = true; });

    applyTheme();
    rebuildCards();
    updateMinimumSize();
    applyTraySetting();
    QTimer::singleShot(0, this, &MainWindow::resumeCapture);   // once the window is up
}

MainWindow::~MainWindow()
{
    delete m_logs;
}

// Pages of the stack: 0 main, 1 editor, 2 settings, 3 shortcuts. Every page gets its own header buttons.
void MainWindow::buildPages()
{
    m_stack->addWidget(buildMainPage(m_loadError));          // 0
    m_editor = new EditorPage(m_store, m_theme);
    m_stack->addWidget(m_editor);                            // 1
    m_options = new OptionsPage(m_store, m_settings, m_theme, m_i18n);
    connect(m_options, &OptionsPage::trayIconChanged, this, &MainWindow::applyTraySetting);
    m_stack->addWidget(m_options);                           // 2
    m_shortcuts = new ShortcutsPage(m_store, m_theme);
    m_stack->addWidget(m_shortcuts);                         // 3

    m_test = new TestPage(m_store, m_capture, m_theme);
    m_stack->addWidget(m_test);                              // 4

    // Settings: start/stop, logs. Shortcuts and input test: start/stop, logs, settings.
    addHeaderButtons(m_options->headerButtons(), BtnCapture | BtnLogs);
    addHeaderButtons(m_shortcuts->headerButtons(), BtnCapture | BtnLogs | BtnSettings);
    addHeaderButtons(m_test->headerButtons(), BtnCapture | BtnLogs | BtnSettings);
    connect(m_test, &TestPage::backRequested, this, [this] { m_stack->setCurrentIndex(0); });

    connect(m_editor, &EditorPage::finished, this, [this] { m_stack->setCurrentIndex(0); });
    connect(m_options, &OptionsPage::backRequested, this, [this] { m_stack->setCurrentIndex(0); });
    connect(m_shortcuts, &ShortcutsPage::backRequested, this, [this] { m_stack->setCurrentIndex(0); });
}

// The language changed: build every screen again (new texts) and come back to the one that was
// open. What the user was doing in the editor is carried over.
void MainWindow::retranslateUi()
{
    const int page = m_stack->currentIndex();
    const EditorSnapshot editing = m_editor->snapshot();
    const QString tested = m_test->selected();
    clearCardDrag();
    // The old widgets are deleted below; nothing may keep pointing at them.
    m_cards.clear();
    for (auto *list : {&m_captureBtns, &m_testBtns, &m_shortcutsBtns, &m_logsBtns, &m_settingsBtns}) list->clear();
    while (m_stack->count()) {
        QWidget *w = m_stack->widget(0);
        m_stack->removeWidget(w);
        w->deleteLater();   // later: the change may have been requested from a button of one of these pages
    }
    m_cols = 0;
    m_cardSize = 0;
    m_rowsUsed = 0;

    buildPages();
    applyTheme();
    rebuildCards();
    updateMinimumSize();
    if (page == 1) m_editor->restore(editing);
    m_test->select(tested);
    m_stack->setCurrentIndex(page);
}

// Qt sends LanguageChange once per translator that is installed or removed: rebuild once, after all of them.
void MainWindow::scheduleRebuild()
{
    if (m_retranslatePending) return;
    m_retranslatePending = true;
    QTimer::singleShot(0, this, [this] {
        m_retranslatePending = false;
        retranslateUi();
    });
}

void MainWindow::changeEvent(QEvent *ev)
{
    if (ev->type() == QEvent::LanguageChange) {
        scheduleRebuild();
        if (m_tray) m_tray->retranslate();
    }
    QWidget::changeEvent(ev);
}

// Minimum size: exactly 2 columns x 2 rows of cards (plus header, bottom row and margins), so the right edge of the
// second card lines up with the settings button. The title does not count: it is cut off where the buttons start.
void MainWindow::updateMinimumSize()
{
    m_root->ensurePolished();   // applies the style sheet, so the sizeHints use the final fonts
    const int kTop = Ui::pageMargin(), kBottom = Ui::pageMargin(), kSpacing = Ui::px(14);
    int w = 2 * Ui::pageMargin() + 2 * DeviceCard::baseSize() + gap();
    // The other screens must fit too.
    for (int i = 0; i < m_stack->count(); ++i) w = qMax(w, m_stack->widget(i)->minimumSizeHint().width());
    const int h = kTop + m_head->sizeHint().height() + kSpacing
                + 2 * DeviceCard::baseSize() + gap()
                + kSpacing + qMax(fabSize(), m_foot->sizeHint().height()) + kBottom;
    setMinimumSize(w, h);
    resize(qMax(width(), w), qMax(height(), h));
}

QWidget *MainWindow::buildMainPage(const QString &loadError)
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin());
    v->setSpacing(Ui::px(14));

    // Cabecera
    auto *head = new QHBoxLayout;
    head->setSpacing(Ui::px(10));
    auto *title = new QLabel(tr("Winter's Unified Controller"));
    title->setObjectName("title");
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // may be cut off in a narrow window
    // Title, with the pause notice right under it: together they are centered on the buttons.
    m_paused = new QLabel;   // why nothing works right now: one of the "pause_apps" is open (see updateButtons)
    m_paused->setObjectName("paused");
    m_paused->setTextFormat(Qt::PlainText);
    m_paused->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // cut off like the title
    m_paused->hide();
    auto *titleBox = new QVBoxLayout;
    titleBox->setSpacing(0);
    titleBox->addStretch(1);
    titleBox->addWidget(title);
    titleBox->addWidget(m_paused);
    titleBox->addStretch(1);
    head->addLayout(titleBox, 1);
    // De izquierda a derecha: iniciar/detener, probar mando, atajos, logs, opciones.
    addHeaderButtons(head, BtnCapture | BtnTest | BtnShortcuts | BtnLogs | BtnSettings);

    // Botón + (agregar control): cuadrado de esquinas redondeadas, va en la fila inferior a la derecha
    m_addBtn = new SvgButton("add-controller.svg");
    m_addBtn->setShape(SvgButton::Rounded);
    m_addBtn->setRadius(Ui::px(8));
    m_addBtn->setFixedSize(fabSize(), fabSize());
    m_addBtn->setIconSize(Ui::px(30));
    m_addBtn->setToolTip(tr("Add controller"));
    v->addLayout(head);

    if (!loadError.isEmpty()) {
        auto *banner = new QLabel(tr("Could not read controllers.json (%1). To avoid overwriting your file, "
                                     "changes are disabled until you fix it.").arg(loadError));
        banner->setObjectName("banner");
        banner->setWordWrap(true);
        v->addWidget(banner);
        m_addBtn->setEnabled(false);   // start/restart are disabled by updateButtons() (read-only store)
    }

    // Tarjetas
    m_scroll = new QScrollArea;
    m_scroll->setVerticalScrollBar(new ScrollBar(Qt::Vertical, m_scroll));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);   // relayoutCards() turns it on only when needed
    m_cardsHost = new QWidget;
    m_grid = new QGridLayout(m_cardsHost);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setSpacing(gap());
    m_scroll->setWidget(m_cardsHost);
    m_cardsHost->setAutoFillBackground(false);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->viewport()->installEventFilter(this);
    v->addWidget(m_scroll, 1);

    m_empty = new QLabel(tr("No controllers yet.\nPress the + button to map your first controller."));
    m_empty->setProperty("dim", true);
    m_empty->setAlignment(Qt::AlignCenter);
    v->addWidget(m_empty, 1);

    auto *foot = new QLabel(tr("Changes are saved and applied automatically."));
    foot->setProperty("dim", true);
    foot->setWordWrap(true);

    // Fila inferior: texto a la izquierda y el + a la derecha. Al ir en su propia fila, la barra de
    // scroll termina justo encima y nunca pasa por debajo del botón.
    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(Ui::px(12));
    bottom->addWidget(foot, 1, Qt::AlignVCenter);
    bottom->addWidget(m_addBtn, 0, Qt::AlignBottom);
    v->addLayout(bottom);
    m_head = head;
    m_foot = bottom;

    connect(m_addBtn, &QAbstractButton::clicked, this, [this] {
        m_editor->openNew();
        m_stack->setCurrentIndex(1);
    });
    return page;
}

void MainWindow::addHeaderButtons(QBoxLayout *into, int which)
{
    auto make = [&](const QString &icon, const QString &tip, QVector<SvgButton *> &list) {
        auto *b = new SvgButton(icon);
        b->setToolTip(tip);
        b->setFixedSize(btnSize(), btnSize());
        b->setIconSize(Ui::px(24));
        into->addWidget(b, 0, Qt::AlignVCenter);
        list.push_back(b);
        return b;
    };

    if (which & BtnCapture) {
        SvgButton *b = make("start-capture.svg", tr("Start capture"), m_captureBtns);
        connect(b, &QAbstractButton::clicked, this, &MainWindow::toggleCapture);
    }
    if (which & BtnTest) {
        SvgButton *b = make("test-input.svg", tr("Test controller"), m_testBtns);
        connect(b, &QAbstractButton::clicked, this, [this] { m_stack->setCurrentIndex(4); });
    }
    if (which & BtnShortcuts) {
        SvgButton *b = make("shortcuts.svg", tr("Keyboard shortcuts"), m_shortcutsBtns);
        connect(b, &QAbstractButton::clicked, this, [this] { m_stack->setCurrentIndex(3); });
    }
    if (which & BtnLogs) {
        SvgButton *b = make("logs.svg", tr("Logs"), m_logsBtns);
        connect(b, &QAbstractButton::clicked, this, [this] {
            m_logs->show();
            m_logs->raise();
            m_logs->activateWindow();
        });
    }
    if (which & BtnSettings) {
        SvgButton *b = make("settings.svg", tr("Settings"), m_settingsBtns);
        connect(b, &QAbstractButton::clicked, this, [this] { m_stack->setCurrentIndex(2); });
    }
}

void MainWindow::rebuildCards()
{
    clearCardDrag();
    for (DeviceCard *c : m_cards) {
        m_grid->removeWidget(c);
        c->deleteLater();
    }
    m_cards.clear();

    for (int i = 0; i < m_store->count(); ++i) {
        auto *card = new DeviceCard(m_store->device(i), m_theme, m_cardsHost);
        connect(card, &DeviceCard::toggled, this, [this, i](bool on) { m_store->setEnabled(i, on); });
        connect(card, &DeviceCard::editRequested, this, [this, i] {
            if (m_store->readOnly()) return;
            m_editor->openEdit(i);
            m_stack->setCurrentIndex(1);
        });
        connect(card, &DeviceCard::deleteRequested, this, [this, i] { confirmDelete(i); });
        connect(card, &DeviceCard::dragStarted, this, [this, i](const QPoint &at) { startCardDrag(i, at); });
        connect(card, &DeviceCard::dragMoved, this, &MainWindow::moveCardDrag);
        connect(card, &DeviceCard::dragFinished, this, &MainWindow::finishCardDrag);
        m_cards.push_back(card);
    }

    const bool any = !m_cards.isEmpty();
    m_scroll->setVisible(any);
    m_empty->setVisible(!any);

    relayoutCards(true);
    refreshConnected();
}

// Cards are squares of DeviceCard::baseSize(). When they do not fit vertically the scroll bar appears; to make room for it
// (plus the same 12 px of air as the shortcuts page) the cards get a little smaller, keeping their aspect ratio and the
// same number of columns, so the right edge of the grid still lines up with the header buttons.
void MainWindow::relayoutCards(bool force)
{
    const int kBarW = Theme::scrollBarWidth();   // QScrollBar width in the stylesheet (Theme.cpp)
    const int kBarGap = Ui::px(12);     // space between the cards and the scroll bar (as in the shortcuts page)
    const int kMinCard = Ui::px(190);   // below this a column is dropped instead of shrinking further

    const int n = m_cards.size();
    const int full = m_scroll->width();      // frame-less: viewport + scroll bar (if any)
    const int high = m_scroll->height();
    auto colsFor = [](int w) { return qMax(1, (w + gap()) / (DeviceCard::baseSize() + gap())); };

    int cols = colsFor(full);
    int size = DeviceCard::baseSize();
    const int rows0 = (n + cols - 1) / cols;
    const bool bar = n > 0 && rows0 * size + qMax(0, rows0 - 1) * gap() > high;
    if (bar) {
        const int avail = full - kBarW - kBarGap;
        size = qMin(DeviceCard::baseSize(), (avail - (cols - 1) * gap()) / cols);
        if (size < kMinCard) {
            cols = colsFor(avail);
            size = qMin(DeviceCard::baseSize(), (avail - (cols - 1) * gap()) / cols);
        }
    }
    if (!force && cols == m_cols && size == m_cardSize && bar == m_bar) return;

    const int oldCols = m_cols;
    m_cols = cols;            // set first: changing the scroll bar resizes the viewport, which comes back here
    m_cardSize = size;
    m_bar = bar;

    m_scroll->setVerticalScrollBarPolicy(bar ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
    m_grid->setContentsMargins(0, 0, bar ? kBarGap : 0, 0);
    for (DeviceCard *c : std::as_const(m_cards)) c->setCardSize(size);

    while (m_grid->count()) delete m_grid->takeAt(0);        // solo los items, no los widgets
    for (int c = 0; c <= qMax(oldCols, cols) + 1; ++c) m_grid->setColumnStretch(c, c == cols ? 1 : 0);   // columna vacía que absorbe el sobrante
    m_grid->setRowStretch(m_rowsUsed, 0);

    for (int i = 0; i < n; ++i) m_grid->addWidget(m_cards[i], i / cols, i % cols, Qt::AlignLeft | Qt::AlignTop);
    m_rowsUsed = (n + cols - 1) / cols;
    m_grid->setRowStretch(m_rowsUsed, 1);                    // empuja las tarjetas hacia arriba
}

void MainWindow::startCardDrag(int index, const QPoint &grabbedAt)
{
    clearCardDrag();
    if (m_store->readOnly() || m_cards.size() < 2 || index >= m_cards.size()) return;
    DeviceCard *card = m_cards[index];
    m_dragFrom = index;
    m_dragOffset = grabbedAt;

    m_dropMark = new QFrame(m_cardsHost);
    m_dropMark->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dropMark->setStyleSheet(Ui::scaleCss(QString("background: transparent; border: 2px solid %1; border-radius: 8px;")
                                                 .arg(Theme::accent().name())));

    m_dragGhost = new QLabel(m_root);
    m_dragGhost->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dragGhost->setStyleSheet("background: transparent;");
    // The card's own background is translucent: put it on a solid one so the card below does not show through.
    const qreal dpr = card->devicePixelRatioF();
    QPixmap picture(card->size() * dpr);
    picture.setDevicePixelRatio(dpr);
    QColor solid = m_theme->background();
    solid.setAlpha(255);
    picture.fill(solid);
    card->render(&picture, QPoint(), QRegion(), QWidget::DrawChildren);
    m_dragGhost->setPixmap(picture);
    m_dragGhost->resize(card->size());
    m_dragGhost->show();

    auto *fade = new QGraphicsOpacityEffect(card);   // the original stays in place, dimmed
    fade->setOpacity(0.3);
    card->setGraphicsEffect(fade);
}

int MainWindow::cardAt(const QPoint &globalPos) const
{
    if (!m_scroll->viewport()->rect().contains(m_scroll->viewport()->mapFromGlobal(globalPos))) return -1;
    const QPoint p = m_cardsHost->mapFromGlobal(globalPos);
    for (int i = 0; i < m_cards.size(); ++i)
        if (m_cards[i]->geometry().contains(p)) return i;
    return -1;
}

void MainWindow::moveCardDrag(const QPoint &globalPos)
{
    if (m_dragFrom < 0) return;
    // Near the top or bottom edge the list scrolls, to reach cards that are out of view.
    const int y = m_scroll->viewport()->mapFromGlobal(globalPos).y();
    QScrollBar *bar = m_scroll->verticalScrollBar();
    if (y < 30) bar->setValue(bar->value() - 12);
    else if (y > m_scroll->viewport()->height() - 30) bar->setValue(bar->value() + 12);

    m_dragGhost->move(m_root->mapFromGlobal(globalPos) - m_dragOffset);
    m_dragGhost->raise();

    const int over = cardAt(globalPos);
    const bool valid = over >= 0 && over != m_dragFrom;
    if (valid) {
        m_dropMark->setGeometry(m_cards[over]->geometry());
        m_dropMark->raise();
    }
    m_dropMark->setVisible(valid);
}

void MainWindow::finishCardDrag(const QPoint &globalPos)
{
    const int from = m_dragFrom;
    const int to = from < 0 ? -1 : cardAt(globalPos);
    clearCardDrag();
    if (to >= 0) m_store->move(from, to);   // released outside any card: nothing changes
}

void MainWindow::clearCardDrag()
{
    if (m_dragFrom >= 0 && m_dragFrom < m_cards.size()) m_cards[m_dragFrom]->setGraphicsEffect(nullptr);
    m_dragFrom = -1;
    delete m_dragGhost;
    m_dragGhost = nullptr;
    delete m_dropMark;
    m_dropMark = nullptr;
}

void MainWindow::refreshConnected()
{
    // Color de acento solo cuando el daemon anunció (en sus logs) que tomó ese mando.
    const QSet<QString> captured = m_capture->connectedNames();
    for (int i = 0; i < m_cards.size(); ++i)
        m_cards[i]->setConnected(captured.contains(InputProbe::normalize(m_store->device(i).name)));
}

void MainWindow::toggleCapture()
{
    switch (m_capture->state()) {
    case CaptureController::Stopped: startCapture(); break;
    case CaptureController::Starting:   // from the tray: cancels a pending start
    case CaptureController::Running:
        rememberCapture(false);   // stopped by the user: the next launch stays stopped
        m_capture->stop();
        break;
    case CaptureController::Stopping: break;
    }
}

void MainWindow::startCapture()
{
    if (m_store->readOnly()) return;
    if (!m_store->createIfMissing()) return;   // the error is reported through saveFailed
    m_capture->start(m_store->path());
}

void MainWindow::rememberCapture(bool on)
{
    m_settings->setValue(AppSettings::kCaptureActive, on);
    m_settings->flush();   // right away: the app may be killed at any moment
}

void MainWindow::resumeCapture()
{
    if (m_settings->value(AppSettings::kCaptureActive, false).toBool() && m_capture->state() == CaptureController::Stopped)
        startCapture();
}

bool MainWindow::runInBackground() const
{
    // By default only on Plasma, where there is also a tray icon to come back from.
    return m_settings->value(AppSettings::kRunInBackground, Tray::supported()).toBool();
}

void MainWindow::applyTraySetting()
{
    const bool wanted = Tray::supported() && m_settings->value(AppSettings::kTrayIcon, true).toBool();
    if (wanted == (m_tray != nullptr)) return;
    if (!wanted) {
        delete m_tray;
        m_tray = nullptr;
        return;
    }
    m_tray = new Tray(this);
    connect(m_tray, &Tray::openRequested, this, &MainWindow::open);
    connect(m_tray, &Tray::toggleRequested, this, &MainWindow::toggleCapture);
    connect(m_tray, &Tray::quitRequested, this, &MainWindow::quit);
    updateButtons();   // Play / Pause must show the current state
}

void MainWindow::updateButtons()
{
    const QColor fg = m_theme->foreground();

    // Ajustes, atajos y logs: gris neutro
    for (const auto &list : {m_settingsBtns, m_shortcutsBtns, m_logsBtns, m_testBtns})
        for (SvgButton *b : list) b->setNeutral(fg);

    // Captura: gris con play si está parada, rojo con stop si está en marcha
    const auto st = m_capture->state();
    for (SvgButton *b : m_captureBtns) {
        if (st == CaptureController::Stopped) {
            b->setIconResource("start-capture.svg");
            b->setNeutral(fg);
            b->setToolTip(tr("Start capture"));
            b->setEnabled(!m_store->readOnly());
        } else {
            const QColor red("#e04646");
            b->setIconResource("stop-capture.svg");
            b->setColors(Qt::white, red, red.lighter(112), red.darker(115));
            b->setEnabled(st != CaptureController::Stopping);
            b->setToolTip(st == CaptureController::Running ? tr("Stop capture")
                          : st == CaptureController::Starting ? tr("Starting…") : tr("Stopping…"));
        }
    }

    if (m_tray)
        m_tray->setCapturing(st == CaptureController::Running || st == CaptureController::Starting,
                             st == CaptureController::Stopping, !m_store->readOnly());

    // Aviso de pausa
    const QString apps = m_capture->pausedBy();
    m_paused->setText(tr("Paused while %1 is open.").arg(apps));
    m_paused->setToolTip(m_paused->text());
    m_paused->setVisible(st != CaptureController::Stopped && !apps.isEmpty());

    // + flotante: color de acento
    const QColor acc = Theme::accent();
    m_addBtn->setColors(Theme::onAccent(), acc, Theme::accentHover(), Theme::accentPressed());
}

void MainWindow::confirmDelete(int index)
{
    if (m_store->readOnly()) return;
    const QString name = m_store->device(index).name;
    const auto r = QMessageBox::question(this, tr("Delete controller"),
                                         tr("Delete “%1” and all its mapping?").arg(name),
                                         QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (r == QMessageBox::Yes) m_store->remove(index);
}

void MainWindow::applyTheme()
{
    const QString css = m_theme->styleSheet();
    if (css != m_appliedCss) {            // opacity is part of it: the surfaces get more solid
        m_appliedCss = css;
        m_root->setStyleSheet(css);
    }
    setProperty(ScrollBar::kBackdropProperty, m_theme->background());   // what ScrollBar paints under itself (same as paintEvent)
    for (DeviceCard *c : m_cards) c->setForeground(m_theme->foreground());
    updateButtons();
    update();
}

void MainWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), m_theme->background());
}

bool MainWindow::eventFilter(QObject *obj, QEvent *ev)
{
    if (m_scroll && obj == m_scroll->viewport() && ev->type() == QEvent::Resize) relayoutCards();
    return QWidget::eventFilter(obj, ev);
}

void MainWindow::showEvent(QShowEvent *ev)
{
    QWidget::showEvent(ev);
    updateMinimumSize();   // ya con estilos y fuentes aplicados, los tamaños de la cabecera son los reales
}

void MainWindow::open()
{
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void MainWindow::quit()
{
    if (m_quitting) return;
    m_quitting = true;
    m_capture->shutdown();
    m_logs->close();
    qApp->quit();
}

void MainWindow::closeEvent(QCloseEvent *ev)
{
    m_logs->close();   // the log window is independent
    if (!m_quitting && !m_sessionEnding && runInBackground()) {
        hide();        // the capture goes on; the hidden pages let go of what they were reading
        ev->ignore();
        return;
    }
    QWidget::closeEvent(ev);
    quit();
}
