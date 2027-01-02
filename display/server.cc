#include "display/server.hh"

#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>

namespace chariot_hmi::display {
namespace {
int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

bool write_all(int fd, const void* data, size_t n, int64_t until) {
    const char* p = static_cast<const char*>(data);
    while (n) {
        const ssize_t w = ::send(fd, p, n, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (w > 0) { p += w; n -= size_t(w); continue; }
        if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return false;
        const int64_t left = until - now_ms();
        pollfd f{fd, POLLOUT, 0};
        if (left <= 0 || (::poll(&f, 1, int(left)) < 0 && errno != EINTR)) return false;
    }
    return true;
}
}  // namespace

Server::~Server() {
    if (fd_ >= 0) { ::close(fd_); ::unlink(path_.c_str()); }
}

bool Server::open(const std::string& path) {
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path.empty() || path.size() >= sizeof(a.sun_path)) return false;
    std::memcpy(a.sun_path, path.c_str(), path.size());
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0) { if (!S_ISSOCK(st.st_mode)) return false; ::unlink(path.c_str()); }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return false;
    if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0 || ::chmod(path.c_str(), 0660) != 0 || ::listen(fd, 4) != 0) { ::close(fd); return false; }
    fd_ = fd; path_ = path;
    return true;
}

void Server::run(const std::atomic<bool>& stop, const Answer& answer) {
    int c = -1;
    chair::PictureAsk ask;
    size_t got = 0;
    bool answered = false;
    int64_t since = 0, begun = 0, last = 0;       // connected; the first byte of this question; the last answer
    std::vector<uint8_t> jpeg;
    const auto drop = [&] { ::close(c); c = -1; };
    while (!stop.load()) {
        const int64_t t = now_ms();
        const bool another = c < 0 || (answered && !got && t - last >= kPatienceMs);   // room for a new one, or the old one only sits
        pollfd f[2] = {{c, POLLIN, 0}, {another ? fd_ : -1, POLLIN, 0}};
        if (::poll(f, 2, 100) < 0) continue;
        if (c >= 0 && f[0].revents) {
            const ssize_t n = ::recv(c, reinterpret_cast<char*>(&ask) + got, sizeof(ask) - got, MSG_DONTWAIT);
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) { drop(); continue; }
            if (n > 0) {
                if (!got) begun = now_ms();
                got += size_t(n);
            }
            if (got == sizeof(ask)) {
                chair::PictureHead head;
                if (!answer(ask, head, jpeg)) { drop(); continue; }
                const int64_t until = now_ms() + kPatienceMs;
                if (!write_all(c, &head, sizeof(head), until) || (head.bytes && !write_all(c, jpeg.data(), head.bytes, until))) { drop(); continue; }
                got = 0; answered = true; last = now_ms();
                continue;
            }
        }
        const int64_t u = now_ms();
        if (c >= 0 && ((!answered && u - since > kPatienceMs) || (got && u - begun > kPatienceMs))) drop();
        if (f[1].revents) {
            const int next = ::accept4(fd_, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
            if (next < 0) continue;
            if (c >= 0) drop();
            c = next; got = 0; answered = false; since = now_ms();
        }
    }
    if (c >= 0) drop();
}

}  // namespace chariot_hmi::display
