#include "display/runner.hh"

#include <dirent.h>
#include <sys/resource.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "chair/convert.hh"

namespace chariot_hmi::display {

uint64_t mono_ns() { return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }

void lower_priority(int nice) {
    if (nice <= 0) return;
    if (nice > 19) nice = 19;
    // Linux keeps a niceness per thread: every one that exists; later ones inherit their maker's.
    if (DIR* d = ::opendir("/proc/self/task")) {
        while (const dirent* e = ::readdir(d))
            if (const int tid = std::atoi(e->d_name)) ::setpriority(PRIO_PROCESS, id_t(tid), nice);
        ::closedir(d);
    }
    // With autogroup, niceness counts only inside a session: a process that leads its own (the supervisor's children do) must
    // lower the session's group as well. Never another's.
    if (::getsid(0) == ::getpid())
        if (FILE* f = std::fopen("/proc/self/autogroup", "w")) { std::fprintf(f, "%d", nice); std::fclose(f); }
}

void Latest::pose(const chair::PoseAt& p) { std::lock_guard<std::mutex> l(mu_); pose_ = p; }
void Latest::map(const system_drive_GroundMapHeader& h) { std::lock_guard<std::mutex> l(mu_); map_ = h; }
void Latest::tracks(const system_drive_TrackSet& t) { const chair::Tracks v = chair::from(t); std::lock_guard<std::mutex> l(mu_); tracks_ = v; }
void Latest::plan(const system_drive_DrivePlan& p) { const chair::Plan v = chair::from(p); std::lock_guard<std::mutex> l(mu_); plan_ = v; }

void Latest::world(World& w) {
    system_drive_GroundMapHeader h;
    {
        std::lock_guard<std::mutex> l(mu_);
        w.pose = pose_; w.tracks = tracks_; w.plan = plan_; h = map_;
    }
    w.map = chair::MapView{};
    // The shelf's own limit on the header's sizes, so that a nonsense header cannot lead a view out of the cells.
    if (h.t_ns && h.nx && h.ny && h.nx <= 1024 && h.ny <= 1024 && uint64_t(h.nx) * h.ny * 3 == h.chunk_bytes &&
        cells_reader_.take(h.seq, h.t_ns, h.chunk_bytes, cells_.data()))
        w.map = chair::from(h, cells_.data(), h.chunk_bytes);
}

bool Runner::answer(const chair::PictureAsk& a, chair::PictureHead& head, std::vector<uint8_t>& jpeg) {
    // After a pause the camera shelf holds old pictures: this question starts the copying; wait a moment for the new ones.
    if (a.magic == chair::kPictureMagic && service_.idle(mono_ns())) {
        const uint64_t until = mono_ns() + 350000000;
        while (!stop_ && service_.look(mono_ns()) != 0xf && mono_ns() < until) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (a.view == chair::PictureView::egg) latest_.world(world_);
    return service_.answer(a, mono_ns(), world_, head, jpeg);
}

bool Runner::start(const std::string& socket) {
    if (!server_.open(socket)) return false;
    thread_ = std::thread([this] { server_.run(stop_, [this](const chair::PictureAsk& a, chair::PictureHead& h, std::vector<uint8_t>& j) { return answer(a, h, j); }); });
    return true;
}

void Runner::stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

}  // namespace chariot_hmi::display
