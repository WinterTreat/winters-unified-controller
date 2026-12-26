#include "input/InputProbe.h"

#include <QFile>
#include <QRegularExpression>
#include <QTextStream>

QString InputProbe::normalize(const QString &name)
{
    return name.simplified().toCaseFolded();
}

QList<InputProbe::Entry> InputProbe::entries(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};

    QList<Entry> out;
    Entry cur;
    bool open = false;
    const QRegularExpression jsRe("\\bjs\\d+\\b");

    auto flush = [&] {
        if (open && !cur.name.isEmpty()) out.push_back(cur);
        cur = Entry();
        open = false;
    };

    // /proc files report a size of 0, so reading the QFile line by line with atEnd() would see them as empty.
    const QByteArray data = f.readAll();
    QTextStream in(data);
    while (!in.atEnd()) {
        const QString line = in.readLine();
        if (line.isEmpty()) { flush(); continue; }
        open = true;
        if (line.startsWith("N: Name=")) {
            QString n = line.mid(8).trimmed();
            if (n.startsWith('"')) n.remove(0, 1);
            if (n.endsWith('"')) n.chop(1);
            cur.name = n;
        } else if (line.startsWith("H: Handlers=")) {
            cur.handlers = line.mid(12).trimmed();
            cur.hasJs = jsRe.match(cur.handlers).hasMatch();
        } else if (line.startsWith("B: ABS=")) {
            const QString mask = line.mid(7).trimmed();
            cur.hasAbs = mask.contains(QRegularExpression("[1-9a-fA-F]"));
        }
    }
    flush();
    return out;
}
