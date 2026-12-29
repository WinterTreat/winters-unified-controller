#include "daemon/Log.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace daemonns {

void setupLogPipes()
{
    // Without this, logging after the GUI crashed would kill the daemon before it restores the controllers.
    std::signal(SIGPIPE, SIG_IGN);
    for (int fd : {1, 2}) {
        struct stat st{};
        if (fstat(fd, &st) == 0 && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)))
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    }
}

void log(const std::string &line)
{
    const std::string out = line + "\n";
    size_t done = 0;
    while (done < out.size()) {
        const ssize_t n = ::write(1, out.data() + done, out.size() - done);
        if (n > 0) done += size_t(n);
        else if (n < 0 && errno == EINTR) continue;
        else return;   // full or closed: the line is dropped
    }
}

}  // namespace daemonns
