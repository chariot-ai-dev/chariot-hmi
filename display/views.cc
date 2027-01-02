#include "display/views.hh"

#include <algorithm>
#include <cmath>

#include "chair/numbers.hh"

namespace chariot_hmi::display {
namespace {

constexpr double kDeg = 3.14159265358979323846 / 180;
constexpr uint8_t kNone = 4;
constexpr double kViewHfovDeg = 100, kViewPitchDeg = -15, kViewRadius = 3.0;   // the four views: width, tilt, how far the ground is ground
constexpr double kBodyTop = 0.55;                                              // seat and legs: a camera does not see the ground through them

void axes(const CameraModel& c, double r[3], double d[3], double f[3]) {
    const double y = c.yaw_deg * kDeg, p = c.pitch_deg * kDeg, o = c.roll_deg * kDeg;
    f[0] = std::cos(p) * std::cos(y); f[1] = std::cos(p) * std::sin(y); f[2] = std::sin(p);
    const double r0[3] = {std::sin(y), -std::cos(y), 0};
    const double d0[3] = {f[1] * r0[2] - f[2] * r0[1], f[2] * r0[0] - f[0] * r0[2], f[0] * r0[1] - f[1] * r0[0]};
    for (int i = 0; i < 3; ++i) { r[i] = std::cos(o) * r0[i] + std::sin(o) * d0[i]; d[i] = -std::sin(o) * r0[i] + std::cos(o) * d0[i]; }
}

bool through_the_chair(const CameraModel& c, const double p[3]) {
    for (int i = 1; i < 20; ++i) {
        const double t = i / 20.0, x = c.x + (p[0] - c.x) * t, y = c.y + (p[1] - c.y) * t, z = c.z + (p[2] - c.z) * t;
        if (z < kBodyTop && x > -chair::num::hull_rear && x < chair::num::hull_front && std::fabs(y) < chair::num::hull_side) return true;
    }
    return false;
}

inline uint8_t clamp8(int v) { return uint8_t(v < 0 ? 0 : v > 255 ? 255 : v); }

}  // namespace

bool Table::project(const CameraModel& c, const double p[3], double& u, double& v, double& angle) {
    double r[3], d[3], f[3];
    axes(c, r, d, f);
    const double q[3] = {p[0] - c.x, p[1] - c.y, p[2] - c.z};
    const double x = r[0] * q[0] + r[1] * q[1] + r[2] * q[2], y = d[0] * q[0] + d[1] * q[1] + d[2] * q[2], z = f[0] * q[0] + f[1] * q[1] + f[2] * q[2];
    const double rr = std::hypot(x, y), th = std::atan2(rr, z);
    angle = th;
    if (th > 1.25) return false;          // beyond any lens here: the model is not to be believed there
    const double t2 = th * th, thd = th * (1 + t2 * (c.k[0] + t2 * (c.k[1] + t2 * (c.k[2] + t2 * c.k[3]))));
    const double s = rr > 1e-12 ? thd / rr : 1.0;
    u = c.fx * x * s + c.cx; v = c.fy * y * s + c.cy;
    return u >= 0 && v >= 0 && u <= c.w - 1.01 && v <= c.h - 1.01;
}

template <class Point> void Table::build(const Rig& rig, int w, int h, Point&& point) {
    w_ = w; h_ = h; cameras_ = 0;
    for (size_t k = 0; k < 4; ++k) stride_[k] = rig[k].w;
    struct Hit { int cam = kNone; double q = 0, u = 0, v = 0; };
    // the two best cameras for a point, and the first one's share (winner takes most)
    const auto look = [&](const double p[3], bool ground, Hit best[2], uint8_t& w0) {
        best[0] = best[1] = Hit{};
        for (int k = 0; k < 4; ++k) {
            const CameraModel& c = rig[size_t(k)];
            double u, v, a;
            if (c.w < 2 || c.h < 2 || !project(c, p, u, v, a) || (ground && through_the_chair(c, p))) continue;
            const double edge = std::min({u, v, c.w - 1 - u, c.h - 1 - v});
            const double q = std::max(0.0, 1 - a / 1.35) * std::clamp((edge + 1) / 40.0, 0.0, 1.0);
            if (q > best[0].q) { best[1] = best[0]; best[0] = {k, q, u, v}; }
            else if (q > best[1].q) best[1] = {k, q, u, v};
        }
        const double a = std::pow(best[0].q, 8), b = std::pow(best[1].q, 8);
        w0 = a + b > 0 ? uint8_t(std::lround(255 * a / (a + b))) : 255;
    };
    luma_.resize(size_t(w) * h);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            double p[3]; bool ground = false;
            point(i + 0.5, j + 0.5, p, ground);
            Hit b[2]; Tap t{};
            look(p, ground, b, t.w0);
            for (int n = 0; n < 2; ++n) {
                t.cam[n] = uint8_t(b[n].cam);
                if (b[n].cam == kNone) continue;
                const int u = int(b[n].u), v = int(b[n].v);
                t.off[n] = uint32_t(v) * uint32_t(rig[size_t(b[n].cam)].w) + uint32_t(u);
                t.fx[n] = uint8_t((b[n].u - u) * 256); t.fy[n] = uint8_t((b[n].v - v) * 256);
                cameras_ |= uint8_t(1u << b[n].cam);
            }
            luma_[size_t(j) * w + i] = t;
        }
    chroma_.resize(size_t(w / 2) * (h / 2));
    for (int j = 0; j < h / 2; ++j)
        for (int i = 0; i < w / 2; ++i) {
            double p[3]; bool ground = false;
            point(2 * i + 1.0, 2 * j + 1.0, p, ground);
            Hit b[2]; Chroma t{};
            look(p, ground, b, t.w0);
            for (int n = 0; n < 2; ++n) {
                t.cam[n] = uint8_t(b[n].cam);
                if (b[n].cam == kNone) continue;
                const CameraModel& c = rig[size_t(b[n].cam)];
                t.off[n] = uint32_t(c.w) * uint32_t(c.h) + uint32_t(int(b[n].v) / 2) * uint32_t(c.w) + uint32_t(int(b[n].u) / 2 * 2);
            }
            chroma_[size_t(j) * (w / 2) + i] = t;
        }
}

void Table::build_egg(const Rig& rig, const EggFrame& egg) {
    build(rig, egg.w, egg.h, [&](double u, double v, double p[3], bool& ground) { egg.ground(u, v, p[0], p[1]); p[2] = 0; ground = true; });
}

// A level-headed pinhole just outside the chair, looking one way: what its ray meets is ground out to kViewRadius, beyond it a
// wall all round. Right for the far and the ground; what stands near may show twice at a seam.
void Table::build_view(const Rig& rig, chair::PictureView view, int w, int h) {
    CameraModel eye;
    eye.pitch_deg = kViewPitchDeg; eye.z = 0.8;
    switch (view) {
        case chair::PictureView::front: eye.x = 0.45; break;
        case chair::PictureView::left: eye.x = 0.2; eye.y = 0.28; eye.yaw_deg = 90; break;
        case chair::PictureView::right: eye.x = 0.2; eye.y = -0.28; eye.yaw_deg = -90; break;
        default: eye.x = 0; eye.z = 0.9; eye.yaw_deg = 180; break;
    }
    const double focal = w / 2.0 / std::tan(kViewHfovDeg * kDeg / 2);
    double r[3], d[3], f[3];
    axes(eye, r, d, f);
    build(rig, w, h, [&](double u, double v, double p[3], bool& ground) {
        const double a = (u - w / 2.0) / focal, b = (v - h / 2.0) / focal;
        const double dir[3] = {f[0] + a * r[0] + b * d[0], f[1] + a * r[1] + b * d[1], f[2] + a * r[2] + b * d[2]};
        const double flat = std::hypot(dir[0], dir[1]);
        double t = flat > 1e-9 ? kViewRadius / flat : 1e3;
        if (dir[2] < 0 && eye.z + t * dir[2] < 0) t = eye.z / -dir[2];
        p[0] = eye.x + t * dir[0]; p[1] = eye.y + t * dir[1]; p[2] = std::max(0.0, eye.z + t * dir[2]);
        ground = false;
    });
}

void Table::render(const CameraPictures& pictures, Image& out) const {
    out.size(w_, h_);
    // to full range, which JPEG means
    static const auto luts = [] {
        std::array<std::array<uint8_t, 256>, 4> t{};                 // 0 Y video, 1 Y full, 2 C video, 3 C full
        for (int v = 0; v < 256; ++v) {
            t[0][size_t(v)] = clamp8(((v - 16) * 298 + 128) >> 8); t[1][size_t(v)] = uint8_t(v);
            t[2][size_t(v)] = clamp8((((v - 128) * 291 + 128) >> 8) + 128); t[3][size_t(v)] = uint8_t(v);
        }
        return t;
    }();
    const uint8_t* px[5] = {};
    const uint8_t* ly[5] = {}; const uint8_t* lc[5] = {};
    for (int k = 0; k < 4; ++k) {
        px[k] = pictures[size_t(k)].px;
        ly[k] = luts[pictures[size_t(k)].full_range ? 1 : 0].data(); lc[k] = luts[pictures[size_t(k)].full_range ? 3 : 2].data();
    }
    const auto sample = [&](const Tap& t, int n) {
        const int k = t.cam[n];
        const uint8_t* p = px[k] + t.off[n];
        const uint8_t* q = p + stride_[size_t(k)];
        const int fx = t.fx[n], fy = t.fy[n];
        const int top = p[0] * (256 - fx) + p[1] * fx, bot = q[0] * (256 - fx) + q[1] * fx;
        return int(ly[k][(top * (256 - fy) + bot * fy + (1 << 15)) >> 16]);
    };
    for (int j = 0; j < h_; ++j)
        for (int i = 0; i < w_; ++i) {
            const size_t at = size_t(j) * w_ + i;
            const Tap& t = luma_[at];
            const bool a = px[t.cam[0]], b = px[t.cam[1]];
            if (a) out.y[at] = uint8_t(b && t.w0 != 255 ? (sample(t, 0) * t.w0 + sample(t, 1) * (255 - t.w0) + 127) / 255 : sample(t, 0));
            else if (b) out.y[at] = uint8_t(sample(t, 1));
            else if (t.cam[0] != kNone) out.y[at] = ((i + j) & 15) < 6 ? 150 : 70;      // hatched: a camera that should be here is not
            else out.y[at] = 40;                                                        // no camera ever sees this
        }
    for (size_t at = 0; at < chroma_.size(); ++at) {
        const Chroma& t = chroma_[at];
        const bool a = px[t.cam[0]], b = px[t.cam[1]];
        int u = 128, v = 128;
        if (a && b && t.w0 != 255) {
            const uint8_t* p = px[t.cam[0]] + t.off[0]; const uint8_t* q = px[t.cam[1]] + t.off[1];
            u = (lc[t.cam[0]][p[0]] * t.w0 + lc[t.cam[1]][q[0]] * (255 - t.w0) + 127) / 255;
            v = (lc[t.cam[0]][p[1]] * t.w0 + lc[t.cam[1]][q[1]] * (255 - t.w0) + 127) / 255;
        } else if (a || b) {
            const int n = a ? 0 : 1;
            const uint8_t* p = px[t.cam[n]] + t.off[n];
            u = lc[t.cam[n]][p[0]]; v = lc[t.cam[n]][p[1]];
        }
        out.cb[at] = uint8_t(u); out.cr[at] = uint8_t(v);
    }
}

}  // namespace chariot_hmi::display
