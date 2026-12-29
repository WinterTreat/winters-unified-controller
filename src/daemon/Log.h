#pragma once
#include <string>

namespace daemonns {

// One line to stdout. Never blocks and never fails: the GUI that reads it may be gone.
void log(const std::string &line);
void setupLogPipes();   // ignores SIGPIPE and makes stdout / stderr non-blocking if they are pipes

}  // namespace daemonns
