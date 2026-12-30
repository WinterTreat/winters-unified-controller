#include "core/CaptureController.h"
#include "daemon/Paths.h"
#include "input/InputProbe.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <pwd.h>
#include <unistd.h>

CaptureController::CaptureController(QObject *parent) : QObject(parent), m_daemon(new QProcess(this))
{
    m_daemon->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_daemon, &QProcess::readyRead, this, &CaptureController::onReadyRead);
    connect(m_daemon, &QProcess::finished, this, &CaptureController::onFinished);
    connect(m_daemon, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart) return;
        const QString msg = tr("Could not run %1 (%2).").arg(m_daemon->program(), m_daemon->errorString());
        emit logLine("[gui] " + msg);
        setState(Stopped);
        emit commandFailed(msg);
    });
}

CaptureController::~CaptureController()
{
    m_daemon->disconnect(this);
    shutdown();
}

QSet<QString> CaptureController::connectedNames() const
{
    QSet<QString> s;
    for (const QString &n : m_paths) s.insert(n);
    return s;
}

static QByteArray digest(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&f) ? hash.result() : QByteArray();
}

// Is the root copy this very build, with the polkit rule set up for this user?
bool CaptureController::installedIsCurrent()
{
    if (QFileInfo(QLatin1String(paths::kInstalled)).ownerId() != 0) return false;
    QFile marker(QLatin1String(paths::kMarker));
    if (!marker.open(QIODevice::ReadOnly)) return false;
    const passwd *pw = getpwuid(getuid());
    if (!pw || QString::fromUtf8(marker.readAll()).trimmed() != QString::fromLocal8Bit(pw->pw_name)) return false;
    const QByteArray mine = digest(QStringLiteral("/proc/self/exe"));
    return !mine.isEmpty() && mine == digest(QLatin1String(paths::kInstalled));
}

void CaptureController::start(const QString &configPath)
{
    if (m_state != Stopped || m_daemon->state() != QProcess::NotRunning) return;
    m_alive = false;
    m_buf.clear();
    m_tail.clear();
    QStringList args;
    if (installedIsCurrent()) {
        args = {QLatin1String(paths::kInstalled), "--daemon", configPath};
    } else {
        emit logLine(tr("[gui] Setting up the capture. Your password is only asked now and after updates."));
        args = {QCoreApplication::applicationFilePath(), "--install", "--daemon", configPath};
    }
    emit logLine(tr("[gui] Starting capture…"));
    setState(Starting);
    m_daemon->start("pkexec", args);
}

void CaptureController::stop()
{
    if (m_daemon->state() == QProcess::NotRunning || m_state == Stopping) return;
    emit logLine(tr("[gui] Stopping capture…"));
    setState(Stopping);
    m_daemon->closeWriteChannel();            // the daemon restores the controllers and exits
    if (!m_alive) m_daemon->terminate();      // still at the password prompt (once root, this does nothing)
}

void CaptureController::shutdown()
{
    if (m_daemon->state() == QProcess::NotRunning) return;
    stop();
    if (!m_daemon->waitForFinished(5000)) qWarning("The capture daemon did not answer in time.");
}

void CaptureController::onFinished(int code, QProcess::ExitStatus status)
{
    onReadyRead();
    const bool asked = m_state == Stopping;
    if (!asked && !m_alive && (code == 126 || code == 127)) {
        emit logLine(tr("[gui] Authentication cancelled."));   // dialog dismissed or failed
        emit authenticationCancelled();
    } else if (!asked && (code != 0 || status != QProcess::NormalExit))
        emit commandFailed(m_tail.isEmpty() ? tr("The command failed (exit code %1).").arg(code) : m_tail.join('\n'));
    setPausedBy({});
    if (!m_paths.isEmpty()) {
        m_paths.clear();
        emit connectedChanged();
    }
    emit logLine(tr("[gui] Capture stopped."));
    setState(Stopped);
}

void CaptureController::setState(State s)
{
    if (s == m_state) return;
    m_state = s;
    emit stateChanged(s);
}

void CaptureController::onReadyRead()
{
    m_buf += m_daemon->readAll();
    int nl;
    while ((nl = m_buf.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_buf.left(nl)).remove('\r');
        m_buf.remove(0, nl + 1);
        handleLine(line);
    }
}

void CaptureController::setPausedBy(const QString &apps)
{
    if (apps == m_pausedBy) return;
    m_pausedBy = apps;
    emit pausedChanged();
}

void CaptureController::handleLine(const QString &line)
{
    if (line.isEmpty()) return;
    emit logLine(line);
    m_tail << line;
    if (m_tail.size() > 8) m_tail.removeFirst();
    if (!m_alive && line.startsWith(QLatin1String("Config: "))) {
        m_alive = true;
        if (m_state == Starting) setState(Running);
    }

    static const QRegularExpression captured(R"(^\[\+\] (.*) \((\S+)\) -> )");
    static const QRegularExpression released(R"(^\[-\] Disconnected: (\S+))");

    static const QRegularExpression paused(R"(^\[\*\] Paused: (.*) is running\.$)");

    // The virtual controller is only created while not paused. 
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
