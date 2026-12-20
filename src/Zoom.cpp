#include "Zoom.h"
#include "AppSettings.h"

#include <QApplication>
#include <QRegularExpression>

int Zoom::s_percent = Zoom::kDefault;
Zoom *Zoom::s_instance = nullptr;

static int snapped(int percent)
{
    const int stepped = qRound(percent / double(Zoom::kStep)) * Zoom::kStep;
    return qBound(Zoom::kMin, stepped, Zoom::kMax);
}

Zoom::Zoom(AppSettings *settings, QObject *parent)
    : QObject(parent), m_settings(settings), m_baseFont(QApplication::font())
{
    s_instance = this;
    const QJsonValue level = m_settings->value("zoom/level");
    const QJsonValue legacy = m_settings->value("zoom/percent");
    if (!level.isUndefined()) {
        s_percent = snapped(level.toInt(kDefault));
    } else if (!legacy.isUndefined()) {
        // Older versions saved the real scale (where today's 100 % is 120 %): convert it to the shown percentage.
        s_percent = snapped(qRound(legacy.toInt(100) / kBase));
    }
    applyFont();   // the application font follows the zoom even at 100 % (that level is not the original size)
}

Zoom::~Zoom()
{
    if (s_instance == this) s_instance = nullptr;
}

void Zoom::setPercent(int percent)
{
    percent = snapped(percent);
    if (percent == s_percent) return;
    s_percent = percent;
    m_settings->setValue("zoom/level", percent);
    applyFont();
    emit changed();
}

void Zoom::stepBy(int steps) { setPercent(s_percent + steps * kStep); }

// Text that does not get its size from the style sheet (dialogs, tooltips, the logs) follows the application font.
void Zoom::applyFont()
{
    QFont f = m_baseFont;
    if (m_baseFont.pointSizeF() > 0) f.setPointSizeF(qMax(1.0, m_baseFont.pointSizeF() * factor()));
    else if (m_baseFont.pixelSize() > 0) f.setPixelSize(qMax(1, qRound(m_baseFont.pixelSize() * factor())));
    QApplication::setFont(f);
}

QString Zoom::scaleCss(const QString &css)
{
    // "13px", "-6px", "0.5px"; not part of a longer word or number ("#14px" or "a1px" are not lengths).
    static const QRegularExpression re(QStringLiteral("(?<![\\w.#])(-?\\d+(?:\\.\\d+)?)px"));
    QString out;
    out.reserve(css.size() + 16);
    int last = 0;
    auto it = re.globalMatch(css);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += css.mid(last, m.capturedStart() - last);
        out += QString::number(px(qRound(m.captured(1).toDouble()))) + QStringLiteral("px");
        last = m.capturedEnd();
    }
    out += css.mid(last);
    return out;
}
