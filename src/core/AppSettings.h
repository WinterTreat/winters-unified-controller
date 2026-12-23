#pragma once
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QTimer>

// App preferences (background color / opacity, ...) stored in settings.json inside configDir().
// If the file does not exist it is created automatically; keys the app does not know are preserved.
// Keys are paths separated by "/", e.g. "background/color" -> {"background": {"color": ...}}.
class AppSettings : public QObject {
    Q_OBJECT
public:
    explicit AppSettings(const QString &path, QObject *parent = nullptr);
    ~AppSettings() override;

    // ~/.config/winters-unified-controller (created if missing): controllers.json, settings.json, gamepad-custom.svg
    static QString configDir();
    static QString defaultPath();   // configDir()/settings.json
    QString path() const { return m_path; }

    QJsonValue value(const QString &key, const QJsonValue &def = QJsonValue()) const;
    void setValue(const QString &key, const QJsonValue &v);   // written to disk shortly after (debounced)
    void flush();                                              // write now if there are pending changes

private:
    void seedFromLegacy();

    QString m_path;
    QJsonObject m_root;
    QTimer m_timer;
    bool m_dirty = false;
    bool m_warned = false;
};
