#pragma once
#include <sys/types.h>

#include <string>

namespace daemonns {

std::string polkitRule(const std::string &user);
bool validUserName(const std::string &user);

// As root: copies this executable to the root-owned folder, writes the polkit rule for `uid`.
bool install(uid_t uid);

}  // namespace daemonns
