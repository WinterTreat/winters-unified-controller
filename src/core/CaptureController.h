#pragma once
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>

// Runs the capture daemon: this same executable with --daemon, as root through pkexec.
//
//  * The capture lives as long as the app: stopping it means closing the daemon's stdin. If the app crashes the
//    pipe closes by itself, and the daemon restores the controllers and exits.
//  * Its logs come from its stdout. They also tell which controllers are captured:
//        "[+] <name> (/dev/input/eventN) -> <virtual>"  -> controller captured
//        "[-] Disconnected: /dev/input/eventN"          -> controller released
//  * The password is asked once: the first start runs "--install --daemon", which copies the executable to a
//    root-owned folder and writes a polkit rule for it. It is asked again when that copy is not this build.
class CaptureController : public QObject {
    Q_OBJECT
public:
    enum State { Stopped, Starting, Running, Stopping };
    Q_ENUM(State)

    explicit CaptureController(QObject *parent = nullptr);
    ~CaptureController() override;

    State state() const { return m_state; }
    QSet<QString> connectedNames() const;   // normalized names (InputProbe::normalize)
    QString pausedBy() const { return m_pausedBy; }   // the "pause_apps" that are open; empty if not paused

    void start(const QString &configPath);
    void stop();
    void shutdown();   // stop and wait until the controllers are restored

signals:
    void stateChanged(CaptureController::State state);
    void logLine(const QString &line);
    void connectedChanged();
    void pausedChanged();
    void commandFailed(const QString &output);   // not counting a cancelled authentication
    void authenticationCancelled();

private:
    static bool installedIsCurrent();
    void setState(State s);
    void onReadyRead();
    void onFinished(int code, QProcess::ExitStatus status);
    void handleLine(const QString &line);
    void setPausedBy(const QString &apps);

    QProcess *m_daemon;
    State m_state = Stopped;
    bool m_alive = false;          // the daemon has spoken (authentication passed)
    QByteArray m_buf;
    QStringList m_tail;            // last lines, for the error message
    QString m_pausedBy;
    QHash<QString, QString> m_paths;   // /dev/input/eventN -> normalized name
};
