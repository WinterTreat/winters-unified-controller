#include "theme/Ui.h"

#include <QApplication>
#include <QFont>
#include <QRegularExpression>

QString Ui::scaleCss(const QString &css)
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

void Ui::scaleAppFont()
{
    QFont f = QApplication::font();
    if (f.pointSizeF() > 0) f.setPointSizeF(f.pointSizeF() * kScale);
    else if (f.pixelSize() > 0) f.setPixelSize(px(f.pixelSize()));
    QApplication::setFont(f);
}
