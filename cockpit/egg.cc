// The egg (surround/) as a small C interface, for Python's ctypes (egg.py). It adds two things the engine does not have: lines on the
// ground (kerbs, the pavement's edge), drawn through the engine's own world_to_px so that they lie where the picture shows the ground, and
// a map laid over the floor as colour (what is near, where people may be). Floor that no camera sees is plain grey, not hatched.
// Frame: x forward, y left, z up, metres, origin on the floor below the middle of the drive axle.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "../surround/surround.hh"

using namespace chariot_hmi::surround;

namespace {
struct Egg {
    Engine engine;
    std::vector<uint8_t> out;
    std::string error;
    std::vector<uint8_t> map;                                  // n x n x 2: no room, people; 0..255; rows from x = -half on, columns from y = -half on
    int n = 0;
    double half = 0;
};

constexpr int STEP = 8;                                        // px between the points whose place on the floor is worked out
constexpr double OPAQUE = 0.55;                                // of the map's colour, at most: the ground stays to be seen

// The floor's colours, below the boxes and the chair's outline.
void floor(Egg& e) {
    const int w = int(e.engine.width()), h = int(e.engine.height()), gw = w / STEP + 2, gh = h / STEP + 2;
    const auto& p = e.engine.params();
    struct At { double x, y, z; bool ok; };
    std::vector<At> at(size_t(gw) * gh);
    for (int j = 0; j < gh; ++j)
        for (int i = 0; i < gw; ++i) {
            double P[3];
            auto& a = at[size_t(j) * gw + i];
            a.ok = e.engine.surface(e.engine.layout(i * STEP, j * STEP), P) && P[2] < 0.9 * p.eye_z;
            if (!a.ok) continue;
            const double k = p.eye_z / (p.eye_z - std::max(0.0, P[2]));      // on the bowl's wall: where the eye's ray meets the floor
            a = {p.ox + (P[0] - p.ox) * k, P[1] * k, P[2], true};
        }
    auto rows = [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y)
        for (int x = 0; x < w; ++x) {
            const int i = x / STEP, j = y / STEP;
            const At &a = at[size_t(j) * gw + i], &b = at[size_t(j) * gw + i + 1], &c = at[size_t(j + 1) * gw + i], &d = at[size_t(j + 1) * gw + i + 1];
            if (!(a.ok && b.ok && c.ok && d.ok)) continue;
            uint8_t* o = &e.out[(size_t(y) * w + x) * 3];
            if (!(o[0] | o[1] | o[2]) && a.z < 0.01) o[0] = o[1] = o[2] = 62;      // no camera sees it
            if (!e.n) continue;
            const double u = double(x % STEP) / STEP, v = double(y % STEP) / STEP;
            const double X = (a.x * (1 - u) + b.x * u) * (1 - v) + (c.x * (1 - u) + d.x * u) * v;
            const double Y = (a.y * (1 - u) + b.y * u) * (1 - v) + (c.y * (1 - u) + d.y * u) * v;
            const double r = (X + e.half) / (2 * e.half) * (e.n - 1), s = (Y + e.half) / (2 * e.half) * (e.n - 1);
            if (r < 0 || s < 0 || r >= e.n - 1 || s >= e.n - 1) continue;
            const int ri = int(r), si = int(s);
            const double fr = r - ri, fs = s - si;
            const uint8_t *q = &e.map[(size_t(ri) * e.n + si) * 2], *t = q + size_t(e.n) * 2;
            double m[2];
            for (int k = 0; k < 2; ++k) m[k] = ((q[k] * (1 - fs) + q[k + 2] * fs) * (1 - fr) + (t[k] * (1 - fs) + t[k + 2] * fs) * fr) / 255;
            if (m[0] < 0.004 && m[1] < 0.004) continue;
            const double shut[3] = {30, 200 * (1 - m[0]) + 20, 245}, who[3] = {235, 60, 190};      // BGR: yellow to red; violet
            for (int k = 0; k < 3; ++k) {
                double g = o[k];
                g += (shut[k] - g) * OPAQUE * std::min(1.0, 1.6 * m[0]);
                g += (who[k] - g) * OPAQUE * std::min(1.0, 1.6 * m[1]);
                o[k] = uint8_t(std::lround(g));
            }
        }
    };
    constexpr int PARTS = 4;
    std::vector<std::thread> th;
    for (int t = 0; t < PARTS; ++t) th.emplace_back(rows, h * t / PARTS, h * (t + 1) / PARTS);
    for (auto& t : th) t.join();
}

void dot(std::vector<uint8_t>& img, int w, int h, double u, double v, const uint8_t c[3]) {
    for (int y = int(v) - 1; y <= int(v) + 1; ++y)
        for (int x = int(u) - 1; x <= int(u) + 1; ++x)
            if (x >= 0 && y >= 0 && x < w && y < h) std::memcpy(&img[(size_t(y) * w + x) * 3], c, 3);
}

void line(Egg& e, const double* l) {
    const int w = int(e.engine.width()), h = int(e.engine.height()), kind = int(l[6]);
    static const uint8_t colours[4][3] = {{235, 235, 235}, {0, 140, 255}, {0, 230, 255}, {90, 220, 60}};   // BGR: edge of the pavement, blocking step, low step, where it will park
    const double len = std::hypot(l[3] - l[0], l[4] - l[1]);
    const int n = std::max(1, int(std::ceil(len / 0.2)));
    double pu = 0, pv = 0;
    bool have = false;
    for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n, P[3] = {l[0] + (l[3] - l[0]) * t, l[1] + (l[4] - l[1]) * t, l[2] + (l[5] - l[2]) * t};
        auto px = e.engine.world_to_px(P);
        if (px.empty() && kind == 3) px = e.engine.floor_to_px(P[0], P[1]);      // no camera sees it, close by the chair: it is a wish, not a thing seen
        if (px.empty()) { have = false; continue; }
        const double u = px[0].first, v = px[0].second, d = std::hypot(u - pu, v - pv);
        if (have && d < 0.15 * w)                              // farther apart: two cameras paint the two ends
            for (int k = 0; k <= int(d); ++k) dot(e.out, w, h, pu + (u - pu) * k / std::max(1.0, d), pv + (v - pv) * k / std::max(1.0, d), colours[kind % 4]);
        pu = u; pv = v; have = true;
    }
}
}  // namespace

extern "C" {

// CAMS: n rows of x y z yaw pitch roll (m, deg), w h fx fy cx cy k1 k2 k3 k4 (OpenCV fisheye). PARAMS: Params::parse.
void* egg_new(const char* params, const char* ids, const double* cams, int n) {
    auto* e = new Egg;
    Params p;
    if (e->error = p.parse(params); !e->error.empty()) return e;
    p.hatch = p.overlays = false;                              // the floor's colours come first, and then the overlays
    std::vector<Camera> rig;
    const std::string names = ids;                              // "fl,fr,rl,rr"
    size_t at = 0;
    for (int i = 0; i < n; ++i, cams += 16) {
        Camera c;
        const size_t end = names.find(',', at);
        c.id = names.substr(at, end - at);
        at = end == std::string::npos ? names.size() : end + 1;
        c.x = cams[0]; c.y = cams[1]; c.z = cams[2]; c.yaw_deg = cams[3]; c.pitch_deg = cams[4]; c.roll_deg = cams[5];
        c.lens = Lens::fisheye(uint32_t(cams[6]), uint32_t(cams[7]), cams[8], cams[9], cams[10], cams[11], cams + 12);
        rig.push_back(c);
    }
    e->engine.configure(rig, p);
    return e;
}
const char* egg_error(void* h) { return static_cast<Egg*>(h)->error.c_str(); }
int egg_width(void* h) { return int(static_cast<Egg*>(h)->engine.width()); }
int egg_height(void* h) { return int(static_cast<Egg*>(h)->engine.height()); }
void egg_free(void* h) { delete static_cast<Egg*>(h); }

// The floor below the pixel (U, V) of the picture: 1 and its x and y, or 0. On the bowl's wall: where the eye's ray meets the floor.
int egg_floor(void* h, double u, double v, double* out) {
    const auto& engine = static_cast<Egg*>(h)->engine;
    const auto& p = engine.params();
    double P[3];
    if (!engine.surface(engine.layout(u, v), P) || P[2] >= 0.9 * p.eye_z) return 0;
    const double k = p.eye_z / (p.eye_z - std::max(0.0, P[2]));
    out[0] = p.ox + (P[0] - p.ox) * k;
    out[1] = P[1] * k;
    return 1;
}

// MAP: n x n x 2 bytes for the floor within HALF metres, laid over it as colour: how little room there is, and where people may be. n 0: none.
void egg_map(void* h, const uint8_t* map, int n, double half) {
    auto& e = *static_cast<Egg*>(h);
    e.map.assign(map, map + size_t(n) * n * 2);
    e.n = n; e.half = half;
}

// FRAMES: one BGR picture per camera, or null where there is no current one. BOXES: rows of x y z0 yaw hx hy h class.
// LINES: rows of x1 y1 z1 x2 y2 z2 kind (0 the pavement's edge, 1 a step that blocks, 2 a low step).
// OUT: width * height * 3 bytes, BGR.
void egg_draw(void* h, const uint8_t* const* frames, int n, double v, double omega, double dt, const double* boxes, int nboxes,
              const double* lines, int nlines, double forward, double left, int button, double v_max, double w_max, const char* mode,
              const char* reason, uint8_t* out) {
    auto& e = *static_cast<Egg*>(h);
    std::vector<OverlayBox> b;
    for (int i = 0; i < nboxes; ++i, boxes += 8) {
        OverlayBox o;
        o.x = boxes[0]; o.y = boxes[1]; o.z0 = boxes[2]; o.yaw = boxes[3]; o.hx = boxes[4]; o.hy = boxes[5]; o.h = boxes[6];
        o.cls = int(boxes[7]);
        o.label = o.cls == 1 ? "PERSON" : o.cls == 2 ? "VEHICLE" : "OBJECT";
        b.push_back(o);
    }
    OverlayInput in;
    in.on = true; in.x = forward; in.y = left; in.button = button != 0; in.v_max = v_max; in.w_max = w_max; in.mode = mode; in.reason = reason;
    e.engine.update({v, omega}, dt);
    e.engine.set_overlays(std::move(b), {});
    e.engine.set_input(std::move(in));
    e.engine.render(std::vector<const uint8_t*>(frames, frames + n), e.out);
    floor(e);
    e.engine.draw_overlays(e.out);
    for (int i = 0; i < nlines; ++i) line(e, lines + 7 * i);
    std::memcpy(out, e.out.data(), e.out.size());
}
}
