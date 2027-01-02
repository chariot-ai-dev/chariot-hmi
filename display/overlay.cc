#include "display/overlay.hh"

#include <algorithm>
#include <cmath>

#include "chair/numbers.hh"

namespace chariot_hmi::display {
namespace {

constexpr uint64_t kAhead = 5000000;      // a time further in the future is nonsense

bool young(uint64_t t, uint64_t now, uint64_t limit) { return t && t <= now + kAhead && now <= t + limit; }

struct Colour { int y, cb, cr, a; };      // a: how much of it, of 256
constexpr Colour ycc(int r, int g, int b, int a) {
    return {(299 * r + 587 * g + 114 * b) / 1000, 128 + (-169 * r - 331 * g + 500 * b) / 1000, 128 + (500 * r - 419 * g - 81 * b) / 1000, a};
}
enum Ground { free_now, remembered, blocked, road, unseen };
constexpr Colour kGround[5] = {ycc(40, 220, 90, 75), ycc(40, 200, 120, 35), ycc(230, 40, 30, 120), ycc(255, 150, 0, 100), ycc(45, 45, 55, 185)};
constexpr Colour kPerson = ycc(255, 40, 220, 210), kOther = ycc(255, 230, 0, 200), kWay = ycc(60, 170, 255, 230), kStop = ycc(255, 60, 40, 230),
                 kChair = ycc(25, 25, 30, 240), kChairEdge = ycc(235, 235, 235, 256);

// one chroma pixel of the picture: 2 x 2 of luma and its colour
inline void paint(Image& m, int i, int j, const Colour& c) {
    const auto mix = [&](uint8_t& v, int to) { v = uint8_t((v * (256 - c.a) + to * c.a) >> 8); };
    for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) mix(m.y[size_t(2 * j + dy) * m.w + 2 * i + dx], c.y);
    mix(m.cb[size_t(j) * (m.w / 2) + i], c.cb); mix(m.cr[size_t(j) * (m.w / 2) + i], c.cr);
}

// every chroma pixel within `r` px (of the picture) of the segment a-b
void stroke(Image& m, double ax, double ay, double bx, double by, double r, const Colour& c) {
    if (!std::isfinite(ax + ay + bx + by + r)) return;
    const int i0 = std::max(0, int(std::floor((std::min(ax, bx) - r) / 2))), i1 = std::min(m.w / 2 - 1, int(std::floor((std::max(ax, bx) + r) / 2)));
    const int j0 = std::max(0, int(std::floor((std::min(ay, by) - r) / 2))), j1 = std::min(m.h / 2 - 1, int(std::floor((std::max(ay, by) + r) / 2)));
    const double vx = bx - ax, vy = by - ay, len2 = vx * vx + vy * vy;
    for (int j = j0; j <= j1; ++j)
        for (int i = i0; i <= i1; ++i) {
            const double px = 2 * i + 1 - ax, py = 2 * j + 1 - ay;
            const double t = len2 > 0 ? std::clamp((px * vx + py * vy) / len2, 0.0, 1.0) : 0;
            if (std::hypot(px - t * vx, py - t * vy) <= r) paint(m, i, j, c);
        }
}

void ground(Image& img, const EggFrame& egg, const World& w, uint64_t now) {
    const chair::MapView& m = w.map;
    const chair::Pose2 in_map = chair::compose(chair::inverse(m.pose), w.pose.p);      // the chair now, seen from the map's chair
    const double c = std::cos(in_map.heading), s = std::sin(in_map.heading), mpp = egg.m_per_px();
    const double late = double(now > m.t_ns ? now - m.t_ns : 0) * 1e-9;
    const int sure = int((chair::num::view_age_stop - late) / 0.05);                    // cell ages up to this are "seen just now"
    for (int j = 0; j < img.h / 2; ++j) {
        double x, y;
        egg.ground(1, 2 * j + 1, x, y);
        double mx = (in_map.x + c * x - s * y - m.x0) / m.res + 0.5, my = (in_map.y + s * x + c * y - m.y0) / m.res + 0.5;
        const double dx = s * 2 * mpp / m.res, dy = -c * 2 * mpp / m.res;               // one step right is 2 px towards -y
        for (int i = 0; i < img.w / 2; ++i, mx += dx, my += dy) {
            Ground g = unseen;
            if (mx >= 0 && my >= 0 && mx < m.nx && my < m.ny) {
                const size_t at = size_t(my) * m.nx + size_t(mx);
                const auto cls = chair::Cls(m.cls[at]);
                if (m.age[at] == 255 || cls == chair::Cls::unknown) g = unseen;
                else if (cls == chair::Cls::floor || cls == chair::Cls::ramp) {
                    const auto use = chair::Use(m.use[at]);
                    g = use == chair::Use::road || use == chair::Use::bike_lane || use == chair::Use::bike_lane_red || use == chair::Use::bike_lane_green ? road
                        : int(m.age[at]) <= sure ? free_now : remembered;
                } else g = blocked;
            }
            paint(img, i, j, kGround[g]);
            if (g == unseen && !((i | j) & 3)) paint(img, i, j, {150, 128, 128, 200});   // dotted: not seen is not free
        }
    }
}

}  // namespace

Fresh fresh(const World& w, uint64_t now, uint64_t max_age) {
    Fresh f;
    f.pose = young(w.pose.t_ns, now, max_age) && std::isfinite(w.pose.p.x + w.pose.p.y + w.pose.p.heading);
    if (!f.pose) return f;
    f.map = w.map.valid() && w.map.epoch == w.pose.epoch && young(w.map.t_ns, now, max_age) && std::isfinite(w.map.pose.x + w.map.pose.y + w.map.pose.heading) &&
            std::isfinite(double(w.map.res) + w.map.x0 + w.map.y0);
    f.tracks = w.tracks.epoch == w.pose.epoch && young(w.tracks.t_ns, now, max_age);
    f.plan = w.plan.epoch == w.pose.epoch && young(w.plan.t_ns, now, uint64_t(chair::num::plan_age_max * 1e9)) &&
             w.plan.result != chair::PlanResult::none && w.plan.result != chair::PlanResult::fail;
    return f;
}

void draw_overlay(Image& img, const EggFrame& egg, const World& w, const Fresh& f, uint64_t now) {
    if (f.map) ground(img, egg, w, now);
    const chair::Pose2 back = chair::inverse(w.pose.p);
    const double px = 1 / egg.m_per_px();
    const auto at = [&](double x, double y, double& u, double& v) {       // odom -> the picture
        const chair::Pose2 b = chair::compose(back, {x, y, 0});
        egg.pixel(b.x, b.y, u, v);
    };
    if (f.plan) {
        const bool good = w.plan.result == chair::PlanResult::good;
        const uint32_t n = std::min<uint32_t>(good ? w.plan.n_way : w.plan.n_stop, good ? uint32_t(w.plan.way.size()) : uint32_t(w.plan.stop.size()));
        const chair::PlanPoint* p = good ? w.plan.way.data() : w.plan.stop.data();
        for (uint32_t i = 1; i < n; ++i) {
            double a, b, c, d;
            at(p[i - 1].x, p[i - 1].y, a, b); at(p[i].x, p[i].y, c, d);
            stroke(img, a, b, c, d, 3.5, good ? kWay : kStop);
        }
    }
    if (f.tracks)
        for (uint32_t i = 0; i < std::min<uint32_t>(w.tracks.n, uint32_t(w.tracks.t.size())); ++i) {
            const chair::Track& t = w.tracks.t[i];
            const Colour& c = t.kind == chair::TrackKind::person ? kPerson : kOther;
            const double r = std::clamp(double(t.radius), 0.2, 1.5) * px;
            double u, v, u1, v1;
            at(t.x, t.y, u, v); at(t.x + t.vx, t.y + t.vy, u1, v1);     // where in 1 s
            stroke(img, u, v, u, v, r, c);
            stroke(img, u, v, u1, v1, 2.5, c);
        }
    // the chair, from its outline: dark, a bright edge and a nose, so that forward is plain
    double l, top, right, bottom;
    egg.pixel(chair::num::hull_front, chair::num::hull_side, l, top); egg.pixel(-chair::num::hull_rear, -chair::num::hull_side, right, bottom);
    const double mid = (l + right) / 2;
    for (double y = top + 2; y <= bottom - 2; y += 2) stroke(img, l + 2, y, right - 2, y, 1.2, kChair);
    stroke(img, l, top, right, top, 1.5, kChairEdge); stroke(img, l, bottom, right, bottom, 1.5, kChairEdge);
    stroke(img, l, top, l, bottom, 1.5, kChairEdge); stroke(img, right, top, right, bottom, 1.5, kChairEdge);
    stroke(img, l + 6, top + 14, mid, top + 4, 2, kChairEdge); stroke(img, right - 6, top + 14, mid, top + 4, 2, kChairEdge);
}

}  // namespace chariot_hmi::display
