#include "core/ConfigStore.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

static QJsonObject defaultRoot()
{
    QJsonObject r;
    r["virtual_name"] = "Winter's Unified Controller";
    r["virtual_vendor"] = "0x1209";
    r["virtual_product"] = "0x0001";
    r["scan_interval"] = 1.0;
    r["grab_physical"] = true;
    r["hide_physical"] = true;
    r["analog_threshold"] = 0.5;
    r["tap_ms"] = 30;
    r["shortcuts"] = QJsonArray();
    return r;
}

ConfigStore::ConfigStore(QObject *parent) : QObject(parent) {}

bool ConfigStore::load(const QString &path, QString *error)
{
    m_path = path;
    m_readOnly = false;
    m_backedUp = false;
    m_devices = QJsonArray();
    m_shortcuts = QJsonArray();
    m_hasShortcutsKey = false;

    QFile f(path);
    if (!f.exists()) {                 // primera vez: se creará al guardar
        m_root = defaultRoot();
        m_hasShortcutsKey = true;
        return true;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        m_readOnly = true;
        m_root = defaultRoot();
        if (error) *error = f.errorString();
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        m_readOnly = true;
        m_root = defaultRoot();
        if (error) *error = pe.error != QJsonParseError::NoError ? pe.errorString() : "not a JSON object";
        return false;
    }
    m_root = doc.object();
    m_devices = m_root.value("devices").toArray();
    m_hasShortcutsKey = m_root.contains("shortcuts");
    m_shortcuts = m_root.value("shortcuts").toArray();
    return true;
}

QString ConfigStore::virtualName() const
{
    return m_root.value("virtual_name").toString("Winter's Unified Controller");
}

// The script accepts "0x1209" (string, any base) or a plain number.
static int idFrom(const QJsonValue &v, int fallback)
{
    if (v.isDouble()) return v.toInt(fallback);
    if (v.isString()) {
        bool ok = false;
        const int n = v.toString().trimmed().toInt(&ok, 0);
        return ok ? n : -1;
    }
    return fallback;
}

int ConfigStore::virtualVendor() const { return idFrom(m_root.value("virtual_vendor"), 0x1209); }
int ConfigStore::virtualProduct() const { return idFrom(m_root.value("virtual_product"), 0x0001); }

double ConfigStore::analogThreshold() const
{
    const double t = m_root.value("analog_threshold").toDouble(0.5);
    return t > 0.0 && t <= 1.0 ? t : 0.5;
}

QJsonObject ConfigStore::effectiveRoot() const
{
    QJsonObject root = m_root;
    root["devices"] = m_devices;
    if (m_hasShortcutsKey || !m_shortcuts.isEmpty()) root["shortcuts"] = m_shortcuts;
    return root;
}

QByteArray ConfigStore::fingerprint() const
{
    // The script looks the controllers up by name, so their order changes nothing: compare them sorted.
    QJsonObject root = effectiveRoot();
    QVector<QJsonObject> devices;
    for (const QJsonValue &v : std::as_const(m_devices)) devices << v.toObject();
    std::stable_sort(devices.begin(), devices.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value("name").toString().toCaseFolded() < b.value("name").toString().toCaseFolded();
    });
    QJsonArray sorted;
    for (const QJsonObject &d : std::as_const(devices)) sorted.append(d);
    root["devices"] = sorted;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool ConfigStore::setVirtualName(const QString &name)
{
    if (m_readOnly) return false;
    if (virtualName() == name) return true;   // also when the key is absent and the name is the default: nothing changes
    m_root["virtual_name"] = name;
    return save();
}

QStringList ConfigStore::pauseApps() const
{
    QStringList apps;
    for (const QJsonValue &v : m_root.value("pause_apps").toArray()) apps << v.toString();
    return apps;
}

bool ConfigStore::setPauseApps(const QStringList &apps)
{
    if (m_readOnly) return false;
    if (apps == pauseApps()) return true;
    if (apps.isEmpty()) m_root.remove("pause_apps");
    else m_root["pause_apps"] = QJsonArray::fromStringList(apps);
    return save();
}

ShortcutInfo ConfigStore::parseShortcut(const QJsonObject &o)
{
    ShortcutInfo s;
    s.combo = o.value("combo").toString();
    s.keys = o.value("keys").toString();
    s.enabled = o.value("enabled").toBool(true);
    s.hold = o.value("hold").toBool(false);
    s.extra = o;
    for (const char *k : {"combo", "keys", "enabled", "hold"}) s.extra.remove(k);
    return s;
}

QJsonObject ConfigStore::serializeShortcut(const ShortcutInfo &s)
{
    QJsonObject o = s.extra;
    o["combo"] = s.combo;
    o["keys"] = s.keys;
    if (!s.enabled) o["enabled"] = false;     // the script defaults to enabled / no hold
    if (s.hold) o["hold"] = true;
    return o;
}

ShortcutInfo ConfigStore::shortcut(int i) const { return parseShortcut(m_shortcuts.at(i).toObject()); }

void ConfigStore::setShortcut(int i, const ShortcutInfo &s)
{
    if (m_readOnly || i < 0 || i >= m_shortcuts.size()) return;
    m_shortcuts[i] = serializeShortcut(s);
    save();
}

void ConfigStore::addShortcut(const ShortcutInfo &s)
{
    if (m_readOnly) return;
    m_shortcuts.append(serializeShortcut(s));
    save();
    emit shortcutsChanged();
}

void ConfigStore::removeShortcut(int i)
{
    if (m_readOnly || i < 0 || i >= m_shortcuts.size()) return;
    m_shortcuts.removeAt(i);
    save();
    emit shortcutsChanged();
}

DeviceInfo ConfigStore::parse(const QJsonObject &o)
{
    DeviceInfo d;
    d.name = o.value("name").toString();
    d.enabled = o.value("enabled").toBool(true);

    QSet<QString> inv;
    for (const QJsonValue &v : o.value("invert_axes").toArray()) inv.insert(v.toString());

    const QJsonObject m = o.value("mapping").toObject();
    for (auto it = m.begin(); it != m.end(); ++it)
        d.rows.push_back({it.key(), it.value().toString(), inv.contains(it.key())});

    d.extra = o;
    for (const char *k : {"name", "enabled", "mapping", "invert_axes"}) d.extra.remove(k);
    return d;
}

QJsonObject ConfigStore::serialize(const DeviceInfo &d)
{
    QJsonObject o = d.extra;
    o["name"] = d.name;
    o["enabled"] = d.enabled;
    QJsonObject map;
    QJsonArray inv;
    for (const MapRow &r : d.rows) {
        map[r.src] = r.dst;
        if (r.invert) inv.append(r.src);
    }
    o["mapping"] = map;
    o["invert_axes"] = inv;
    return o;
}

DeviceInfo ConfigStore::device(int i) const { return parse(m_devices.at(i).toObject()); }

int ConfigStore::indexOfName(const QString &name, int ignore) const
{
    for (int i = 0; i < m_devices.size(); ++i) {
        if (i == ignore) continue;
        if (m_devices.at(i).toObject().value("name").toString().compare(name, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

void ConfigStore::setEnabled(int i, bool on)
{
    if (m_readOnly || i < 0 || i >= m_devices.size()) return;
    QJsonObject o = m_devices.at(i).toObject();
    o["enabled"] = on;
    m_devices[i] = o;
    save();
}

void ConfigStore::upsert(int index, const DeviceInfo &d)
{
    if (m_readOnly) return;
    const QJsonObject o = serialize(d);
    if (index >= 0 && index < m_devices.size()) m_devices[index] = o;
    else m_devices.append(o);
    save();
    emit changed();
}

void ConfigStore::remove(int i)
{
    if (m_readOnly || i < 0 || i >= m_devices.size()) return;
    m_devices.removeAt(i);
    save();
    emit changed();
}

bool ConfigStore::save()
{
    if (m_readOnly) return false;
    if (!m_backedUp && QFile::exists(m_path)) {          // copia de seguridad, una vez por sesión
        QFile::remove(m_path + ".bak");
        QFile::copy(m_path, m_path + ".bak");
        m_backedUp = true;
    }
    const QJsonObject root = effectiveRoot();

    QSaveFile f(m_path);                                 // escritura atómica
    if (!f.open(QIODevice::WriteOnly)) {
        emit saveFailed(tr("Could not write %1: %2").arg(m_path, f.errorString()));
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        emit saveFailed(tr("Could not save %1: %2").arg(m_path, f.errorString()));
        return false;
    }
    emit modified();
    return true;
}

void ConfigStore::move(int from, int to)
{
    if (m_readOnly || from == to || from < 0 || to < 0 || from >= m_devices.size() || to >= m_devices.size()) return;
    const QJsonValue d = m_devices.takeAt(from);
    m_devices.insert(to, d);
    save();
    emit changed();
}
