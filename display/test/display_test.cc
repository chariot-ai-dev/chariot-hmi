// The picture service: fresh, old and lost cameras; knowledge too old; nothing newer; hanging and nonsense askers; ten thousand
// pictures without growth; nothing copied while nobody asks. With an argument: a folder for a sample of each view.
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>

#include "display/jpeg420.hh"
#include "display/rig_json.hh"
#include "display/runner.hh"
#include "display/test/drawn.hh"

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

using namespace chariot_hmi::display;
using chair::PictureStatus;
using chair::PictureView;
namespace shelf = chair::shelf;

namespace {

constexpr uint64_t kMs = 1000000;
const char* const kViews[6] = {"", "egg", "front", "left", "right", "rear"};

struct Drawn : CameraSource {
    std::array<std::vector<uint8_t>, 4> px;
    std::array<uint64_t, 4> t{};                 // capture; 0: lost
    std::array<uint32_t, 4> n{};
    int asks = 0, takes = 0;
    void ask(uint64_t) override { ++asks; }
    bool take(int k, uint32_t have, shelf::Meta& m, uint8_t* out) override {
        if (!n[size_t(k)] || n[size_t(k)] == have) return false;
        std::memcpy(out, px[size_t(k)].data(), px[size_t(k)].size());
        m = {n[size_t(k)], t[size_t(k)], 640, 480, false};
        ++takes;
        return true;
    }
    void all(uint64_t at) { for (int k = 0; k < 4; ++k) { t[size_t(k)] = at; ++n[size_t(k)]; } }
};

chair::PictureAsk ask(PictureView v, uint64_t after = 0) { chair::PictureAsk a; a.view = v; a.after = after; return a; }

// a floor seen in front, a kerb to the left, a road to the right, nothing seen behind
struct Known {
    std::vector<uint8_t> cls, use, age;
    World w;
    explicit Known(uint64_t now) {
        constexpr uint32_t n = 160;
        cls.assign(n * n, 0); use.assign(n * n, 0); age.assign(n * n, 255);
        const float res = 0.05f, x0 = -3.5f, y0 = -4.0f;
        for (uint32_t j = 0; j < n; ++j)
            for (uint32_t i = 0; i < n; ++i) {
                const float x = x0 + i * res, y = y0 + j * res;
                if (x < -0.8f) continue;
                cls[j * n + i] = uint8_t(y > 1.4f && y < 1.55f ? chair::Cls::kerb : chair::Cls::floor);
                use[j * n + i] = uint8_t(y < -1.7f ? chair::Use::road : chair::Use::sidewalk);
                age[j * n + i] = x > 2.4f ? 60 : 1;
            }
        w.pose.t_ns = now; w.pose.epoch = 1; w.pose.p = {10, 5, 0.3};
        w.map = {now, 1, w.pose.p, res, x0, y0, n, n, cls.data(), use.data(), age.data()};
        const auto odom = [&](double x, double y) { return chair::compose(w.pose.p, {x, y, 0}); };
        w.tracks.t_ns = now; w.tracks.epoch = 1; w.tracks.n = 1;
        chair::Track& t = w.tracks.t[0];
        const auto at = odom(2.2, 0.6);
        t.x = float(at.x); t.y = float(at.y); t.kind = chair::TrackKind::person; t.radius = 0.25f; t.vx = -0.4f; t.vy = -0.3f;
        w.plan.t_ns = now; w.plan.epoch = 1; w.plan.result = chair::PlanResult::good; w.plan.n_way = 20;
        for (int i = 0; i < 20; ++i) {
            const double x = 0.95 + i * 0.11;
            const auto p = odom(x, -0.5 * std::sin(i / 19.0 * 3.14159));
            w.plan.way[size_t(i)].x = float(p.x); w.plan.way[size_t(i)].y = float(p.y);
        }
    }
};

size_t hatched(const Image& m) { size_t n = 0; for (const uint8_t v : m.y) n += v == 150 || v == 70; return n; }

long resident_kb() {
    std::ifstream f("/proc/self/statm");
    long size = 0, res = 0; f >> size >> res;
    return res * (sysconf(_SC_PAGESIZE) / 1024);
}

int dial(const std::string& path) {
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un a{}; a.sun_family = AF_UNIX; std::strncpy(a.sun_path, path.c_str(), sizeof(a.sun_path) - 1);
    CHECK(fd >= 0 && connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
    timeval t{5, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof(t));
    return fd;
}
bool read_all(int fd, void* p, size_t n) {
    for (char* c = static_cast<char*>(p); n;) { const ssize_t r = read(fd, c, n); if (r <= 0) return false; c += r; n -= size_t(r); }
    return true;
}
bool exchange(int fd, const chair::PictureAsk& a, chair::PictureHead& h, std::vector<uint8_t>& j) {
    if (write(fd, &a, sizeof(a)) != sizeof(a) || !read_all(fd, &h, sizeof(h)) || h.magic != chair::kPictureMagic) return false;
    j.resize(h.bytes);
    return h.bytes == 0 || read_all(fd, j.data(), h.bytes);
}
bool closed(int fd) { char c; return read(fd, &c, 1) == 0; }

}  // namespace

int main(int argc, char** argv) {
    const std::string samples = argc > 1 ? argv[1] : "";
    const Rig rig = drawn::rig();
    Drawn cams;
    for (int k = 0; k < 4; ++k) cams.px[size_t(k)] = drawn::picture(rig[size_t(k)]);
    uint64_t now = 100000 * kMs;
    std::vector<uint8_t> jpeg;
    chair::PictureHead head;

    // every view with everything fresh
    Service s(Config{}, rig, cams);
    CHECK(s.idle(now) && cams.asks == 0 && cams.takes == 0);              // nothing is looked at unasked
    std::array<uint64_t, 6> number{};
    for (int v = 1; v <= 5; ++v) {
        now += 250 * kMs; cams.all(now - 40 * kMs);
        Known k(now);
        CHECK(s.answer(ask(PictureView(v)), now, k.w, head, jpeg));
        CHECK(head.status == PictureStatus::picture && head.view == PictureView(v) && head.bytes == jpeg.size() && head.number);
        CHECK(jpeg.size() > 1000 && jpeg.size() <= chair::kPictureBytesMax && jpeg[0] == 0xff && jpeg[1] == 0xd8);
        CHECK(head.capture_ns == now - 40 * kMs && head.valid);
        number[size_t(v)] = head.number;
        std::printf("%-5s %3d x %3d  %6zu bytes  cameras %x\n", kViews[v], s.image().w, s.image().h, jpeg.size(), unsigned(head.valid));
        if (v != 1) CHECK(hatched(s.image()) < s.image().y.size() / 20);
        if (!samples.empty()) std::ofstream(samples + "/" + kViews[v] + ".jpg", std::ios::binary).write(reinterpret_cast<const char*>(jpeg.data()), long(jpeg.size()));
    }
    // nothing newer
    const uint64_t made = s.made();
    { Known k(now); CHECK(s.answer(ask(PictureView::rear, number[5]), now, k.w, head, jpeg)); }
    CHECK(head.status == PictureStatus::no_update && jpeg.empty() && s.made() == made);
    // at most five a second over all views
    { Known k(now); cams.all(now); CHECK(s.answer(ask(PictureView::left), now + 10 * kMs, k.w, head, jpeg)); }
    CHECK(head.status == PictureStatus::no_update && s.made() == made);
    // nonsense
    { World w; chair::PictureAsk a = ask(PictureView::egg); a.magic = 1; CHECK(!s.answer(a, now, w, head, jpeg));
      CHECK(!s.answer(ask(PictureView::unset), now, w, head, jpeg) && !s.answer(ask(PictureView(9)), now, w, head, jpeg)); }

    // a lost camera and an old one give hatched parts, never the old picture
    now += 1000 * kMs; cams.all(now - 40 * kMs);
    { World w; CHECK(s.answer(ask(PictureView::front), now, w, head, jpeg)); }
    CHECK(head.valid == 0x3 || (head.valid & 0x3) == 0x3);
    const size_t whole = hatched(s.image());
    const uint8_t both = head.valid;
    now += 1000 * kMs; cams.all(now - 40 * kMs);
    cams.t[1] = now - 600 * kMs;                                           // fr is older than max_age_ms
    { World w; CHECK(s.answer(ask(PictureView::front), now, w, head, jpeg)); }
    CHECK(head.status == PictureStatus::picture && head.valid == (both & ~2) && hatched(s.image()) > whole + 10000);
    CHECK(head.capture_ns == now - 40 * kMs);
    if (!samples.empty()) std::ofstream(samples + "/front-one-camera-lost.jpg", std::ios::binary).write(reinterpret_cast<const char*>(jpeg.data()), long(jpeg.size()));
    now += 1000 * kMs;                                                      // nothing new from any: all too old
    { World w; CHECK(s.answer(ask(PictureView::front), now, w, head, jpeg)); }
    CHECK(head.status == PictureStatus::picture && head.valid == 0 && head.capture_ns == 0 && hatched(s.image()) > s.image().y.size() / 2);
    now += 1000 * kMs; cams.all(now + 60 * kMs);                            // from the future
    { World w; CHECK(s.answer(ask(PictureView::front), now, w, head, jpeg)); }
    CHECK(head.valid == 0);

    // knowledge is drawn only while fresh, and free ground and unseen ground differ plainly
    const auto egg = [&](const World& w) {
        now += 1000 * kMs; cams.all(now - 40 * kMs);
        CHECK(s.answer(ask(PictureView::egg), now, w, head, jpeg) && head.status == PictureStatus::picture);
        return s.image();
    };
    const EggFrame frame;
    const auto colour = [&](const Image& m, double x, double y) {
        double u, v; frame.pixel(x, y, u, v);
        const size_t at = size_t(v / 2) * (m.w / 2) + size_t(u / 2);
        return std::array<int, 3>{m.y[size_t(v) * m.w + size_t(u)], m.cb[at], m.cr[at]};
    };
    const Image bare = egg(World{});
    { Known k(now + 1000 * kMs); const Image m = egg(k.w);
      const auto free = colour(m, 1.51, 0.01), unseen = colour(m, -1.51, 0.01), kerb = colour(m, 1.01, 1.47), road = colour(m, 1.01, -2.31);
      CHECK(free[2] < colour(bare, 1.51, 0.01)[2] - 10);                    // green
      CHECK(unseen[0] < 110 && std::abs(unseen[1] - 128) < 30 && std::abs(unseen[2] - 128) < 30);
      CHECK(kerb[2] > 150 && road[2] > 140 && road[1] < 110);
      CHECK(colour(m, 2.2, 0.6)[1] > 160 && colour(m, 2.2, 0.6)[2] > 160);  // the person
    }
    { Known k(now + 1000 * kMs); k.w.map.t_ns = k.w.tracks.t_ns = k.w.plan.t_ns = now + 100 * kMs;      // 900 ms old when asked
      CHECK(egg(k.w).y == bare.y && s.image().cr == bare.cr); }
    { Known k(now + 1000 * kMs); k.w.pose.t_ns = now; CHECK(egg(k.w).y == bare.y); }        // no fresh pose: nothing can be placed
    { Known k(now + 1000 * kMs); k.w.map.epoch = 2; k.w.tracks.epoch = 2; k.w.plan.epoch = 2; CHECK(egg(k.w).y == bare.y); }   // another odometry
    { Known k(now + 1000 * kMs); k.w.map.res = NAN; k.w.tracks.t[0].x = NAN; k.w.plan.way[3].x = INFINITY; egg(k.w); }          // nonsense does no harm

    // the time of one picture, each made anew
    for (int v = 1; v <= 5; ++v) {
        uint64_t spent = 0;
        constexpr int n = 40;
        for (int i = 0; i < n; ++i) {
            now += 250 * kMs; cams.all(now - 40 * kMs);
            Known k(now);
            const uint64_t a = mono_ns();
            CHECK(s.answer(ask(PictureView(v)), now, k.w, head, jpeg) && head.status == PictureStatus::picture);
            spent += mono_ns() - a;
        }
        Image img = s.image();
        std::vector<uint8_t> out;
        const uint64_t a = mono_ns();
        for (int i = 0; i < n; ++i) CHECK(encode_jpeg420(img, 70, out));
        std::printf("%-5s %.2f ms a picture, of which JPEG %.2f ms (with four camera copies)\n", kViews[v], double(spent) / n / 1e6, double(mono_ns() - a) / n / 1e6);
    }

    // ten thousand pictures: no growth (small ones, the paths are the same)
    {
        Config c; c.egg_w = c.egg_h = c.view_w = 64; c.view_h = 64;
        Service small(c, rig, cams);
        long before = 0;
        for (int i = 0; i < 10200; ++i) {
            if (i == 200) before = resident_kb();
            now += 250 * kMs;
            if (i % 7) cams.all(now - 40 * kMs);
            Known k(now);
            CHECK(small.answer(ask(PictureView(1 + i % 5)), now, k.w, head, jpeg));
        }
        CHECK(small.made() >= 10000);
        const long after = resident_kb();
        std::printf("resident after 200 pictures %ld kB, after 10200 %ld kB\n", before, after);
        CHECK(argc > 2 || after - before < 4000);                           // argv[2]: under a sanitizer, which holds freed memory
    }

    // the rig's files
    {
        const std::string dir = "/tmp/display_test." + std::to_string(getpid());
        const std::string poses = dir + ".poses.json", lenses = dir + ".lenses.json";
        std::ofstream(poses) << R"({"cameras":[{"name":"fl","pose":{"x":0.4,"y":0.3,"z":0.7,"yaw_deg":25,"pitch_deg":-15,"roll_deg":0}},
{"name":"fr","pose":{"x":0.4,"y":-0.3,"z":0.7,"yaw_deg":-25,"pitch_deg":-15,"roll_deg":0}},{"name":"rl","pose":{"x":0,"y":0.2,"z":0.9,"yaw_deg":140,"pitch_deg":-15,"roll_deg":0}},
{"name":"rr","pose":{"x":0,"y":-0.2,"z":0.9,"yaw_deg":-140,"pitch_deg":-15,"roll_deg":0}}]})";
        std::ofstream(lenses) << R"({"lenses":{"a":{"width":640,"height":480,"fx":280,"fy":280,"cx":320,"cy":240,"k1":0,"k2":0,"k3":0,"k4":0}},
"cameras":{"fl":{"lens":"a"},"fr":{"lens":"a"},"rl":{"lens":"a"},"rr":{"lens":"a"}}})";
        Rig r; std::string why;
        CHECK(load_rig(poses, lenses, r, why) && r[3].yaw_deg == -140 && r[0].w == 640);
        CHECK(!load_rig(poses + "x", lenses, r, why) && !why.empty());
        CHECK(!load_rig(lenses, poses, r, why));
        unlink(poses.c_str()); unlink(lenses.c_str());
        // without cameras the egg still shows what is known; a view has nothing to show
        Drawn none;
        Service blind(Config{}, Rig{}, none);
        World w;
        CHECK(blind.answer(ask(PictureView::front), now, w, head, jpeg) && head.status == PictureStatus::unavailable && jpeg.empty());
        CHECK(blind.answer(ask(PictureView::egg), now + 250 * kMs, w, head, jpeg) && head.status == PictureStatus::picture && head.valid == 0);
    }

    // the socket, the real shelf and the map's shelf
    const std::string id = std::to_string(getpid()), sock = "/tmp/display_test." + id + ".sock", cam_name = "/chariot.cameras_disp." + id,
                      map_name = "/chariot.ground_map_disp." + id;
    shelf::Writer writer; CHECK(writer.open(cam_name.c_str()));
    ground::MapWriter map_writer; CHECK(map_writer.open(map_name.c_str()));
    ShelfSource source(cam_name);
    Latest latest(map_name);
    Runner runner(Config{}, rig, source, latest);
    CHECK(runner.start(sock));
    struct stat st{};
    CHECK(stat(sock.c_str(), &st) == 0 && (st.st_mode & 0777) == 0660);

    std::atomic<bool> stop{false};
    std::atomic<int> copies{0};
    std::thread camera([&] {                                                // CamSource: 30 a second, and a map beside it
        uint32_t seq = 0;
        while (!stop) {
            const uint64_t t = mono_ns();
            for (uint32_t k = 0; k < 4; ++k) copies += writer.put(k, cams.px[k].data(), 640, cams.px[k].data() + 640 * 480, 640, 640, 480, false, t, t);
            Known kn(t);
            std::vector<uint8_t> cells = kn.cls;
            cells.insert(cells.end(), kn.use.begin(), kn.use.end()); cells.insert(cells.end(), kn.age.begin(), kn.age.end());
            CHECK(map_writer.put(++seq, t, cells.data(), uint32_t(cells.size())));
            system_drive_GroundMapHeader h = system_drive_GroundMapHeader_init_zero;
            h.seq = seq; h.t_ns = t; h.epoch = 1; h.x = 10; h.y = 5; h.heading = 0.3; h.res = 0.05f; h.nx = h.ny = 160; h.x0 = -3.5f; h.y0 = -4; h.chunk_bytes = uint32_t(cells.size());
            latest.map(h); latest.pose(kn.w.pose);
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(copies == 0);                                                      // nobody asks: no camera picture is copied

    int c = dial(sock);
    CHECK(exchange(c, ask(PictureView::egg), head, jpeg) && head.status == PictureStatus::picture && head.valid == 0xf && !jpeg.empty());
    CHECK(mono_ns() - head.capture_ns < 500 * kMs);
    const uint64_t first = head.number;
    CHECK(exchange(c, ask(PictureView::egg, first), head, jpeg));
    CHECK(head.status == PictureStatus::no_update || (head.status == PictureStatus::picture && head.number > first));
    { chair::PictureAsk bad; bad.magic = 5; CHECK(write(c, &bad, sizeof(bad)) == sizeof(bad) && closed(c)); close(c); }   // nonsense: closed

    // an asker that sends half a question, and one that says nothing: gone after a second, and the next is served
    for (const size_t half : {size_t(7), size_t(0)}) {
        const int hang = dial(sock);
        const chair::PictureAsk a = ask(PictureView::front);
        if (half) CHECK(write(hang, &a, half) == ssize_t(half));
        const uint64_t t = mono_ns();
        const int next = dial(sock);
        CHECK(exchange(next, ask(PictureView::front), head, jpeg) && head.magic == chair::kPictureMagic);
        const uint64_t waited = (mono_ns() - t) / kMs;
        CHECK(waited < 2500 && closed(hang));
        close(hang); close(next);
    }
    // one that only sits after its answer gives way to another
    const int sits = dial(sock);
    CHECK(exchange(sits, ask(PictureView::rear), head, jpeg));
    const int other = dial(sock);
    CHECK(exchange(other, ask(PictureView::rear), head, jpeg) && closed(sits));
    close(sits); close(other);

    // after the last question the copying stops within a second
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    const int then = copies;
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK(copies == then);

    stop = true; camera.join(); runner.stop();
    shm_unlink(cam_name.c_str()); shm_unlink((cam_name + ".ask").c_str()); shm_unlink(map_name.c_str());
    std::puts("ok");
}
