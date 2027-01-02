// ChairDisplay: keeps the newest of what the chair believes; the pictures are made by display/runner.hh on a thread of its
// own, and only when somebody asks. The whole process runs at the lowest niceness: driving comes first.
#include "lib/ChairDisplay.hh"

#include <cstdio>
#include <string>

#include "ParamsConfig.hh"
#include "chair/convert.hh"
#include "display/rig_json.hh"

namespace ara::display {

namespace view = ::chariot_hmi::display;

void ChairDisplay::init(ChairDisplayState& s) {
    const auto cfg = ::theia::runtime::get_config().node(kNodeName);
    view::lower_priority(int(cfg.u32("nice", 19)));
    view::Config c;
    c.egg_w = int(cfg.u32("egg_width", 480)); c.egg_h = int(cfg.u32("egg_height", 480));
    c.view_w = int(cfg.u32("view_width", 480)); c.view_h = int(cfg.u32("view_height", 360));
    c.max_age_ms = cfg.u32("max_age_ms", 500); c.max_per_s = cfg.u32("max_per_s", 5); c.quality = int(cfg.u32("quality", 70));
    const std::string source = cfg.str("source", "live");
    c.source = source == "live" ? chair::PictureSource::live : source == "simulation" ? chair::PictureSource::simulation
             : source == "replay" ? chair::PictureSource::replay : chair::PictureSource::unset;
    view::Rig rig{};
    std::string why;
    if (!view::load_rig(cfg.str("poses", ""), cfg.str("lenses", ""), rig, why))
        std::fprintf(stderr, "[%s] no cameras: %s\n", kNodeName, why.c_str());
    const std::string socket = cfg.str("socket", "/run/chair/pictures.sock");
    s.cameras = std::make_unique<view::ShelfSource>(cfg.str("cameras", chair::shelf::kName));
    s.latest = std::make_unique<view::Latest>(cfg.str("map_shelf", ground::kShelf));
    s.runner = std::make_unique<view::Runner>(c, rig, *s.cameras, *s.latest);
    if (!s.runner->start(socket)) std::fprintf(stderr, "[%s] cannot listen on %s: no pictures\n", kNodeName, socket.c_str());
    else std::fprintf(stderr, "[%s] pictures on %s, at most %u a second, source %s\n", kNodeName, socket.c_str(), unsigned(c.max_per_s), source.c_str());
    pg_join<PoseOdom>();
    pg_join<GroundMapHeader>();
    pg_join<TrackSet>();
    pg_join<DrivePlan>();
}

void ChairDisplay::handle_info(const char*, ChairDisplayState&) {}

void ChairDisplay::handle_cast(const PoseOdom& m, ChairDisplayState& s) { if (s.latest) s.latest->pose(chair::from(m)); }
void ChairDisplay::handle_cast(const GroundMapHeader& m, ChairDisplayState& s) { if (s.latest) s.latest->map(m); }
void ChairDisplay::handle_cast(const TrackSet& m, ChairDisplayState& s) { if (s.latest) s.latest->tracks(m); }
void ChairDisplay::handle_cast(const DrivePlan& m, ChairDisplayState& s) { if (s.latest) s.latest->plan(m); }

}  // namespace ara::display
