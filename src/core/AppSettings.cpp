#include "core/AppSettings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>

static void setPath(QJsonObject &o, const QStringList &parts, int i, const QJsonValue &v)
{
    const QString &k = parts.at(i);
    if (i == parts.size() - 1) {
        o[k] = v;
        return;
    }
    QJsonObject child = o.value(k).toObject();
    setPath(child, parts, i + 1, v);
    o[k] = child;
}

QString AppSettings::configDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                        + QStringLiteral("/winters-unified-controller");
    QDir().mkpath(dir);
    return dir;
}

QString AppSettings::defaultPath()
{
    return QDir(configDir()).filePath("settings.json");
}

AppSettings::AppSettings(const QString &path, QObject *parent) : QObject(parent), m_path(path)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(300);
    connect(&m_timer, &QTimer::timeout, this, &AppSettings::flush);

    QFile f(m_path);
    if (f.exists()) {
        if (f.open(QIODevice::ReadOnly)) {
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
            f.close();
            if (pe.error == QJsonParseError::NoError && doc.isObject()) {
                m_root = doc.object();
            } else {   // corrupt file: keep it as settings.json.bad and start again with defaults
                QFile::remove(m_path + ".bad");
                QFile::rename(m_path, m_path + ".bad");
                m_dirty = true;
            }
        } else {
            qWarning("Could not read %s: %s", qPrintable(m_path), qPrintable(f.errorString()));
        }
    } else {
        seedFromLegacy();   // first run: keep the theme the user had before settings.json existed
        m_dirty = true;
    }
    flush();
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &AppSettings::flush);
}

AppSettings::~AppSettings() { flush(); }

// Older versions kept the theme in QSettings (~/.config). Copy it once into the new file.
void AppSettings::seedFromLegacy()
{
    for (const char *org : {"winters-unified-controller", "unified-controller"}) {
        QSettings old(QString::fromLatin1(org),
                      QString::fromLatin1(org) == "unified-controller" ? "unified-controller-gui"
                                                                       : "winters-unified-controller-gui");
        if (!old.contains("background/color") && !old.contains("background/opacity")) continue;
        if (old.contains("background/color"))
            setPath(m_root, {"background", "color"}, 0, old.value("background/color").toString());
        if (old.contains("background/opacity"))
            setPath(m_root, {"background", "opacity"}, 0, old.value("background/opacity").toInt());
        return;
    }
}

QJsonValue AppSettings::value(const QString &key, const QJsonValue &def) const
{
    const QStringList parts = key.split('/');
    QJsonValue cur = m_root;
    for (const QString &p : parts) {
        if (!cur.isObject()) return def;
        cur = cur.toObject().value(p);
    }
    return cur.isUndefined() || cur.isNull() ? def : cur;
}

void AppSettings::setValue(const QString &key, const QJsonValue &v)
{
    if (value(key) == v) return;
    setPath(m_root, key.split('/'), 0, v);
    m_dirty = true;
    m_timer.start();
}

void AppSettings::flush()
{
    m_timer.stop();
    if (!m_dirty) return;
    m_dirty = false;

    QSaveFile f(m_path);   // atomic write
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(m_root).toJson(QJsonDocument::Indented)) < 0
        || !f.commit()) {
        if (!m_warned) qWarning("Could not write %s: %s", qPrintable(m_path), qPrintable(f.errorString()));
        m_warned = true;
    }
}
