// The part's settings lie beside its program (display.json): the chair's release has none for it. Theia reads its settings once,
// early in main, from $THEIA_CONFIG, so this names that file before main. A THEIA_CONFIG that is set already stays.
#include <unistd.h>

#include <cstdlib>
#include <string>

namespace {
const bool named = [] {
    char exe[4096];
    const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return false;
    std::string p(exe, size_t(n));
    p.erase(p.rfind('/') + 1);
    p += "display.json";
    return ::access(p.c_str(), R_OK) == 0 && ::setenv("THEIA_CONFIG", p.c_str(), 0) == 0;
}();
}  // namespace
