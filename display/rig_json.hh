// rig_json.hh: the four cameras from their two files: the poses (the master's generated rig_poses.json) and the lenses
// (chariot-perception calib/lenses.json), in the order fl, fr, rl, rr.
#pragma once
#include <string>

#include "display/views.hh"

namespace chariot_hmi::display {

// false: `why` says what is missing or wrong, and `rig` is unchanged.
bool load_rig(const std::string& poses_path, const std::string& lenses_path, Rig& rig, std::string& why);

}  // namespace chariot_hmi::display
