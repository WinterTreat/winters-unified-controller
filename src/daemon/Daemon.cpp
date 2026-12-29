#include "daemon/Daemon.h"
#include "daemon/Log.h"

#include <QFileInfo>
#include <QStringList>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

namespace daemonns {
namespace {

constexpr double kPausedCheck = 0.2;   // while paused, how often to look whether the apps have been closed
constexpr double kEditingTtl = 5;      // an older .editing file is a leftover (the app crashed)
constexpr double kReloadQuiet = 0.5;   // the app saves while the user types

Clock::duration seconds(double s)
{
    return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(s));
}

// Regular files only, never blocking. Returns false if it cannot be read.
bool readFile(const std::string &path, int flags, size_t limit, std::string &out, struct stat *info = nullptr)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | flags);
    if (fd < 0) return false;
    struct stat st{};
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
    out.clear();
    char buf[4096];
    while (ok && out.size() < limit) {
        const ssize_t n = ::read(fd, buf, std::min(sizeof buf, limit - out.size()));
        if (n == 0) break;
        if (n < 0) ok = errno == EINTR;
        else out.append(buf, size_t(n));
    }
    ::close(fd);
    if (info) *info = st;
    return ok;
}

struct Active {
    std::unique_ptr<PhysicalDevice> dev;
    std::unique_ptr<Mapper> mapper;
    SavedModes hidden;
    QString name;   // casefolded
};

class Daemon {
public:
    Daemon(Backend &backend, const DaemonOptions &o)
        : m_backend(backend), m_opt(o), m_editingPath(editingPath(o.configPath)),
          m_fileName(QFileInfo(QString::fromStdString(o.configPath)).fileName().toStdString()) {}

    int run();

private:
    static std::string editingPath(const std::string &config)
    {
        const auto slash = config.rfind('/');
        return (slash == std::string::npos ? std::string(".") : config.substr(0, slash)) + "/.editing";
    }

    bool readConfig(QByteArray &data)
    {
        std::string s;
        bool ok = false;
        m_opt.asUser([&] { ok = readFile(m_opt.configPath, 0, size_t(kMaxConfigBytes) + 1, s); });
        if (ok) data = QByteArray(s.data(), qsizetype(s.size()));
        return ok;
    }

    QString editedController();
    std::optional<Settings> pollConfig(bool now);
    std::set<QString> runningApps(std::set<std::string> &pids, bool onlyGiven) const;

    void connectDevice(const std::string &path, std::unique_ptr<PhysicalDevice> dev, const DeviceSpec &spec);
    void disconnect(std::string path);   // by value: callers pass the key that gets erased
    bool drop(const std::set<QString> &names);
    void release();
    void apply(Settings next);
    void wait(double interval);
    void pump(Clock::time_point until);

    Backend &m_backend;
    DaemonOptions m_opt;
    std::string m_editingPath, m_fileName;
    Settings m_settings;
    std::unique_ptr<VirtualPad> m_virt;              // empty while paused
    std::map<std::string, Active> m_active;          // path -> controller in use
    std::set<std::string> m_ignored;                 // paths already inspected that are of no interest
    std::optional<Settings> m_update;                // new settings not applied yet
    QString m_editing;                               // controller released because the app is editing it
    QByteArray m_seen, m_pending;
    bool m_hasPending = false;
    Clock::time_point m_since;
    bool m_stop = false, m_stdinOpen = true;
};

QString Daemon::editedController()
{
    std::string s;
    struct stat st{};
    bool ok = false;
    // The file is the user's: no links, pipes or large reads.
    m_opt.asUser([&] { ok = readFile(m_editingPath, O_NOFOLLOW, 1024, s, &st); });
    if (!ok) return {};
    struct timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    const double age = double(now.tv_sec - st.st_mtim.tv_sec) + double(now.tv_nsec - st.st_mtim.tv_nsec) / 1e9;
    if (std::fabs(age) > kEditingTtl) return {};
    return QString::fromUtf8(s.data(), qsizetype(s.size())).trimmed().toCaseFolded();
}

std::optional<Settings> Daemon::pollConfig(bool now)
{
    QByteArray data;
    if (!readConfig(data)) return {};
    if (data == m_seen) {
        m_hasPending = false;
        return {};
    }
    if (!m_hasPending || data != m_pending) {
        m_pending = data;
        m_hasPending = true;
        m_since = Clock::now();
    }
    if (!now && Clock::now() - m_since < seconds(kReloadQuiet)) return {};
    m_seen = data;
    m_hasPending = false;
    try {
        return Settings::parse(data);
    } catch (const ConfigError &e) {
        log("[!] Error in " + m_fileName + ", keeping the previous settings: " + e.what());
        return {};
    }
}

// Which of the watched executables are running; `pids` returns their processes (and, with onlyGiven, limits the look).
std::set<QString> Daemon::runningApps(std::set<std::string> &pids, bool onlyGiven) const
{
    std::set<QString> found;
    std::set<std::string> look = pids, hits;
    if (!onlyGiven) {
        look.clear();
        if (DIR *d = opendir(m_opt.procRoot.c_str())) {
            while (const dirent *e = readdir(d)) look.insert(e->d_name);
            closedir(d);
        }
    }
    const std::string self = std::to_string(getpid());
    for (const std::string &pid : look) {
        if (m_settings.watched.empty()) break;
        if (pid.empty() || pid == self || pid.find_first_not_of("0123456789") != std::string::npos) continue;
        std::string comm, cmdline;
        const std::string base = m_opt.procRoot + "/" + pid;
        if (!readFile(base + "/comm", 0, 256, comm) || !readFile(base + "/cmdline", 0, 8192, cmdline)) continue;
        cmdline.resize(std::strlen(cmdline.c_str()));   // the first argument
        for (const std::string &raw : {comm, cmdline}) {
            // split on / and on \ (Windows games under Wine / Proton)
            QString name = QString::fromUtf8(raw.data(), qsizetype(raw.size())).trimmed();
            name = name.mid(std::max(name.lastIndexOf('/'), name.lastIndexOf('\\')) + 1).toCaseFolded();
            if (m_settings.watched.count(name)) {
                found.insert(name);
                hits.insert(pid);
            }
        }
    }
    pids = hits;
    return found;
}

void Daemon::connectDevice(const std::string &path, std::unique_ptr<PhysicalDevice> dev, const DeviceSpec &spec)
{
    Active &a = m_active[path];
    a.name = QString::fromStdString(dev->name()).toCaseFolded();
    a.dev = std::move(dev);
    try {
        a.mapper = std::make_unique<Mapper>(*a.dev, spec);
        if (m_settings.grab && !a.dev->grab()) {   // somebody else has it: retried at the next scan
            disconnect(path);
            return;
        }
        log("[+] " + a.dev->name() + " (" + path + ") -> " + m_settings.virtualName);
        if (m_settings.hide) a.hidden = m_backend.hide(path);
    } catch (const std::exception &e) {
        log("[!] Error with " + path + ": " + e.what());
        disconnect(path);
    }
}

void Daemon::disconnect(std::string path)
{
    const auto it = m_active.find(path);
    if (it == m_active.end()) return;
    m_backend.restore(it->second.hidden);
    m_active.erase(it);   // ungrabs and closes
    if (m_active.empty() && m_virt) m_virt->reset();   // last one gone: at rest (it stays active)
    log("[-] Disconnected: " + path);
}

bool Daemon::drop(const std::set<QString> &names)
{
    std::vector<std::string> paths;
    for (const auto &[path, a] : m_active)
        if (names.count(a.name)) paths.push_back(path);
    for (const auto &p : paths) disconnect(p);
    return !paths.empty();
}

void Daemon::release()
{
    while (!m_active.empty()) disconnect(m_active.begin()->first);
    m_ignored.clear();   // inspect every device again afterwards
    m_virt.reset();
}

void Daemon::apply(Settings next)
{
    Settings old = std::move(m_settings);
    m_settings = std::move(next);
    const bool identity = m_settings.virtualName != old.virtualName || m_settings.vendor != old.vendor
                          || m_settings.product != old.product;
    if (identity) {
        if (m_virt) log("[*] The virtual controller changed: creating it again.");
        release();   // the loop creates it again
    } else {
        std::set<QString> changed;
        const bool locking = m_settings.grab != old.grab || m_settings.hide != old.hide;
        for (const auto *m : {&old.devices, &m_settings.devices})
            for (const auto &[name, json] : *m) {
                const auto a = old.devices.find(name);
                const auto b = m_settings.devices.find(name);
                if (locking ? a != old.devices.end()
                            : a == old.devices.end() || b == m_settings.devices.end() || a->second != b->second)
                    changed.insert(name);
            }
        if (drop(changed) && m_virt) m_virt->reset();   // nothing the released controllers held stays pressed
        if (m_virt && m_settings.keyboardKey != old.keyboardKey)
            m_virt->setShortcuts(m_settings.shortcuts, m_settings.keyboard);
        m_ignored.clear();
    }
    log("[*] Changes in " + m_fileName + " applied (" + std::to_string(m_settings.shortcuts.size())
        + " active shortcuts).");
}

// Waits for events until `until` (or until a stop is asked for).
void Daemon::pump(Clock::time_point until)
{
    do {
        KeyOutput *keys = m_virt && m_virt->engine() ? &m_virt->engine()->output() : nullptr;
        Clock::time_point wake = until;
        if (keys && keys->nextDue()) wake = std::min(wake, *keys->nextDue());
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(wake - Clock::now()).count();

        std::vector<pollfd> fds;
        fds.push_back({m_stdinOpen ? m_opt.stdinFd : -1, POLLIN, 0});
        fds.push_back({m_opt.signalFd, POLLIN, 0});
        std::vector<std::string> paths;
        for (const auto &[path, a] : m_active) {
            paths.push_back(path);
            fds.push_back({a.dev->fd(), POLLIN, 0});
        }
        if (::poll(fds.data(), fds.size(), int(std::max<long long>(0, left + 1))) < 0 && errno != EINTR) {
            log(std::string("[!] poll: ") + std::strerror(errno));
            m_stop = true;
            return;
        }
        if (fds[0].revents) {
            char buf[4096];
            const ssize_t n = ::read(m_opt.stdinFd, buf, sizeof buf);
            if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN)) {
                m_stdinOpen = false;
                log("[*] stdin closed, stopping.");
                m_stop = true;
            }
        }
        if (fds[1].revents) m_stop = true;
        for (size_t i = 0; i < paths.size() && !m_stop; ++i) {
            if (!fds[i + 2].revents) continue;
            const auto it = m_active.find(paths[i]);
            if (it == m_active.end()) continue;
            std::vector<Event> events;
            const bool alive = it->second.dev->read(events);
            for (const Event &ev : events) {
                if (!m_virt) break;
                if (ev.type == EV_SYN) {
                    if (ev.code == SYN_REPORT) m_virt->syn();
                } else {
                    for (const Event &out : it->second.mapper->translate(ev)) m_virt->write(out.type, out.code, out.value);
                }
            }
            if (!alive) disconnect(paths[i]);   // unplugged
        }
        keys = m_virt && m_virt->engine() ? &m_virt->engine()->output() : nullptr;
        if (keys) keys->tick(Clock::now());
    } while (!m_stop && Clock::now() < until);
}

// Waits until the next scan, or less if there is something new to apply.
void Daemon::wait(double interval)
{
    const auto deadline = Clock::now() + seconds(interval);
    while (!m_stop && Clock::now() < deadline && editedController() == m_editing) {
        m_update = pollConfig(false);
        if (m_update) return;
        pump(std::min(deadline, Clock::now() + seconds(0.2)));
    }
}

int Daemon::run()
{
    log("Config: " + m_opt.configPath);
    QByteArray data;
    if (!readConfig(data)) {
        log("[!] Error in " + m_fileName + ": cannot read " + m_opt.configPath);
        return 1;
    }
    try {
        m_settings = Settings::parse(data);
    } catch (const ConfigError &e) {
        log("[!] Error in " + m_fileName + ": " + e.what());
        return 1;
    }
    m_seen = data;

    std::set<QString> paused;
    std::set<std::string> pausedPids;
    int code = 0;
    try {
        while (!m_stop) {
            const QString wanted = editedController();
            // When the editor lets go of a controller, what it saved must be in place before taking it again.
            if (!m_editing.isEmpty() && wanted != m_editing)
                if (auto s = pollConfig(true)) m_update = std::move(s);
            if (m_update) {
                apply(std::move(*m_update));
                m_update.reset();
            }
            if (wanted != m_editing) {
                m_editing = wanted;
                if (!m_editing.isEmpty()) drop({m_editing});
            }

            // While paused only the processes already found are checked (cheap, so it can be done often).
            std::set<QString> running = runningApps(pausedPids, true);
            if (running.empty() && !m_settings.watched.empty()) running = runningApps(pausedPids, false);
            if (running != paused) {
                QStringList names;
                for (const QString &n : running) names << n;
                log(running.empty() ? std::string("[*] Resumed.")
                                    : "[*] Paused: " + names.join(", ").toStdString() + " is running.");
                paused = running;
            }
            if (!running.empty()) {
                if (m_virt) release();
                wait(kPausedCheck);
                continue;
            }

            if (!m_virt) {
                m_virt = std::make_unique<VirtualPad>(m_backend, m_settings);
                log("[*] '" + m_settings.virtualName + "' created (" + std::to_string(m_settings.shortcuts.size())
                    + " active shortcuts).");
            }

            const std::set<std::string> current = m_backend.listDevices();
            for (auto it = m_ignored.begin(); it != m_ignored.end();)   // forget the gone ones (numbers get reused)
                it = current.count(*it) ? std::next(it) : m_ignored.erase(it);

            for (const std::string &path : current) {   // only new devices are opened
                if (m_ignored.count(path) || m_active.count(path)) continue;
                if (path == m_virt->node()) { m_ignored.insert(path); continue; }
                bool denied = false;
                auto dev = m_backend.open(path, &denied);
                if (!dev) {
                    if (denied) m_ignored.insert(path);
                    continue;
                }
                const QString name = QString::fromStdString(dev->name()).toCaseFolded();
                if (!m_editing.isEmpty() && name == m_editing) continue;
                const auto spec = m_settings.specs.find(name);
                bool usable = spec != m_settings.specs.end() && dev->name() != m_settings.virtualName;
                if (usable) {   // discards auxiliary nodes with the same name
                    usable = std::any_of(spec->second.table.begin(), spec->second.table.end(), [&](const auto &m) {
                        return m.first.first == EV_KEY ? dev->hasKey(m.first.second) : dev->abs(m.first.second).has_value();
                    });
                }
                if (usable && !dev->isController()) {
                    log("[!] " + dev->name() + " (" + path + ") is not a game controller: ignored.");
                    usable = false;
                }
                if (usable) connectDevice(path, std::move(dev), spec->second);
                else m_ignored.insert(path);
            }
            wait(m_settings.scanInterval);
        }
        log("Exiting and restoring permissions...");
    } catch (const std::exception &e) {
        log(std::string("[!] ") + e.what());
        code = 1;
    }
    release();
    return code;
}

}  // namespace

int runDaemon(Backend &backend, const DaemonOptions &options)
{
    return Daemon(backend, options).run();
}

}  // namespace daemonns
