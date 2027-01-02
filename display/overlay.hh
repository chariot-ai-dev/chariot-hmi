// overlay.hh: on the egg, what the chair believes: the ground (free, remembered, blocked, road, not seen), the people, the way
// planned, and the chair itself. Each part only while its data is fresh and of the pose's odometry frame. No text.
#pragma once
#include <cstdint>

#include "chair/chair.hh"
#include "display/views.hh"

namespace chariot_hmi::display {

struct World {                            // what is known now; a part with t_ns 0 is not there
    chair::PoseAt pose;
    chair::MapView map;                   // its planes belong to the caller and stay during the call
    chair::Tracks tracks;
    chair::Plan plan;
};

struct Fresh { bool pose = false, map = false, tracks = false, plan = false; };
// `max_age_ns` for the pose, the map and the tracks; the plan has its own limit (numbers.hh). Without a fresh pose nothing can be placed.
Fresh fresh(const World& w, uint64_t now_ns, uint64_t max_age_ns);

void draw_overlay(Image& img, const EggFrame& egg, const World& w, const Fresh& f, uint64_t now_ns);

}  // namespace chariot_hmi::display
