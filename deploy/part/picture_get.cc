// picture_get VIEW FILE [SOCKET]: one picture from the picture service into FILE, for a try on the chair by hand.
// VIEW: egg, front, left, right or rear. Ends with 0 when FILE holds a picture. Run it as root or a user of the socket's group.
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>

#include "chair/picture.hh"

namespace {
bool read_all(int fd, void* p, size_t n) {
    for (char* c = static_cast<char*>(p); n;) {
        const ssize_t r = ::read(fd, c, n);
        if (r <= 0) return false;
        c += r; n -= size_t(r);
    }
    return true;
}
uint64_t mono_ns() { timespec t{}; ::clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec); }
}  // namespace

int main(int argc, char** argv) {
    static const char* const names[] = {"egg", "front", "left", "right", "rear"};
    chair::PictureAsk ask;
    for (int i = 0; argc > 2 && i < 5; ++i)
        if (!std::strcmp(argv[1], names[i])) ask.view = chair::PictureView(i + 1);
    if (ask.view == chair::PictureView::unset) { std::fprintf(stderr, "picture_get egg|front|left|right|rear FILE [SOCKET]\n"); return 2; }
    const char* path = argc > 3 ? argv[3] : "/run/chair/pictures.sock";
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::strncpy(a.sun_path, path, sizeof(a.sun_path) - 1);
    // no_update: another picture was made a moment ago (five a second at most): ask again
    for (int i = 0; i < 10; ++i) {
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        const timeval wait{3, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
        if (fd < 0 || ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) { std::fprintf(stderr, "%s: %s\n", path, std::strerror(errno)); return 1; }
        chair::PictureHead h;
        if (::write(fd, &ask, sizeof(ask)) != ssize_t(sizeof(ask)) || !read_all(fd, &h, sizeof(h)) || h.magic != chair::kPictureMagic || h.bytes > chair::kPictureBytesMax) {
            std::fprintf(stderr, "no answer that can be read\n"); return 1;
        }
        std::vector<char> jpeg(h.bytes);
        if (h.bytes && !read_all(fd, jpeg.data(), jpeg.size())) { std::fprintf(stderr, "the picture ends early\n"); return 1; }
        ::close(fd);
        if (h.status == chair::PictureStatus::no_update) { ::usleep(250000); continue; }
        if (h.status != chair::PictureStatus::picture) { std::fprintf(stderr, "unavailable: has the service its rig files?\n"); return 1; }
        FILE* f = std::fopen(argv[2], "wb");
        if (!f || std::fwrite(jpeg.data(), 1, jpeg.size(), f) != jpeg.size() || std::fclose(f) != 0) { std::fprintf(stderr, "%s: cannot write\n", argv[2]); return 1; }
        std::printf("%s: %zu bytes, cameras fl=%d fr=%d rl=%d rr=%d, ", argv[2], jpeg.size(), h.valid & 1, h.valid >> 1 & 1, h.valid >> 2 & 1, h.valid >> 3 & 1);
        if (h.capture_ns) std::printf("oldest picture %.0f ms old\n", double(mono_ns() - h.capture_ns) / 1e6);
        else std::printf("no camera picture in it\n");
        return 0;
    }
    std::fprintf(stderr, "only no_update in 10 asks\n");
    return 1;
}
