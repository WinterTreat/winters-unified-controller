#include "MainWindow.h"
#include "ScrollBar.h"
#include "ConfigStore.h"
#include "DeviceCard.h"
#include "EditorPage.h"
#include "I18n.h"
#include "Icons.h"
#include "InputProbe.h"
#include "LogWindow.h"
#include "OptionsPage.h"
#include "ServiceController.h"
#include "ShortcutsPage.h"
#include "Theme.h"
#include "Zoom.h"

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
#include <QShortcut>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

// Sizes at the current interface zoom (see Zoom.h); the screens are built again when it changes.
static int gap() { return Zoom::px(16); }
static int sideMargin() { return Zoom::px(28); }
static int bottomMargin() { return sideMargin(); }   // the + button is the same distance from the bottom edge as from the right one
static int fabSize() { return Zoom::px(56); }        // botón + (agregar control)
static int btnSize() { return Zoom::px(38); }        // botones de la cabecera

MainWindow::MainWindow(ConfigStore *store, Theme *theme, I18n *i18n, const QString &loadError, QWidget *parent)
    : QWidget(parent), m_store(store), m_theme(theme), m_i18n(i18n), m_loadError(loadError)
{
    setWindowTitle("Winter's Unified Controller");
    setAttribute(Qt::WA_TranslucentBackground);
    resize(Zoom::px(940), Zoom::px(740));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    m_root = new QWidget;
    m_root->setObjectName("Root");
    outer->addWidget(m_root);

    auto *rl = new QVBoxLayout(m_root);
    rl->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget;
    rl->addWidget(m_stack);

    m_service = new ServiceController(this);
    m_logs = new LogWindow(theme);   // ventana independiente (ver LogWindow.cpp)
    buildPages();

    connect(m_store, &ConfigStore::changed, this, &MainWindow::rebuildCards);
    connect(m_store, &ConfigStore::saveFailed, this, [this](const QString &msg) {
        QMessageBox::critical(this, tr("Save error"), msg);
    });
    connect(m_theme, &Theme::changed, this, &MainWindow::applyTheme);
    setupZoom();

    // Servicio: los logs (journalctl) alimentan la ventana de logs y deciden qué mandos se pintan en verde.
    connect(m_service, &ServiceController::logLine, m_logs, &LogWindow::appendLine);
    connect(m_service, &ServiceController::connectedChanged, this, &MainWindow::refreshConnected);
    connect(m_service, &ServiceController::stateChanged, this, [this] { updateButtons(); });
    // Highlighted restart button: the file changed after the service loaded it.
    m_appliedConfig = m_store->fingerprint();
    connect(m_store, &ConfigStore::modified, this, [this] { updateButtons(); });
    connect(m_service, &ServiceController::invocationStarted, this, [this] {
        const bool fresh = !m_requestedConfig.isNull() && m_requestedAge.isValid() && m_requestedAge.elapsed() < 30000;
        m_appliedConfig = fresh ? m_requestedConfig : m_store->fingerprint();
        m_requestedConfig.clear();
        updateButtons();
    });
    connect(m_service, &ServiceController::commandFailed, this, [this](const QString &output) {
        QMessageBox::warning(this, tr("Service error"),
                             tr("The winters-unified-controller service could not be changed.\n\n%1")
                                 .arg(output.isEmpty() ? tr("(no output)") : output));
    });

    applyTheme();
    rebuildCards();
    updateMinimumSize();
}

MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    delete m_logs;
}

// Ctrl + / Ctrl - / Ctrl 0 and Ctrl + mouse wheel (see eventFilter). The screens are built again at the new zoom.
void MainWindow::setupZoom()
{
    auto add = [this](QList<QKeySequence> keys, const QList<QKeySequence> &extra, auto action) {
        for (const QKeySequence &k : extra)
            if (!keys.contains(k)) keys.push_back(k);
        auto *sc = new QShortcut(this);
        sc->setContext(Qt::ApplicationShortcut);   // also from the logs window
        sc->setKeys(keys);
        connect(sc, &QShortcut::activated, this, action);
    };
    // Ctrl + "+" is Ctrl + "=" on many keyboards, and the keypad has its own keys.
    add(QKeySequence::keyBindings(QKeySequence::ZoomIn), {QKeySequence(QStringLiteral("Ctrl++")), QKeySequence(QStringLiteral("Ctrl+="))},
        [this] { zoomBy(+1); });
    add(QKeySequence::keyBindings(QKeySequence::ZoomOut), {QKeySequence(QStringLiteral("Ctrl+-"))}, [this] { zoomBy(-1); });
    add({}, {QKeySequence(QStringLiteral("Ctrl+0"))}, [] {
        if (Zoom *z = Zoom::instance(); z && !QApplication::activeModalWidget()) z->reset();
    });

    qApp->installEventFilter(this);   // the mouse wheel, wherever the pointer is
    if (Zoom *z = Zoom::instance()) connect(z, &Zoom::changed, this, &MainWindow::scheduleRebuild);
}

void MainWindow::zoomBy(int steps)
{
    // A dialog is open (color picker, message...): the screens behind it must not be rebuilt under it.
    if (QApplication::activeModalWidget()) return;
    if (Zoom *z = Zoom::instance()) z->stepBy(steps);
}

// Pages of the stack: 0 main, 1 editor, 2 settings, 3 shortcuts. Every page gets its own header buttons.
void MainWindow::buildPages()
{
    m_stack->addWidget(buildMainPage(m_loadError));          // 0
    m_editor = new EditorPage(m_store, m_theme);
    m_stack->addWidget(m_editor);                            // 1
    m_options = new OptionsPage(m_store, m_theme, m_i18n);
    m_stack->addWidget(m_options);                           // 2
    m_shortcuts = new ShortcutsPage(m_store, m_theme);
    m_stack->addWidget(m_shortcuts);                         // 3

    // Settings: restart, start/stop, logs. Shortcuts: restart, start/stop, logs, settings.
    addHeaderButtons(m_options->headerButtons(), BtnRestart | BtnCapture | BtnLogs);
    addHeaderButtons(m_shortcuts->headerButtons(), BtnRestart | BtnCapture | BtnLogs | BtnSettings);

    connect(m_editor, &EditorPage::finished, this, [this] { m_stack->setCurrentIndex(0); });
    connect(m_options, &OptionsPage::backRequested, this, [this] { m_stack->setCurrentIndex(0); });
    connect(m_shortcuts, &ShortcutsPage::backRequested, this, [this] { m_stack->setCurrentIndex(0); });
}

// The language or the zoom changed: build every screen again (new texts / new sizes) and come back to the one that was
// open. What the user was doing in the editor is carried over.
void MainWindow::retranslateUi()
{
    const int page = m_stack->currentIndex();
    const EditorSnapshot editing = m_editor->snapshot();
    clearCardDrag();
    // The old widgets are deleted below; nothing may keep pointing at them.
    m_cards.clear();
    for (auto *list : {&m_captureBtns, &m_restartBtns, &m_shortcutsBtns, &m_logsBtns, &m_settingsBtns}) list->clear();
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
    m_stack->setCurrentIndex(page);
}

// Qt sends LanguageChange once per translator that is installed or removed, and a zoom change can come in several
// steps in a row (mouse wheel): rebuild once, after all of them.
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
    if (ev->type() == QEvent::LanguageChange) scheduleRebuild();
    QWidget::changeEvent(ev);
}

// Tamaño mínimo: lo justo para ver 2 columnas x 2 filas de tarjetas (más cabecera, fila inferior y márgenes).
void MainWindow::updateMinimumSize()
{
    m_root->ensurePolished();   // aplica la hoja de estilos para que los sizeHint usen las fuentes finales
    const int kTop = Zoom::px(24), kBottom = bottomMargin(), kSpacing = Zoom::px(14);
    // The scroll bar never widens the minimum: the cards shrink instead. But the header (title + buttons) and the other
    // screens must fit too: a longer translation would otherwise be cut off at the smallest window.
    int w = 2 * sideMargin() + 2 * DeviceCard::baseSize() + gap();
    // The restart button is hidden while the service is stopped, but it takes room in the header once it appears.
    const int restartRoom = !m_restartBtns.isEmpty() && m_restartBtns.first()->isHidden() ? btnSize() + Zoom::px(10) : 0;
    w = qMax(w, 2 * sideMargin() + m_head->minimumSize().width() + restartRoom);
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
    v->setContentsMargins(sideMargin(), Zoom::px(24), sideMargin(), bottomMargin());
    v->setSpacing(Zoom::px(14));

    // Cabecera
    auto *head = new QHBoxLayout;
    head->setSpacing(Zoom::px(10));
    auto *title = new QLabel(tr("Winter's Unified Controller"));
    title->setObjectName("title");
    head->addWidget(title, 1, Qt::AlignVCenter);
    // De izquierda a derecha: reiniciar (solo con el servicio activo), iniciar/detener, atajos, logs, opciones.
    // Reiniciar va a la izquierda para que al aparecer no mueva el resto de botones.
    addHeaderButtons(head, BtnRestart | BtnCapture | BtnShortcuts | BtnLogs | BtnSettings);

    // Botón + (agregar control): cuadrado de esquinas redondeadas, va en la fila inferior a la derecha
    m_addBtn = new SvgButton("add-controller.svg");
    m_addBtn->setShape(SvgButton::Rounded);
    m_addBtn->setRadius(Zoom::px(8));
    m_addBtn->setFixedSize(fabSize(), fabSize());
    m_addBtn->setIconSize(Zoom::px(30));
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

    auto *foot = new QLabel(tr("Changes are saved instantly. Restart the service to apply them."));
    foot->setProperty("dim", true);
    foot->setWordWrap(true);

    // Fila inferior: texto a la izquierda y el + a la derecha. Al ir en su propia fila, la barra de
    // scroll termina justo encima y nunca pasa por debajo del botón.
    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(Zoom::px(12));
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
        b->setIconSize(Zoom::px(24));
        into->addWidget(b, 0, Qt::AlignVCenter);
        list.push_back(b);
        return b;
    };

    if (which & BtnRestart) {
        // Zoom level, only while it is not 100 %: right before the restart button, so it never moves the buttons.
        if (Zoom::percent() != Zoom::kDefault) {
            auto *z = new QLabel(QStringLiteral("%1 %").arg(Zoom::percent()));
            z->setProperty("dim", true);
            z->setToolTip(tr("Zoom. Ctrl + and Ctrl − (or Ctrl + mouse wheel) change it, Ctrl 0 restores 100 %."));
            into->addWidget(z, 0, Qt::AlignVCenter);
        }
        SvgButton *b = make("restart.svg", tr("Restart service"), m_restartBtns);
        b->hide();   // visible only while the service is not stopped (updateButtons)
        connect(b, &QAbstractButton::clicked, this, &MainWindow::restartCapture);
    }
    if (which & BtnCapture) {
        SvgButton *b = make("start-capture.svg", tr("Start service"), m_captureBtns);
        connect(b, &QAbstractButton::clicked, this, &MainWindow::toggleCapture);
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
    const int kBarGap = Zoom::px(12);     // space between the cards and the scroll bar (as in the shortcuts page)
    const int kMinCard = Zoom::px(190);   // below this a column is dropped instead of shrinking further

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
    m_dropMark->setStyleSheet(Zoom::scaleCss(QString("background: transparent; border: 2px solid %1; border-radius: 8px;")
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
    // Verde solo cuando winters-unified-controller.py anunció (en sus logs) que tomó ese mando.
    const QSet<QString> captured = m_service->connectedNames();
    for (int i = 0; i < m_cards.size(); ++i)
        m_cards[i]->setConnected(captured.contains(InputProbe::normalize(m_store->device(i).name)));
}

void MainWindow::toggleCapture()
{
    switch (m_service->state()) {
    case ServiceController::Stopped: startCapture(); break;
    case ServiceController::Running: m_service->stop(); break;
    default: break;   // arrancando / deteniendo: el botón está desactivado
    }
}

// Comprueba lo que el servicio necesita: la unidad de systemd instalada y el JSON existente.
bool MainWindow::checkServiceFiles()
{
    if (!ServiceController::unitInstalled()) {
        QMessageBox::warning(this, tr("Service not installed"),
                             tr("%1 is not installed. Run install.sh again to install it.")
                                 .arg(QString::fromLatin1(ServiceController::kServiceName)));
        return false;
    }
    if (!QFile::exists(m_store->path())) {
        QMessageBox::warning(this, tr("controllers.json not found"),
                             tr("%1 does not exist yet. Add a controller first so the file is created.")
                                 .arg(m_store->path()));
        return false;
    }
    return true;
}

void MainWindow::startCapture()
{
    if (!checkServiceFiles()) return;
    if (ServiceController::externalInstanceRunning()) {
        QMessageBox::warning(this, tr("Capture already running"),
                             tr("A winters-unified-controller.py is already running outside the service. "
                                "Close it before starting the service from here."));
        return;
    }
    // Starts winters-unified-controller.service. The first time, ServiceController asks for the password once and sets
    // things up so it is never asked again (see ServiceController.h).
    m_requestedConfig = m_store->fingerprint();
    m_requestedAge.start();
    m_service->start();
}

void MainWindow::restartCapture()
{
    if (!checkServiceFiles()) return;
    m_requestedConfig = m_store->fingerprint();
    m_requestedAge.start();
    m_service->restart();
}

bool MainWindow::needsRestart() const
{
    return m_store->fingerprint() != m_appliedConfig;
}

void MainWindow::updateButtons()
{
    const QColor fg = m_theme->foreground();

    // Ajustes, atajos y logs: gris neutro
    for (const auto &list : {m_settingsBtns, m_shortcutsBtns, m_logsBtns})
        for (SvgButton *b : list) b->setNeutral(fg);

    // Servicio: gris con play si está parado, rojo con stop si está en marcha
    const auto st = m_service->state();
    for (SvgButton *b : m_captureBtns) {
        if (st == ServiceController::Stopped) {
            b->setIconResource("start-capture.svg");
            b->setNeutral(fg);
            b->setToolTip(tr("Start service"));
            b->setEnabled(!m_store->readOnly());
        } else {
            const QColor red("#e04646");
            b->setIconResource("stop-capture.svg");
            b->setColors(Qt::white, red, red.lighter(112), red.darker(115));
            b->setEnabled(st == ServiceController::Running);
            b->setToolTip(st == ServiceController::Running ? tr("Stop service")
                          : st == ServiceController::Starting ? tr("Starting…") : tr("Stopping…"));
        }
    }

    // Reiniciar: visible mientras el servicio no está parado; activo solo cuando está en marcha
    // Accent color (white or dark icon on a solid background) when the config changed since the service loaded it,
    // so it is obvious that a restart is needed to apply the changes.
    const bool pending = needsRestart();
    for (SvgButton *b : m_restartBtns) {
        b->setVisible(st != ServiceController::Stopped);
        if (pending) {
            b->setColors(Theme::onAccent(), Theme::accent(), Theme::accentHover(), Theme::accentPressed());
            b->setToolTip(tr("Restart service (changes pending)"));
        } else {
            b->setNeutral(fg);
            b->setToolTip(tr("Restart service"));
        }
        b->setEnabled(st == ServiceController::Running && !m_store->readOnly());
    }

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
    if (css != m_appliedCss) {            // al mover la opacidad solo hace falta repintar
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
    // Ctrl + mouse wheel zooms the interface, over any widget of the app. One step per wheel notch (120 units);
    // touchpads send many small deltas, which add up.
    if (ev->type() == QEvent::Wheel && obj->isWidgetType()) {
        auto *we = static_cast<QWheelEvent *>(ev);
        if (we->modifiers() & Qt::ControlModifier) {
            m_wheelAcc += we->angleDelta().y();
            const int steps = m_wheelAcc / 120;   // truncates towards 0
            if (steps != 0) {
                m_wheelAcc -= steps * 120;
                zoomBy(steps);
            }
            return true;   // never also scroll the list / change a slider or combo under the pointer
        }
        m_wheelAcc = 0;
    }
    if (m_scroll && obj == m_scroll->viewport() && ev->type() == QEvent::Resize) relayoutCards();
    return QWidget::eventFilter(obj, ev);
}

void MainWindow::showEvent(QShowEvent *ev)
{
    QWidget::showEvent(ev);
    updateMinimumSize();   // ya con estilos y fuentes aplicados, los tamaños de la cabecera son los reales
}

void MainWindow::closeEvent(QCloseEvent *ev)
{
    // El servicio es independiente de la app: cerrarla NO lo detiene.
    m_logs->close();         // la ventana de logs es independiente: sin esto la app no terminaría
    QWidget::closeEvent(ev);
}
