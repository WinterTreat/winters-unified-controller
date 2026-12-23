#pragma once
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// Lee /proc/bus/input/devices (legible por cualquier usuario: no hace falta root ni evtest).
namespace InputProbe {

struct Entry {
    QString name;
    QString handlers;     // ej. "sysrq kbd event5 js0"
    bool hasAbs = false;  // expone ejes (B: ABS= distinto de 0)
    bool hasJs = false;
};

inline const char *kDefaultPath = "/proc/bus/input/devices";

QList<Entry> entries(const QString &path = kDefaultPath);

QString normalize(const QString &name);

}  // namespace InputProbe
