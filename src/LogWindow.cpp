#include "LogWindow.h"
#include "ScrollBar.h"
#include "Theme.h"
#include "Zoom.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QVBoxLayout>

// Sin padre a propósito: una ventana "hija" se marca como diálogo (transient-for) y los gestores de
// tiling como Krohnkite la dejan flotando. Como ventana independiente se acomoda igual que la principal.
LogWindow::LogWindow(Theme *theme) : QWidget(nullptr, Qt::Window), m_theme(theme)
{
    setObjectName("Root");
    resize(Zoom::px(760), Zoom::px(460));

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
    m_view->setLineWrapMode(QPlainTextEdit::NoWrap);
    v->addWidget(m_view, 1);

    connect(m_clear, &QPushButton::clicked, m_view, &QPlainTextEdit::clear);
    connect(m_theme, &Theme::changed, this, &LogWindow::applyTheme);
    if (Zoom *z = Zoom::instance()) connect(z, &Zoom::changed, this, &LogWindow::applyZoom);
    retranslate();
    applyZoom();   // sizes, margins and font at the current zoom (it also applies the theme)
}

// This window is not rebuilt when the zoom changes (it holds the log text): its few sizes are set again.
void LogWindow::applyZoom()
{
    setMinimumSize(Zoom::px(380), Zoom::px(220));
    auto *v = static_cast<QVBoxLayout *>(layout());
    v->setContentsMargins(Zoom::px(16), Zoom::px(14), Zoom::px(16), Zoom::px(16));
    v->setSpacing(Zoom::px(10));
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (mono.pointSizeF() > 0) mono.setPointSizeF(qMax(1.0, mono.pointSizeF() * Zoom::factor()));
    else if (mono.pixelSize() > 0) mono.setPixelSize(qMax(1, qRound(mono.pixelSize() * Zoom::factor())));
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
    color: %1; background: rgba(%2,%3,%4,18); border: 1px solid rgba(%2,%3,%4,30);
    border-radius: 6px; padding: 6px; selection-background-color: %5; selection-color: %6;
})").arg(fg.name()).arg(fg.red()).arg(fg.green()).arg(fg.blue()).arg(Theme::accent().name()).arg(Theme::onAccent().name());

    // Under the scroll bar sits the text area: opaque window color + the 18/255 tint of its background rule.
    const QColor base = m_theme->color();
    const double a = 18.0 / 255.0;
    setProperty(ScrollBar::kBackdropProperty,
                QColor(qRound(base.red() * (1 - a) + fg.red() * a), qRound(base.green() * (1 - a) + fg.green() * a),
                       qRound(base.blue() * (1 - a) + fg.blue() * a)));

    const QString css = m_theme->styleSheet() + Zoom::scaleCss(extra);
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
