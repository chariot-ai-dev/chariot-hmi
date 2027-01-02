#include "display/rig_json.hh"

#include <cmath>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace chariot_hmi::display {

bool load_rig(const std::string& poses_path, const std::string& lenses_path, Rig& rig, std::string& why) {
    try {
        const auto read = [](const std::string& path) {
            std::ifstream in(path);
            if (!in) throw std::runtime_error(path + ": cannot open");
            return nlohmann::json::parse(in);
        };
        const auto poses = read(poses_path), lenses = read(lenses_path);
        const auto number = [](const nlohmann::json& j, const char* k) {
            const double v = j.at(k).get<double>();
            if (!std::isfinite(v)) throw std::runtime_error(std::string(k) + " is not finite");
            return v;
        };
        static const char* const names[4] = {"fl", "fr", "rl", "rr"};
        if (poses.at("cameras").size() != 4) throw std::runtime_error("not four cameras");
        Rig r;
        for (size_t i = 0; i < 4; ++i) {
            const auto& c = poses.at("cameras").at(i);
            if (c.at("name").get<std::string>() != names[i]) throw std::runtime_error(std::string("camera ") + names[i] + " is not in its place");
            const auto& p = c.at("pose");
            const auto& l = lenses.at("lenses").at(lenses.at("cameras").at(names[i]).at("lens").get<std::string>());
            CameraModel& m = r[i];
            m.x = number(p, "x"); m.y = number(p, "y"); m.z = number(p, "z");
            m.yaw_deg = number(p, "yaw_deg"); m.pitch_deg = number(p, "pitch_deg"); m.roll_deg = number(p, "roll_deg");
            m.fx = number(l, "fx"); m.fy = number(l, "fy"); m.cx = number(l, "cx"); m.cy = number(l, "cy");
            m.k[0] = number(l, "k1"); m.k[1] = number(l, "k2"); m.k[2] = number(l, "k3"); m.k[3] = number(l, "k4");
            m.w = int(number(l, "width")); m.h = int(number(l, "height"));
            if (!(m.z > 0) || m.w < 2 || m.h < 2 || m.w > 640 || m.h > 480 || m.w % 2 || m.h % 2 || !(m.fx > 0) || !(m.fy > 0))
                throw std::runtime_error(std::string("camera ") + names[i] + ": a pose or lens that cannot be");
        }
        rig = r;
        return true;
    } catch (const std::exception& e) {
        why = e.what();
        return false;
    }
}

}  // namespace chariot_hmi::display
