// The egg (surround/) as a small C interface, for Python's ctypes (egg.py). It adds one thing the engine does not have: lines on the
// ground (kerbs, the pavement's edge), drawn through the engine's own world_to_px so that they lie where the picture shows the ground.
// Frame: x forward, y left, z up, metres, origin on the floor below the middle of the drive axle.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../surround/surround.hh"

using namespace chariot_hmi::surround;

namespace {
struct Egg {
    Engine engine;
    std::vector<uint8_t> out;
    std::string error;
};

void dot(std::vector<uint8_t>& img, int w, int h, double u, double v, const uint8_t c[3]) {
    for (int y = int(v) - 1; y <= int(v) + 1; ++y)
        for (int x = int(u) - 1; x <= int(u) + 1; ++x)
            if (x >= 0 && y >= 0 && x < w && y < h) std::memcpy(&img[(size_t(y) * w + x) * 3], c, 3);
}

void line(Egg& e, const double* l) {
    const int w = int(e.engine.width()), h = int(e.engine.height()), kind = int(l[6]);
    static const uint8_t colours[3][3] = {{235, 235, 235}, {0, 140, 255}, {0, 230, 255}};   // BGR: edge of the pavement, blocking step, low step
    const double len = std::hypot(l[3] - l[0], l[4] - l[1]);
    const int n = std::max(1, int(std::ceil(len / 0.2)));
    double pu = 0, pv = 0;
    bool have = false;
    for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n, P[3] = {l[0] + (l[3] - l[0]) * t, l[1] + (l[4] - l[1]) * t, l[2] + (l[5] - l[2]) * t};
        const auto px = e.engine.world_to_px(P);
        if (px.empty()) { have = false; continue; }
        const double u = px[0].first, v = px[0].second, d = std::hypot(u - pu, v - pv);
        if (have && d < 0.15 * w)                              // farther apart: two cameras paint the two ends
            for (int k = 0; k <= int(d); ++k) dot(e.out, w, h, pu + (u - pu) * k / std::max(1.0, d), pv + (v - pv) * k / std::max(1.0, d), colours[kind % 3]);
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

// FRAMES: one BGR picture per camera, or null where there is no current one. BOXES: rows of x y z0 yaw hx hy h class.
// LINES: rows of x1 y1 z1 x2 y2 z2 kind (0 the pavement's edge, 1 a step that blocks, 2 a low step).
// OUT: width * height * 3 bytes, BGR.
void egg_draw(void* h, const uint8_t* const* frames, int n, double v, double omega, double dt, const double* boxes, int nboxes,
              const double* lines, int nlines, double forward, double left, int squeeze, double v_max, double w_max, const char* mode,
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
    in.on = true; in.x = forward; in.y = left; in.button = squeeze != 0; in.v_max = v_max; in.w_max = w_max; in.mode = mode; in.reason = reason;
    e.engine.update({v, omega}, dt);
    e.engine.set_overlays(std::move(b), {});
    e.engine.set_input(std::move(in));
    e.engine.render(std::vector<const uint8_t*>(frames, frames + n), e.out);
    for (int i = 0; i < nlines; ++i) line(e, lines + 7 * i);
    std::memcpy(out, e.out.data(), e.out.size());
}
}
