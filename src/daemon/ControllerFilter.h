// The daemon only takes game controllers, whatever controllers.json says: it runs as root.
#pragma once
#include <functional>

namespace daemonns {

bool looksLikeController(const std::function<bool(int type, int code)> &hasCode,
                         const std::function<bool(int prop)> &hasProperty);

}  // namespace daemonns
