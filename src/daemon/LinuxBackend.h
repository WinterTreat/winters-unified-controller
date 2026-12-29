#pragma once
#include "daemon/Io.h"

namespace daemonns {

std::unique_ptr<Backend> makeLinuxBackend();

}  // namespace daemonns
