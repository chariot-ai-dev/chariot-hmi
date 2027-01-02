// drawn.hh: camera pictures drawn through the lens model itself: a checked floor, posts, sky. No recording of anywhere.
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

#include "display/views.hh"

namespace drawn {

using chariot_hmi::display::CameraModel;
using chariot_hmi::display::Rig;

// The chair's poses (rig_poses.json) with one fisheye lens of 640 x 480.
inline Rig rig() {
    Rig r;
    const double pose[4][6] = {{0.425, 0.29, 0.659, 25, -15, 0}, {0.425, -0.29, 0.659, -25, -15, 0}, {-0.005, 0.21, 0.859, 140, -15, 0}, {-0.005, -0.21, 0.859, -140, -15, 0}};
    for (int i = 0; i < 4; ++i) {
        CameraModel& c = r[size_t(i)];
        c.x = pose[i][0]; c.y = pose[i][1]; c.z = pose[i][2]; c.yaw_deg = pose[i][3]; c.pitch_deg = pose[i][4]; c.roll_deg = pose[i][5];
        c.fx = c.fy = 281; c.cx = 320; c.cy = 240; c.k[0] = -0.034; c.k[1] = 0.018; c.k[2] = -0.040; c.k[3] = 0.023; c.w = 640; c.h = 480;
    }
    return r;
}

struct Post { double x, y, r, h; uint8_t yuv[3]; };
inline const Post kPosts[] = {{2.2, 0.6, 0.22, 1.7, {81, 90, 240}}, {1.2, -1.5, 0.15, 1.1, {170, 54, 34}}, {-1.8, 1.0, 0.22, 1.7, {41, 240, 110}}, {-0.5, -2.2, 0.3, 0.9, {210, 16, 146}}};

// NV12, video range
inline std::vector<uint8_t> picture(const CameraModel& c) {
    std::vector<uint8_t> out(size_t(c.w) * c.h * 3 / 2, 128);
    const double D = 3.14159265358979323846 / 180;
    const double yw = c.yaw_deg * D, p = c.pitch_deg * D;
    const double f[3] = {std::cos(p) * std::cos(yw), std::cos(p) * std::sin(yw), std::sin(p)}, r[3] = {std::sin(yw), -std::cos(yw), 0};
    const double d[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
    for (int v = 0; v < c.h; ++v)
        for (int u = 0; u < c.w; ++u) {
            const double a = (u - c.cx) / c.fx, b = (v - c.cy) / c.fy, thd = std::hypot(a, b);
            double th = thd;
            for (int i = 0; i < 6; ++i) { const double t2 = th * th; th = thd / (1 + t2 * (c.k[0] + t2 * (c.k[1] + t2 * (c.k[2] + t2 * c.k[3])))); }
            const double s = thd > 1e-9 ? std::sin(th) / thd : 1, z = std::cos(th);
            double ray[3];
            for (int i = 0; i < 3; ++i) ray[i] = a * s * r[i] + b * s * d[i] + z * f[i];
            uint8_t col[3] = {uint8_t(170 + 40 * std::max(0.0, ray[2])), 150, 112};
            double best = 1e9;
            if (ray[2] < 0) {
                best = -c.z / ray[2];
                const double x = c.x + best * ray[0], y = c.y + best * ray[1];
                const bool dark = (int(std::floor(x * 2)) + int(std::floor(y * 2))) & 1;
                col[0] = best > 12 ? 110 : dark ? 85 : 135; col[1] = 124; col[2] = 132;
            }
            for (const Post& q : kPosts) {
                const double ox = c.x - q.x, oy = c.y - q.y, A = ray[0] * ray[0] + ray[1] * ray[1], B = ox * ray[0] + oy * ray[1], C = ox * ox + oy * oy - q.r * q.r;
                if (B * B - A * C < 0) continue;
                const double t = (-B - std::sqrt(B * B - A * C)) / A, h = c.z + t * ray[2];
                if (t > 0 && t < best && h >= 0 && h <= q.h) { best = t; col[0] = q.yuv[0]; col[1] = q.yuv[1]; col[2] = q.yuv[2]; }
            }
            out[size_t(v) * c.w + u] = col[0];
            if (!(u & 1) && !(v & 1)) { out[size_t(c.w) * c.h + size_t(v / 2) * c.w + u] = col[1]; out[size_t(c.w) * c.h + size_t(v / 2) * c.w + u + 1] = col[2]; }
        }
    return out;
}

}  // namespace drawn
