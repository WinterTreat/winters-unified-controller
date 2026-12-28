#include "dialogs/LogWindow.h"
#include "widgets/ScrollBar.h"
#include "theme/Theme.h"
#include "theme/Ui.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

// Sin padre a propósito: una ventana "hija" se marca como diálogo (transient-for) y los gestores de
// tiling como Krohnkite la dejan flotando. Como ventana independiente se acomoda igual que la principal.
LogWindow::LogWindow(Theme *theme) : QWidget(nullptr, Qt::Window), m_theme(theme)
{
    setObjectName("Root");
    resize(Ui::px(760), Ui::px(460));

    auto *v = new QVBoxLayout(this);

    auto *head = new QHBoxLayout;
    m_title = new QLabel;
    m_title->setObjectName("h2");
    m_clear = new QPushButton;
    m_clear->setProperty("small", true);
    head->addWidget(m_title, 1);
    head->addWidget(m_clear);
    v->addLayout(head);

    m_view = new QPlainTextEdit;
    m_view->setVerticalScrollBar(new ScrollBar(Qt::Vertical, m_view));
    m_view->setReadOnly(true);
    m_view->setMaximumBlockCount(5000);
    m_view->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    v->addWidget(m_view, 1);
    m_view->installEventFilter(this);

    connect(m_clear, &QPushButton::clicked, m_view, &QPlainTextEdit::clear);
    connect(m_theme, &Theme::changed, this, &LogWindow::applyTheme);
    retranslate();
    applyMetrics();   // sizes, margins and font (it also applies the theme)
}

void LogWindow::applyMetrics()
{
    setMinimumSize(Ui::px(380), Ui::px(220));
    auto *v = static_cast<QVBoxLayout *>(layout());
    v->setContentsMargins(Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin(), Ui::pageMargin());
    v->setSpacing(Ui::px(10));
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (mono.pointSizeF() > 0) mono.setPointSizeF(qMax(1.0, mono.pointSizeF() * Ui::kScale));
    else if (mono.pixelSize() > 0) mono.setPixelSize(qMax(1, qRound(mono.pixelSize() * Ui::kScale)));
    m_view->setFont(mono);
    applyTheme();
}

// Unlike the screens of the main window this one is not rebuilt (it holds the log text): its few labels are set again.
void LogWindow::retranslate()
{
    setWindowTitle(tr("Logs"));
    m_title->setText(tr("Logs"));
    m_clear->setText(tr("Clear"));
}

void LogWindow::changeEvent(QEvent *ev)
{
    if (ev->type() == QEvent::LanguageChange) retranslate();
    QWidget::changeEvent(ev);
}

// A new width wraps the lines again: whoever was following the end of the log stays there. A filter, to look before
// the text area handles its new size.
bool LogWindow::eventFilter(QObject *obj, QEvent *ev)
{
    QScrollBar *sb = m_view->verticalScrollBar();
    if (obj == m_view && ev->type() == QEvent::Resize && sb->value() >= sb->maximum() - 2)
        QTimer::singleShot(0, sb, [sb] { sb->setValue(sb->maximum()); });
    return QWidget::eventFilter(obj, ev);
}

void LogWindow::appendLine(const QString &line)
{
    QScrollBar *sb = m_view->verticalScrollBar();
    const bool atBottom = sb->value() >= sb->maximum() - 2;
    m_view->appendPlainText(line);
    if (atBottom) sb->setValue(sb->maximum());
}

void LogWindow::applyTheme()
{
    const QColor fg = m_theme->foreground();
    const QString extra = QString(R"(
#Root QPlainTextEdit {
    color: %1; background: rgba(%2,%3,%4,22); border: none;
    border-radius: 6px; padding: 6px; selection-background-color: %5; selection-color: %6;
})").arg(fg.name()).arg(fg.red()).arg(fg.green()).arg(fg.blue()).arg(Theme::accent().name()).arg(Theme::onAccent().name());

    // Under the scroll bar sits the text area: opaque window color + the 22/255 tint of its background rule.
    const QColor base = m_theme->color();
    const double a = 22.0 / 255.0;
    setProperty(ScrollBar::kBackdropProperty,
                QColor(qRound(base.red() * (1 - a) + fg.red() * a), qRound(base.green() * (1 - a) + fg.green() * a),
                       qRound(base.blue() * (1 - a) + fg.blue() * a)));

    const QString css = m_theme->styleSheet() + Ui::scaleCss(extra);
    if (css != m_appliedCss) {
        m_appliedCss = css;
        setStyleSheet(css);
    }
    update();
}

void LogWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), m_theme->color());   // fondo opaco: los logs se leen mejor
}
