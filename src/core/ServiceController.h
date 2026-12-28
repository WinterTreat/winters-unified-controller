#pragma once
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QTimer>

// Controls the systemd service winters-unified-controller.service, which runs
// winters-unified-controller.py as root.
//
//  * The unit file is created (or rewritten if its content is outdated, e.g. the folder was moved)
//    on demand, in a single pkexec call that also does daemon-reload + enable + restart.
//  * Start / restart / stop of an already installed unit go through plain `systemctl`, which asks
//    polkit by itself (and polkit remembers the authentication for a few minutes).
//  * The state is polled with `systemctl show`, so it also follows changes made outside the app
//    (autostart at boot, crashes, `systemctl stop` from a terminal...).
//  * Logs come from `journalctl -f` limited to the current service invocation. They also tell which
//    controllers are captured:
//        "[+] <name> (/dev/input/eventN) -> <virtual>"  -> controller captured
//        "[-] Disconnected: /dev/input/eventN"          -> controller released
//
// * No more passwords after the first time: start / restart / stop normally ask polkit for the administrator's
//   password. The first time the user does any of them, the app runs a small root-owned helper through pkexec
//   (one password prompt) that installs a polkit rule (/etc/polkit-1/rules.d/49-winters-unified-controller.rules)
//   letting the current user manage this one unit without authenticating, and then performs the action itself.
//   From then on the app calls plain `systemctl` and polkit does not ask. The helper also leaves a marker file next
//   to itself, because /etc/polkit-1/rules.d is not readable by normal users and the app could not tell otherwise.
//   If the helper is not installed (old install), the app falls back to plain `systemctl`, which asks every time.
//
// The service is independent from the app: closing the app does NOT stop it.
class ServiceController : public QObject {
    Q_OBJECT
public:
    enum State { Stopped, Starting, Running, Stopping };
    Q_ENUM(State)

    static constexpr const char *kServiceName = "winters-unified-controller.service";

    explicit ServiceController(QObject *parent = nullptr);
    ~ServiceController() override;

    State state() const { return m_state; }
    QSet<QString> connectedNames() const;   // normalized names (InputProbe::normalize)
    QString pausedBy() const { return m_pausedBy; }   // the "pause_apps" that are open; empty if not paused

    // Is winters-unified-controller.service installed? (install.sh puts it in /etc/systemd/system)
    static bool unitInstalled();
    // Is a winters-unified-controller.py running outside the service?
    static bool externalInstanceRunning();

    void start();     // systemctl start   (authentication is up to polkit)
    void stop();

    // ---- Passwordless access (polkit rule for this user and this unit only), set up on first use
    static QString accessHelper();      // full path of the helper script, empty if it is not installed
    static bool accessGranted();        // is the rule already in place for the current user?

signals:
    void stateChanged(ServiceController::State state);
    void logLine(const QString &line);
    void connectedChanged();
    void pausedChanged();
    void commandFailed(const QString &output);   // systemctl / pkexec failed (not counting a cancelled authentication)

private:
    void runChange(const QString &action);
    void runServiceAction(const QString &action, State whileBusy);
    void runCommand(const QString &program, const QStringList &args, State whileBusy);
    void refresh();
    void onShowFinished();
    void applyState();
    void attachJournal(const QString &invocation);
    void detachJournal();
    void onJournalReadyRead();
    void handleLine(const QString &line);
    void setPausedBy(const QString &apps);

    QProcess *m_cmd;       // systemctl start|stop|restart, or pkexec <helper> enable <action> the first time
    QProcess *m_show;      // systemctl show
    QProcess *m_journal;   // journalctl -f
    QTimer m_poll;
    State m_state = Stopped;      // what the UI sees
    State m_sysState = Stopped;   // what systemd says
    State m_busyState = Stopped;
    bool m_busy = false;
    bool m_warnedJournal = false;
    QString m_invocation;
    QByteArray m_buf;
    QString m_pausedBy;
    QHash<QString, QString> m_paths;   // /dev/input/eventN -> normalized name
};
