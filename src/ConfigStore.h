#pragma once
#include <QJsonArray>
#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

struct MapRow {
    QString src;          // código del mando físico (ej. ABS_Z)
    QString dst;          // código del mando virtual (ej. ABS_RX)
    bool invert = false;  // está en invert_axes
};

struct DeviceInfo {
    QString name;
    bool enabled = true;
    QVector<MapRow> rows;
    QJsonObject extra;    // cualquier otra clave del JSON que no gestionamos, se conserva tal cual
};

// Atajo de teclado asociado al mando virtual ("shortcuts" en controllers.json).
struct ShortcutInfo {
    QString combo;        // controles del mando virtual separados por " + ", ej. "LT + RT + START"
    QString keys;         // teclas separadas por " + ", ej. "META + W"
    bool enabled = true;
    bool hold = false;
    QJsonObject extra;    // otras claves que no gestionamos
};

// Lee y escribe controllers.json conservando todo lo que la interfaz no toca
// (shortcuts, opciones globales, etc.).
class ConfigStore : public QObject {
    Q_OBJECT
public:
    explicit ConfigStore(QObject *parent = nullptr);

    bool load(const QString &path, QString *error = nullptr);
    QString path() const { return m_path; }
    bool readOnly() const { return m_readOnly; }
    QString virtualName() const;
    int virtualVendor() const;                    // "virtual_vendor" (0x1209 by default), -1 if unreadable
    int virtualProduct() const;                   // "virtual_product" (0x0001 by default), -1 if unreadable
    double analogThreshold() const;               // "analog_threshold" (0.5 by default, as in the script)
    // Compact snapshot of everything the service reads from the file. Two equal snapshots = same behavior.
    QByteArray fingerprint() const;
    bool setVirtualName(const QString &name);     // guarda en el JSON; false si es de solo lectura
    QStringList pauseApps() const;                // "pause_apps": the service pauses while one of them runs
    bool setPauseApps(const QStringList &apps);

    int shortcutCount() const { return m_shortcuts.size(); }
    ShortcutInfo shortcut(int i) const;
    void setShortcut(int i, const ShortcutInfo &s);   // guarda sin emitir señales
    void addShortcut(const ShortcutInfo &s);          // emite shortcutsChanged
    void removeShortcut(int i);                       // emite shortcutsChanged

    int count() const { return m_devices.size(); }
    DeviceInfo device(int i) const;
    int indexOfName(const QString &name, int ignore = -1) const;  // sin distinguir mayúsculas

    void setEnabled(int i, bool on);
    void upsert(int index, const DeviceInfo &d);  // index -1 = agregar
    void remove(int i);
    void move(int from, int to);                  // changes the order of the controllers

signals:
    void changed();                    // cambió la lista (agregar/editar/eliminar)
    void shortcutsChanged();           // se agregó o eliminó un atajo
    void modified();                   // something was written to disk (any change at all)
    void saveFailed(const QString &msg);

private:
    bool save();
    QJsonObject effectiveRoot() const;
    static DeviceInfo parse(const QJsonObject &o);
    static QJsonObject serialize(const DeviceInfo &d);
    static ShortcutInfo parseShortcut(const QJsonObject &o);
    static QJsonObject serializeShortcut(const ShortcutInfo &s);

    QString m_path;
    QJsonObject m_root;
    QJsonArray m_devices;
    QJsonArray m_shortcuts;
    bool m_hasShortcutsKey = false;
    bool m_readOnly = false;
    bool m_backedUp = false;
};
