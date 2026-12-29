#pragma once

namespace daemonns {

// Handles the root modes, "--daemon <config>" and "--install --daemon <config>". Must be called before any
// QApplication exists. Returns -1 if the arguments are not for it (normal GUI start).
int runRootMode(int argc, char **argv);

}  // namespace daemonns
