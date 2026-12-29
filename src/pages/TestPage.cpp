#include "pages/TestPage.h"
#include "core/CaptureController.h"
#include "input/AutoMap.h"
#include "input/ControllerMonitor.h"
#include "input/InputProbe.h"
#include "input/SdlProbe.h"
#include "theme/Theme.h"
#include "theme/Ui.h"
#include "widgets/GamepadView.h"
#include "widgets/Icons.h"
#include "widgets/ThemedComboBox.h"

#include <QAbstractItemView>
#include <QDir>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>
#include <QVBoxLayout>

TestPage::TestPage(ConfigStore *store, CaptureController *capture, Theme *theme, QWidget *parent)
    : QWidget(parent), m_store(store), m_capture(capture), m_monitor(new ControllerMonitor(store, this))
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin());
    v->setSpacing(Ui::px(14));

    auto *head = new QHBoxLayout;
    head->setSpacing(Ui::px(10));
    auto *back = new SvgButton("back.svg");
    back->setFixedSize(Ui::px(38), Ui::px(38));
    back->setIconSize(Ui::px(22));
    back->setTrimToContent(true);
    back->setIconOffset(QPointF(-Ui::px(1), 0));
    back->setToolTip(tr("Back"));
    auto styleBack = [back, theme] { back->setNeutral(theme->foreground()); };
    styleBack();
    connect(theme, &Theme::changed, back, styleBack);
    connect(back, &QAbstractButton::clicked, this, &TestPage::backRequested);
    auto *title = new QLabel(tr("Test controller"));
    title->setObjectName("title");
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    head->addWidget(back, 0, Qt::AlignVCenter);
    head->addSpacing(Ui::px(2));
    head->addWidget(title, 1, Qt::AlignVCenter);
    m_headerButtons = new QHBoxLayout;
    m_headerButtons->setSpacing(Ui::px(10));
    head->addLayout(m_headerButtons);
    v->addLayout(head);

    m_combo = new ThemedComboBox;
    static_cast<ThemedComboBox *>(m_combo)->setWheelEnabled(false);
    m_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_combo->setMinimumContentsLength(8);
    m_combo->setPlaceholderText(tr("No controllers detected"));
    connect(m_combo, &QComboBox::activated, this, [this] {
        m_wanted = selected();
        listen();
    });
    // Framed and titled, like the one of the New / Edit controller screen.
    m_panel = new QFrame;
    m_panel->setObjectName("panel");
    auto *pv = new QVBoxLayout(m_panel);
    pv->setContentsMargins(Ui::px(16), Ui::px(12), Ui::px(16), Ui::px(12));
    pv->setSpacing(Ui::px(10));
    m_heading = new QLabel(tr("Controller"));
    m_heading->setObjectName("h2");
    pv->addWidget(m_heading);
    pv->addWidget(m_combo);
    v->addWidget(m_panel);

    m_view = new GamepadView(m_monitor, theme);
    v->addWidget(m_view, 1);

    m_timer = new QTimer(this);   // hotplug, and the capture starting and stopping
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &TestPage::tick);
}

QString TestPage::selected() const { return m_combo->currentData().toString(); }

void TestPage::select(const QString &name)
{
    m_wanted = name;
}

void TestPage::showEvent(QShowEvent *ev)
{
    QWidget::showEvent(ev);
    // Measured here: with the style sheet applied, the fonts (and so the heights) are the real ones.
    m_panel->ensurePolished();
    m_heading->ensurePolished();
    // Same space seen above the title as below the list: a font leaves some room over its capital letters.
    const QFontMetrics fm(m_heading->font());
    QMargins margins = m_panel->layout()->contentsMargins();
    margins.setBottom(margins.top() + fm.ascent() - fm.capHeight());
    m_panel->layout()->setContentsMargins(margins);
    m_view->setExtraHeight(m_panel->sizeHint().height() - m_combo->sizeHint().height());
    refreshList(true);
    listen();
    m_timer->start();
}

void TestPage::hideEvent(QHideEvent *ev)
{
    QWidget::hideEvent(ev);
    m_timer->stop();
    m_monitor->stop();
}

void TestPage::tick()
{
    const QStringList before = m_nodes;
    refreshList(false);
    if (m_nodes != before || !m_monitor->isActive() || m_monitor->lostDevice()) listen();
}

void TestPage::refreshList(bool force)
{
    if (!force && m_combo->view()->isVisible()) return;
    const QStringList nodes = QDir("/dev/input").entryList({"event*"}, QDir::System);
    if (force || nodes != m_nodes) SdlProbe::rescan();
    m_nodes = nodes;
    // /proc lists every device, also the physical ones the running capture has hidden (SDL cannot see those).
    QStringList present;
    for (const auto &e : InputProbe::entries()) present << InputProbe::normalize(e.name);
    const QString virt = m_store->virtualName();
    QStringList names;
    if (present.contains(InputProbe::normalize(virt))) names << QString();   // empty = the virtual controller
    for (const auto &c : SdlProbe::connected(virt)) names << c.name;
    for (int i = 0; i < m_store->count(); ++i) {
        const QString n = m_store->device(i).name;
        if (present.contains(InputProbe::normalize(n)) && !names.contains(n, Qt::CaseInsensitive)) names << n;
    }
    // While the capture runs, the controllers it takes are not there to be tested: the virtual one stands for them.
    // Paused, it lets go of them; disabled ones it never takes.
    if (m_capture->state() != CaptureController::Stopped && m_capture->pausedBy().isEmpty()) {
        for (int i = 0; i < m_store->count(); ++i) {
            const DeviceInfo d = m_store->device(i);
            if (!d.enabled) continue;
            names.removeIf([&d](const QString &n) {
                return !n.isEmpty() && InputProbe::normalize(n) == InputProbe::normalize(d.name);
            });
        }
    }
    if (!force && names == m_detected) return;
    m_detected = names;
    const bool had = m_combo->currentIndex() >= 0;
    const QString before = selected();
    m_combo->clear();
    for (const QString &n : std::as_const(names)) m_combo->addItem(n.isEmpty() ? virt : n, n);
    if (!names.isEmpty()) m_combo->setCurrentIndex(qMax(0, m_combo->findData(m_wanted)));
    if (!force && (had != (m_combo->currentIndex() >= 0) || before != selected())) listen();
}

void TestPage::listen()
{
    if (m_combo->currentIndex() < 0) {   // nothing to read
        m_monitor->stop();
        update();
        return;
    }
    const QString name = selected();
    QVector<MapRow> rows;
    if (!name.isEmpty()) {
        // A physical controller is shown as it is, not as the app maps it: what each control is comes from SDL, so
        // a control left without mapping (or mapped elsewhere) still lights up. The mapping itself is what the virtual
        // controller shows.
        const AutoMap::Result found = AutoMap::forDevice(name, AutoMap::Face::Printed);
        if (found.status == AutoMap::Status::NotConnected || found.status == AutoMap::Status::NoPermission) {
            // Not readable yet (the capture may have just stopped): look again on the next tick.
            m_monitor->stop();
            SdlProbe::rescan();
            update();
            return;
        }
        for (auto it = found.rows.cbegin(); it != found.rows.cend(); ++it) {
            const QStringList pair = it->src.split('/');
            if (pair.size() == 2) {   // d-pad made of two buttons: the first one is the negative side
                rows.push_back({pair[0].trimmed(), it.key(), true});
                rows.push_back({pair[1].trimmed(), it.key(), false});
            } else {
                rows.push_back({it->src, it.key(), it->invert});
            }
        }
        // A controller SDL does not know: the saved mapping is all there is to go by.
        const int index = m_store->indexOfName(name);
        if (found.status != AutoMap::Status::Ok && index >= 0) rows = m_store->device(index).rows;
    }
    m_monitor->startInspect(name, rows);
    update();
}
