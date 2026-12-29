#pragma once
#include <QLocalServer>
#include <QLockFile>
#include <QObject>

// One instance per session: a second launch asks the first one to show its window, and leaves.
class SingleInstance : public QObject {
    Q_OBJECT
public:
    explicit SingleInstance(QObject *parent = nullptr);
    bool claim();   // false: another instance is running (it has been asked to show itself)

signals:
    void activated();

private:
    QString m_socket;
    QLockFile m_lock;
    QLocalServer m_server;
};
