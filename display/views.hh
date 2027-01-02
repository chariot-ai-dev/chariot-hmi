// views.hh: the rider's pictures as tables. For every output pixel which camera (at most two, blended at a seam), which source
// pixel and what weight is worked out ONCE; a picture is then four memory reads and three multiplications a pixel, on the
// camera's own YCbCr, so that nothing is converted before the JPEG encoder. TO LOOK AT ONLY: nothing measures in it.
//
// Frames: base_footprint (x forward, y left, z above the ground); a camera: x right, y down, z along the axis.
#pragma once
#include <stddef.h>

#include <array>
#include <cstdint>
#include <vector>

#include "chair/picture.hh"

namespace chariot_hmi::display {

struct CameraModel {                      // pose (m, deg; yaw + left, pitch + up, roll right side down) and fisheye lens
    double x = 0, y = 0, z = 1, yaw_deg = 0, pitch_deg = 0, roll_deg = 0;
    double fx = 0, fy = 0, cx = 0, cy = 0, k[4] = {};
    int w = 0, h = 0;                     // the pictures' size the lens is calibrated for
};
using Rig = std::array<CameraModel, 4>;   // fl, fr, rl, rr

struct CameraPicture {                    // NV12 without gaps, or none (px == nullptr): lost, too old or of another size
    const uint8_t* px = nullptr;
    bool full_range = false;
};
using CameraPictures = std::array<CameraPicture, 4>;

struct Image {                            // JPEG's own planes: Y w x h, Cb and Cr (w/2) x (h/2), full range
    int w = 0, h = 0;
    std::vector<uint8_t> y, cb, cr;
    void size(int width, int height) { w = width; h = height; y.resize(size_t(w) * h); cb.resize(size_t(w / 2) * (h / 2)); cr.resize(cb.size()); }
};

// The egg: a metric view from above of the ground, forward up, left left.
struct EggFrame {
    int w = 480, h = 480;
    double half = 3.0;                    // m from the middle to the top edge
    double middle_x = 0.35;               // base_footprint x in the middle of the picture: the chair's middle
    double m_per_px() const { return 2 * half / h; }
    void ground(double u, double v, double& x, double& y) const { x = middle_x + (h * 0.5 - v) * m_per_px(); y = (w * 0.5 - u) * m_per_px(); }
    void pixel(double x, double y, double& u, double& v) const { u = w * 0.5 - y / m_per_px(); v = h * 0.5 - (x - middle_x) / m_per_px(); }
};

class Table {
public:
    // Built on the first picture of a view. w: a multiple of 16; h: even.
    void build_egg(const Rig& rig, const EggFrame& egg);
    void build_view(const Rig& rig, chair::PictureView view, int w, int h);
    bool built() const { return !luma_.empty(); }
    // Which cameras paint any part of this picture.
    uint8_t cameras() const { return cameras_; }
    // A pixel whose camera gives no picture (and no other one sees the same point) is hatched; one no camera ever sees is dark.
    void render(const CameraPictures& pictures, Image& out) const;

    // a point of base_footprint -> the camera's pixel; false: not in its picture. `angle`: off the axis, rad.
    static bool project(const CameraModel& c, const double p[3], double& u, double& v, double& angle);

private:
    struct Tap { uint32_t off[2]; uint8_t fx[2], fy[2], cam[2], w0, spare; };     // cam 4: none; w0: share of the first, 255: all
    struct Chroma { uint32_t off[2]; uint8_t cam[2], w0, spare; };
    template <class Point> void build(const Rig& rig, int w, int h, Point&& point);
    int w_ = 0, h_ = 0;
    std::array<int, 4> stride_{};         // each camera's row length, which the offsets were made with
    std::vector<Tap> luma_;
    std::vector<Chroma> chroma_;
    uint8_t cameras_ = 0;
};

}  // namespace chariot_hmi::display
