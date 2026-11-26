#pragma once
#include <string>
#include <cstdlib>
#include <unistd.h>
namespace tickbell {
inline std::string socket_path() {
    if (const char* p = std::getenv("TICKBELL_SOCKET")) if (*p == '/') return p;
    if (const char* p = std::getenv("XDG_RUNTIME_DIR")) if (*p == '/') return std::string(p)+"/tick-bell.sock";
    return "/run/user/"+std::to_string(getuid())+"/tick-bell.sock";
}
}
