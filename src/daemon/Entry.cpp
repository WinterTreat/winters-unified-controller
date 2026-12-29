#include "daemon/Entry.h"
#include "daemon/Daemon.h"
#include "daemon/Install.h"
#include "daemon/LinuxBackend.h"
#include "daemon/Log.h"
#include "daemon/Paths.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/fsuid.h>
#include <sys/signalfd.h>
#include <sys/wait.h>
#include <unistd.h>

namespace daemonns {
namespace {

// The user who asked for the daemon, or 0.
uid_t callerUid()
{
    for (const char *var : {"PKEXEC_UID", "SUDO_UID"}) {
        const char *v = std::getenv(var);
        if (v && *v) return uid_t(std::strtoul(v, nullptr, 10));
    }
    return 0;
}

void loadUinput()
{
    if (access("/dev/uinput", F_OK) == 0) return;
    const pid_t pid = fork();
    if (pid == 0) {
        for (const char *path : {"/usr/bin/modprobe", "/usr/sbin/modprobe", "/sbin/modprobe"})
            execl(path, "modprobe", "uinput", static_cast<char *>(nullptr));
        _exit(127);
    }
    if (pid > 0) waitpid(pid, nullptr, 0);
}

// Two daemons would fight over the controllers. A previous one may still be restoring them: wait a little.
bool takeLock()
{
    const int fd = open("/run/winters-unified-controller.lock", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    for (int i = 0; i < 50; ++i) {
        if (flock(fd, LOCK_EX | LOCK_NB) == 0) return true;   // held until the process ends
        usleep(100000);
    }
    return false;
}

int daemonMain(const char *config)
{
    setupLogPipes();
    if (geteuid() != 0) {
        log("[!] The daemon must run as root (the app starts it with pkexec).");
        return 1;
    }
    if (config[0] != '/') {
        log("[!] The path to controllers.json must be absolute.");
        return 1;
    }

    sigset_t set;
    sigemptyset(&set);
    for (int s : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) sigaddset(&set, s);
    sigprocmask(SIG_BLOCK, &set, nullptr);

    DaemonOptions opt;
    opt.configPath = config;
    opt.signalFd = signalfd(-1, &set, SFD_CLOEXEC | SFD_NONBLOCK);

    loadUinput();
    if (!takeLock()) {
        log("[!] Another capture is already running.");
        return 1;
    }

    // controllers.json and .editing belong to the user: read them with the user's permissions, so that a link
    // cannot be used to read somebody else's files.
    const uid_t uid = callerUid();
    if (uid != 0) {
        const passwd *pw = getpwuid(uid);
        if (!pw || initgroups(pw->pw_name, pw->pw_gid) != 0) {
            log("[!] Unknown user.");
            return 1;
        }
        const gid_t gid = pw->pw_gid;
        opt.asUser = [uid, gid](const std::function<void()> &f) {
            setfsgid(gid);
            setfsuid(uid);
            f();
            setfsuid(0);
            setfsgid(0);
        };
    }

    const auto backend = makeLinuxBackend();
    return runDaemon(*backend, opt);
}

}  // namespace

int runRootMode(int argc, char **argv)
{
    if (argc >= 2 && std::strcmp(argv[1], "--daemon") == 0) {
        if (argc != 3) return 2;
        return daemonMain(argv[2]);
    }
    if (argc >= 2 && std::strcmp(argv[1], "--install") == 0) {
        const bool thenDaemon = argc == 4 && std::strcmp(argv[2], "--daemon") == 0;
        if (argc != 2 && !thenDaemon) return 2;
        setupLogPipes();
        if (!install(callerUid())) return 1;
        if (!thenDaemon) return 0;
        // Continue as the installed copy, in this same process: one password prompt in total.
        execl(paths::kInstalled, paths::kInstalled, "--daemon", argv[3], static_cast<char *>(nullptr));
        log(std::string("[!] Could not run the installed copy: ") + std::strerror(errno));
        return 1;
    }
    return -1;
}

}  // namespace daemonns
