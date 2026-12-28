#include "core/ServiceController.h"
#include "input/InputProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QVector>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

// Can this user read the system journal? (Heuristic: member of one of the groups that can.)
static bool canReadSystemJournal()
{
    if (geteuid() == 0) return true;
    const int n = getgroups(0, nullptr);
    QVector<gid_t> groups(qMax(n, 0));
    if (n > 0) getgroups(n, groups.data());
    for (const char *name : {"systemd-journal", "adm", "wheel"}) {
        const group *g = getgrnam(name);
        if (!g) continue;
        if (getegid() == g->gr_gid || groups.contains(g->gr_gid)) return true;
    }
    return false;
}

ServiceController::ServiceController(QObject *parent)
    : QObject(parent), m_cmd(new QProcess(this)), m_show(new QProcess(this)), m_journal(new QProcess(this))
{
    m_cmd->setProcessChannelMode(QProcess::MergedChannels);
    m_journal->setProcessChannelMode(QProcess::MergedChannels);
    m_show->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_journal, &QProcess::readyRead, this, &ServiceController::onJournalReadyRead);
    connect(m_show, &QProcess::finished, this, &ServiceController::onShowFinished);

    connect(m_cmd, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart) return;
        const QString msg = m_cmd->errorString();
        emit logLine(tr("[gui] Could not run %1: %2").arg(m_cmd->program(), msg));
        m_busy = false;
        applyState();
        emit commandFailed(tr("Could not run %1 (%2).").arg(m_cmd->program(), msg));
    });
    connect(m_cmd, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        const QString output = QString::fromUtf8(m_cmd->readAll()).trimmed();
        for (const QString &l : output.split('\n', Qt::SkipEmptyParts)) emit logLine("[gui] " + l.trimmed());
        m_busy = false;
        if ((code == 126 || code == 127) && m_cmd->program() == "pkexec")
            emit logLine(tr("[gui] Authentication cancelled."));   // the dialog was dismissed / authentication failed: not an error
        else if (code != 0)
            emit commandFailed(output.isEmpty() ? tr("The command failed (exit code %1).").arg(code) : output);
        applyState();
        refresh();
    });

    m_poll.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &ServiceController::refresh);
    m_poll.start();
    QTimer::singleShot(0, this, &ServiceController::refresh);
}

ServiceController::~ServiceController()
{
    detachJournal();   // only our log follower: the service itself keeps running
}

QSet<QString> ServiceController::connectedNames() const
{
    QSet<QString> s;
    for (const QString &n : m_paths) s.insert(n);
    return s;
}

bool ServiceController::unitInstalled()
{
    return QFile::exists(QStringLiteral("/etc/systemd/system/") + QLatin1String(kServiceName))
        || QFile::exists(QStringLiteral("/usr/lib/systemd/system/") + QLatin1String(kServiceName));
}

bool ServiceController::externalInstanceRunning()
{
    return QProcess::execute("pgrep", {"-f", "python.*winters-unified-controller\\.py"}) == 0;
}

void ServiceController::start()
{
    runChange("start");
}

void ServiceController::stop()
{
    if (m_busy || m_state != Running) return;
    emit logLine(tr("[gui] Stopping service…"));
    runServiceAction("stop", Stopping);
}

// install.sh puts the helper next to the python script: <prefix>/lib/winters-unified-controller/. The GUI is in
// <prefix>/bin, so the helper is found from there whatever the prefix is.
static QString helperDir()
{
    return QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../lib/winters-unified-controller"));
}

QString ServiceController::accessHelper()
{
    const QFileInfo f(helperDir() + QStringLiteral("/passwordless.sh"));
    return f.isFile() && f.isExecutable() && f.ownerId() == 0 ? f.absoluteFilePath() : QString();
}

bool ServiceController::accessGranted()
{
    QFile marker(helperDir() + QStringLiteral("/passwordless-user"));   // written by the helper: the user it enabled
    if (!marker.open(QIODevice::ReadOnly)) return false;
    const passwd *pw = getpwuid(getuid());
    return pw && QString::fromUtf8(marker.readAll()).trimmed() == QString::fromLocal8Bit(pw->pw_name);
}

// start / restart / stop of the unit. The first time (no polkit rule for this user yet) it goes through the helper:
// a single authentication installs the rule and performs the action. Afterwards it is plain systemctl and polkit
// lets it through without asking.
void ServiceController::runServiceAction(const QString &action, State whileBusy)
{
    const QString helper = accessHelper();
    if (!helper.isEmpty() && !accessGranted()) {
        emit logLine(tr("[gui] Setting up access to the service. Your password is asked only this once."));
        runCommand("pkexec", {helper, "enable", action}, whileBusy);
    } else {
        runCommand("systemctl", {action, kServiceName}, whileBusy);
    }
}

void ServiceController::runChange(const QString &action)
{
    if (m_busy) return;
    if (action == "start" && m_state != Stopped) return;
    if (action == "restart" && m_state != Running) return;

    // The unit is installed by install.sh (root-owned, fixed ExecStart), so the GUI only asks systemd to act on it.
    emit logLine(action == "start" ? tr("[gui] Starting service…") : tr("[gui] Restarting service…"));
    runServiceAction(action, Starting);
}

void ServiceController::runCommand(const QString &program, const QStringList &args, State whileBusy)
{
    m_busy = true;
    m_busyState = whileBusy;
    applyState();
    m_cmd->start(program, args);
}

void ServiceController::refresh()
{
    if (m_show->state() != QProcess::NotRunning) return;
    m_show->start("systemctl", {"show", kServiceName, "-p", "LoadState", "-p", "ActiveState", "-p", "InvocationID"});
}

void ServiceController::onShowFinished()
{
    QHash<QString, QString> v;
    for (const QString &l : QString::fromUtf8(m_show->readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
        const int eq = l.indexOf('=');
        if (eq > 0) v.insert(l.left(eq), l.mid(eq + 1).trimmed());
    }
    if (v.isEmpty()) return;   // systemctl unavailable: keep the last known state

    const QString active = v.value("ActiveState");
    const State prev = m_sysState;
    if (active == "active" || active == "reloading") m_sysState = Running;
    else if (active == "activating") m_sysState = Starting;
    else if (active == "deactivating") m_sysState = Stopping;
    else m_sysState = Stopped;   // inactive, failed, or unit not installed yet

    const QString inv = v.value("InvocationID");
    if (m_sysState != Stopped && !inv.isEmpty() && inv != m_invocation) {
        attachJournal(inv);
    } else if (m_sysState == Stopped && prev != Stopped) {
        setPausedBy({});
        if (!m_paths.isEmpty()) {
            m_paths.clear();
            emit connectedChanged();
        }
        if (!m_busy) emit logLine(tr("[gui] Service is not running."));
        // Give journalctl a moment to print the last lines of the stopped invocation.
        QTimer::singleShot(800, this, [this] { if (m_sysState == Stopped) detachJournal(); });
    }
    applyState();
}

void ServiceController::applyState()
{
    const State s = m_busy ? m_busyState : m_sysState;
    if (s == m_state) return;
    m_state = s;
    emit stateChanged(s);
}

void ServiceController::attachJournal(const QString &invocation)
{
    detachJournal();
    m_invocation = invocation;
    setPausedBy({});   // the replayed log says it again if it still is
    if (!m_paths.isEmpty()) {
        m_paths.clear();
        emit connectedChanged();
    }
    if (!m_warnedJournal && !canReadSystemJournal()) {
        m_warnedJournal = true;
        emit logLine(tr("[gui] Your user may not be allowed to read the system journal, so logs and green icons "
                        "might not show up. Add it to the 'systemd-journal' group and log in again."));
    }
    // Only the current run of the service; replays what it already printed (the app may open after it started).
    m_journal->start("journalctl", {"-f", "-n", "all", "-o", "cat", "--no-pager",
                                    "_SYSTEMD_INVOCATION_ID=" + invocation});
}

void ServiceController::detachJournal()
{
    m_invocation.clear();
    m_buf.clear();
    if (m_journal->state() == QProcess::NotRunning) return;
    m_journal->disconnect(this);   // discard anything still in flight from the old follower
    m_journal->kill();
    m_journal->waitForFinished(1000);
    connect(m_journal, &QProcess::readyRead, this, &ServiceController::onJournalReadyRead);
}

void ServiceController::onJournalReadyRead()
{
    m_buf += m_journal->readAll();
    int nl;
    while ((nl = m_buf.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_buf.left(nl)).remove('\r');
        m_buf.remove(0, nl + 1);
        handleLine(line);
    }
}

void ServiceController::setPausedBy(const QString &apps)
{
    if (apps == m_pausedBy) return;
    m_pausedBy = apps;
    emit pausedChanged();
}

void ServiceController::handleLine(const QString &line)
{
    if (line.isEmpty()) return;
    emit logLine(line);

    static const QRegularExpression captured(R"(^\[\+\] (.*) \((\S+)\) -> )");
    static const QRegularExpression released(R"(^\[-\] Disconnected: (\S+))");

    static const QRegularExpression paused(R"(^\[\*\] Paused: (.*) is running\.$)");

    // The virtual controller is only created while not paused. This also covers an installed script older than
    // "[*] Resumed.".
    static const QRegularExpression created(R"(^\[\*\] '.*' created \()");

    if (const auto p = paused.match(line); p.hasMatch()) {
        setPausedBy(p.captured(1));
    } else if (line == QLatin1String("[*] Resumed.") || created.match(line).hasMatch()) {
        setPausedBy({});
    } else if (const auto m = captured.match(line); m.hasMatch()) {
        m_paths.insert(m.captured(2), InputProbe::normalize(m.captured(1)));
        emit connectedChanged();
    } else if (const auto m2 = released.match(line); m2.hasMatch()) {
        if (m_paths.remove(m2.captured(1))) emit connectedChanged();
    }
}
