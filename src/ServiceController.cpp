#include "ServiceController.h"
#include "InputProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QVector>

#include <grp.h>
#include <unistd.h>

static const QString kUnitDir = QStringLiteral("/etc/systemd/system");

// ExecStart quoting: "..." with \ and " escaped, and % / $ doubled (systemd expands them).
static QString systemdQuote(QString s)
{
    s.replace('\\', "\\\\");
    s.replace('"', "\\\"");
    s.replace('%', "%%");
    s.replace('$', "$$");
    return '"' + s + '"';
}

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
        if (code == 126 && m_cmd->program() == "pkexec")
            emit logLine(tr("[gui] Authentication cancelled."));   // the user dismissed the dialog: not an error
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

QString ServiceController::findScript()
{
    // Mandatory: the .py lives in the same folder as the executable.
    const QString p = QDir(QCoreApplication::applicationDirPath()).filePath("winters-unified-controller.py");
    return QFile::exists(p) ? QDir::cleanPath(p) : QString();
}

bool ServiceController::externalInstanceRunning()
{
    return QProcess::execute("pgrep", {"-f", "python.*winters-unified-controller\\.py"}) == 0;
}

QString ServiceController::unitPath()
{
    return kUnitDir + '/' + kServiceName;
}

QString ServiceController::unitContent(const QString &script, const QString &config)
{
    const QString python = QFile::exists("/usr/bin/python") ? "/usr/bin/python" : "/usr/bin/python3";
    return QString("[Unit]\n"
                   "Description=Winter's Unified Controller Autostart\n"
                   "After=graphical.target\n"
                   "\n"
                   "[Service]\n"
                   "ExecStart=%1 %2 %3\n"
                   "Restart=on-failure\n"
                   "RestartSec=5\n"
                   "\n"
                   "[Install]\n"
                   "WantedBy=graphical.target\n")
        .arg(python, systemdQuote(script), systemdQuote(config));
}

void ServiceController::start(const QString &script, const QString &config)
{
    runChange("start", script, config);
}

void ServiceController::restart(const QString &script, const QString &config)
{
    runChange("restart", script, config);
}

void ServiceController::stop()
{
    if (m_busy || m_state != Running) return;
    emit logLine(tr("[gui] Stopping service…"));
    runCommand("systemctl", {"stop", kServiceName}, Stopping);
}

void ServiceController::runChange(const QString &action, const QString &script, const QString &config)
{
    if (m_busy) return;
    if (action == "start" && m_state != Stopped) return;
    if (action == "restart" && m_state != Running) return;

    const QString wanted = unitContent(script, config);
    QFile f(unitPath());
    const bool upToDate = f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()) == wanted;

    if (upToDate) {
        emit logLine(action == "start" ? tr("[gui] Starting service…") : tr("[gui] Restarting service…"));
        runCommand("systemctl", {action, kServiceName}, Starting);
        return;
    }

    // Missing or outdated unit: write it, reload, enable and (re)start it, all in ONE authentication.
    // The unit content travels as an argument ($1), so there are no temporary files involved.
    emit logLine(tr("[gui] Installing %1 and starting it…").arg(QString::fromLatin1(kServiceName)));
    const QString sh = "printf '%s' \"$1\" > \"$2\" && chmod 644 \"$2\" && systemctl daemon-reload "
                       "&& systemctl enable \"$3\" && systemctl restart \"$3\"";
    runCommand("pkexec", {"sh", "-c", sh, "sh", wanted, unitPath(), kServiceName}, Starting);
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
        emit invocationStarted();
    } else if (m_sysState == Stopped && prev != Stopped) {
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

void ServiceController::handleLine(const QString &line)
{
    if (line.isEmpty()) return;
    emit logLine(line);

    static const QRegularExpression captured(R"(^\[\+\] (.*) \((\S+)\) -> )");
    static const QRegularExpression released(R"(^\[-\] Disconnected: (\S+))");

    if (const auto m = captured.match(line); m.hasMatch()) {
        m_paths.insert(m.captured(2), InputProbe::normalize(m.captured(1)));
        emit connectedChanged();
    } else if (const auto m2 = released.match(line); m2.hasMatch()) {
        if (m_paths.remove(m2.captured(1))) emit connectedChanged();
    }
}
