// The capture itself. Single threaded, one poll() loop.
#pragma once
#include "daemon/Mapping.h"

#include <QString>

#include <functional>

namespace daemonns {

struct DaemonOptions {
    std::string configPath;
    int stdinFd = 0;          // end of file = stop
    int signalFd = -1;        // readable = stop
    std::string procRoot = "/proc";
    // Runs a function that reads the user's files with the user's permissions.
    std::function<void(const std::function<void()> &)> asUser = [](const std::function<void()> &f) { f(); };
};

// Returns the exit code.
int runDaemon(Backend &backend, const DaemonOptions &options);

}  // namespace daemonns
