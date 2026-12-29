#include "daemon/Install.h"
#include "daemon/Log.h"
#include "daemon/Paths.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace daemonns {
namespace {

bool fail(const std::string &what)
{
    log("[!] Install: " + what + (errno ? std::string(": ") + std::strerror(errno) : std::string()));
    return false;
}

// Creates the file next to its destination and renames it over, so it is never seen half written.
bool writeAtomic(const std::string &path, int source, const std::string &text, mode_t mode)
{
    std::string tmp = path + ".XXXXXX";
    const int out = mkstemp(tmp.data());
    if (out < 0) return fail("cannot create " + tmp);
    bool ok = true;
    auto writeAll = [&](const char *p, ssize_t n) {
        while (ok && n > 0) {
            const ssize_t w = write(out, p, size_t(n));
            if (w <= 0) ok = false;
            else p += w, n -= w;
        }
    };
    if (source >= 0) {
        char buf[65536];
        ssize_t n;
        while (ok && (n = read(source, buf, sizeof buf)) != 0) {
            if (n < 0) ok = false;
            else writeAll(buf, n);
        }
    } else {
        writeAll(text.data(), ssize_t(text.size()));
    }
    ok = ok && fchmod(out, mode) == 0 && fsync(out) == 0;
    close(out);
    ok = ok && rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) {
        fail("cannot write " + path);
        unlink(tmp.c_str());
    }
    return ok;
}

// Only root may be able to change the folder the root copy lives in.
bool rootOnlyDir(const char *path)
{
    struct stat st{};
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == 0 && !(st.st_mode & S_IWOTH)
           && (!(st.st_mode & S_IWGRP) || st.st_gid == 0);
}

}  // namespace

bool validUserName(const std::string &user)
{
    // The name goes inside a JavaScript string of the rule: only plain characters.
    return !user.empty() && user.size() <= 64 && user[0] != '-'
           && user.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-")
                  == std::string::npos;
}

std::string polkitRule(const std::string &user)
{
    const std::string path = paths::kInstalled;
    return "// Written by Winter's Unified Controller. Lets " + user + " start the capture daemon without a password.\n"
           "// Only this root-owned program, only in --daemon mode. Delete this file to undo it.\n"
           "polkit.addRule(function(action, subject) {\n"
           "    if (action.id === \"org.freedesktop.policykit.exec\" &&\n"
           "        action.lookup(\"program\") === \"" + path + "\" &&\n"
           "        String(action.lookup(\"command_line\")).indexOf(\"" + path + " --daemon \") === 0 &&\n"
           "        subject.user === \"" + user + "\" && subject.local && subject.active) {\n"
           "        return polkit.Result.YES;\n"
           "    }\n"
           "});\n";
}

bool install(uid_t uid)
{
    errno = 0;
    if (geteuid() != 0) return fail("it must run as root");
    if (uid == 0) return fail("run it through pkexec or sudo, as your normal user");
    const passwd *pw = getpwuid(uid);
    if (!pw || !validUserName(pw->pw_name)) return fail("unsupported user name");
    const std::string user = pw->pw_name;
    umask(022);

    // Read from /proc/self/exe: exactly the program the password was given for.
    const int self = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    if (self < 0) return fail("cannot read this executable");

    errno = 0;
    if (mkdir(paths::kLibDir, 0755) != 0 && errno != EEXIST) return fail("cannot create the folder");
    errno = 0;
    for (const char *dir : {"/usr", "/usr/local", "/usr/local/lib", paths::kLibDir})
        if (!rootOnlyDir(dir)) return fail(std::string(dir) + " is not a folder that only root can modify");
    const bool copied = writeAtomic(paths::kInstalled, self, {}, 0755);
    close(self);
    if (!copied) return false;

    errno = 0;
    if (access("/etc/polkit-1/rules.d", F_OK) != 0) return fail("/etc/polkit-1/rules.d does not exist (is polkit installed?)");
    if (!writeAtomic(paths::kRule, -1, polkitRule(user), 0644)) return false;
    if (!writeAtomic(paths::kMarker, -1, user + "\n", 0644)) return false;
    log("Installed. Your password will not be asked again until the app is updated.");
    return true;
}

}  // namespace daemonns
