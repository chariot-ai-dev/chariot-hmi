// ChairDisplay: keeps the newest of what the chair believes; the pictures are made by display/runner.hh on a thread of its
// own, and only when somebody asks. The whole process runs at the lowest niceness: driving comes first.
#include "lib/ChairDisplay.hh"

#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

#include "ParamsConfig.hh"
#include "TimerService.hh"
#include "chair/convert.hh"
#include "display/rig_json.hh"

namespace ara::display {

namespace view = ::chariot_hmi::display;

namespace {

constexpr uint32_t kAgainMs = 5000;

// A shelf that is there and may not be read, or a rig that cannot be read, or a folder for the socket that is not there: said
// once, and tried again every kAgainMs until it is well.
void try_start(ChairDisplayState& s) {
    const auto cfg = ::theia::runtime::get_config().node(ChairDisplay::kNodeName);
    view::Config c;
    c.egg_w = int(cfg.u32("egg_width", 480)); c.egg_h = int(cfg.u32("egg_height", 480));
    c.view_w = int(cfg.u32("view_width", 480)); c.view_h = int(cfg.u32("view_height", 360));
    c.max_age_ms = cfg.u32("max_age_ms", 500); c.max_per_s = cfg.u32("max_per_s", 5); c.quality = int(cfg.u32("quality", 70));
    const std::string source = cfg.str("source", "live");
    c.source = source == "live" ? chair::PictureSource::live : source == "simulation" ? chair::PictureSource::simulation
             : source == "replay" ? chair::PictureSource::replay : chair::PictureSource::unset;
    view::Rig rig{};
    std::string why, missing;
    const bool rigged = view::load_rig(cfg.str("poses", ""), cfg.str("lenses", ""), rig, why);
    if (!rigged) missing = "no rig (" + why + "): the views are unavailable, the egg has no camera ground";
    const std::string cameras = cfg.str("cameras", chair::shelf::kName), map = cfg.str("map_shelf", ground::kShelf);
    for (const std::string& name : {cameras, map})
        if (::access(("/dev/shm" + name).c_str(), R_OK) != 0 && errno == EACCES)
            missing += (missing.empty() ? "" : "; ") + ("may not read " + name + " (is this user in the shelves' group?)");
    const std::string socket = cfg.str("socket", "/run/chair/pictures.sock");
    if (!s.runner || (rigged && !s.rigged)) {
        s.runner.reset();                 // before what it holds on to
        s.cameras = std::make_unique<view::ShelfSource>(cameras);
        if (!s.latest) s.latest = std::make_unique<view::Latest>(map);
        auto runner = std::make_unique<view::Runner>(c, rig, *s.cameras, *s.latest);
        if (runner->start(socket)) {
            s.runner = std::move(runner);
            s.rigged = rigged;
            std::fprintf(stderr, "[%s] pictures on %s, at most %u a second, source %s\n", ChairDisplay::kNodeName, socket.c_str(), unsigned(c.max_per_s), source.c_str());
        } else missing += (missing.empty() ? "" : "; ") + ("cannot listen on " + socket + " (is the folder there and may this user write it?): no pictures");
    }
    if (missing != s.said && !missing.empty()) std::fprintf(stderr, "[%s] %s\n", ChairDisplay::kNodeName, missing.c_str());
    s.said = missing;
}

}  // namespace

void ChairDisplay::init(ChairDisplayState& s) {
    view::lower_priority(int(::theia::runtime::get_config().node(kNodeName).u32("nice", 19)));
    try_start(s);
    pg_join<PoseOdom>();
    pg_join<GroundMapHeader>();
    pg_join<TrackSet>();
    pg_join<DrivePlan>();
    ::theia::runtime::send_after(::theia::runtime::process_timers(), kAgainMs, *this, "again");
}

void ChairDisplay::handle_info(const char* info, ChairDisplayState& s) {
    if (!info || std::strcmp(info, "again") != 0) return;
    if (s.runner && s.rigged && s.said.empty()) return;        // all is well: no more ticks
    try_start(s);
    ::theia::runtime::send_after(::theia::runtime::process_timers(), kAgainMs, *this, "again");
}

void ChairDisplay::handle_cast(const PoseOdom& m, ChairDisplayState& s) { if (s.latest) s.latest->pose(chair::from(m)); }
void ChairDisplay::handle_cast(const GroundMapHeader& m, ChairDisplayState& s) { if (s.latest) s.latest->map(m); }
void ChairDisplay::handle_cast(const TrackSet& m, ChairDisplayState& s) { if (s.latest) s.latest->tracks(m); }
void ChairDisplay::handle_cast(const DrivePlan& m, ChairDisplayState& s) { if (s.latest) s.latest->plan(m); }

}  // namespace ara::display
