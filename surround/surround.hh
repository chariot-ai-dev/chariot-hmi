// The surround view: ONE synthesized image from the chair's cameras. Plain C++, no stack types: a rig and a parameter set give,
// per frame, a coarse MESH of the output (one vertex per `cell` px: per vertex and camera the source pixel and a weight),
// upsampled bilinearly per pixel and blended (winner-take-most). The mesh is cheap enough to rebuild every frame,
// which is what makes the motion-adaptive layouts free; its vertex arrays are an OpenGL ES mesh as they stand.
//
//   LAYOUT   (u, v) -> an eye ray (STRIP: azimuth theta, elevation phi) or a profile point (EGG: theta, s)
//   SURFACE  -> P on an asymmetric bowl around the chair (floor inside R0(theta), a parabolic wall beyond, a
//               vertical cylinder above its cap)
//   SOURCES  P -> per camera (x, y, w): p_i = project_i(R_i^T (P - C_i))
//
// Frame: x forward, y LEFT, z up, origin on the FLOOR below the middle of the drive axle (base_footprint); azimuth theta + left (deg).
// A DISPLAY: not metric beyond the floor inside R0, never a basis for clearance. It does not know how old a picture is: the
// caller must not pass an old one (nullptr = no picture: that camera's part is hatched).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace chariot_hmi::surround {

// A camera lens: a ray in the CAMERA frame (x forward, y left, z up) -> pixel. project() fails only behind the lens
// (or, fisheye, beyond max_rad off axis): the pixel may lie outside the image (the mesh interpolates across it).
struct Lens {
    enum Model { Pinhole, Fisheye } model = Pinhole;
    uint32_t w = 640, h = 480;
    double fx = 0, fy = 0, cx = 0, cy = 0;
    double k[4] = {0, 0, 0, 0};          // OpenCV fisheye D
    double max_rad = 1.15;               // fisheye: the usable half field (66 deg)
    static Lens pinhole(uint32_t w, uint32_t h, double hfov_deg);
    static Lens fisheye(uint32_t w, uint32_t h, double fx, double fy, double cx, double cy, const double d[4]);
    bool project(double x, double y, double z, double& u, double& v) const;
};

struct Camera {
    std::string id;                      // fl, fr, rl, rr
    double x = 0, y = 0, z = 0.9;        // m
    double yaw_deg = 0, pitch_deg = 0, roll_deg = 0;   // yaw + left, pitch + up
    Lens lens;
};

struct Params {
    std::string layout = "egg";          // egg | strip
    uint32_t out_w = 1280, out_h = 720, cell = 12;   // cell: the mesh step (px)
    // SURFACE
    double ox = 0.2;                     // the virtual centre O = (ox, 0, 0) and the eye E = (ox, 0, eye_z)
    double eye_z = 0.9;
    double r0_front = 2.0, r0_side = 1.2, r0_rear = 1.2;   // the floor radius R0(theta), ellipse-like
    double wall_a = 0.10, z_max = 2.5;   // z = a (d - R0)^2 beyond R0 up to z_max; above it a VERTICAL CYLINDER at the cap
                                         // radius (continuous, no jump to a far sphere)
    // SOURCES
    double usable_pinhole = 1.3;         // per lens model: cos falloff of the angle to the axis, 0 here
    double usable_fisheye = 0;           // 0: up to the lens's image edge (the border ramp down-weights)
    double margin_px = 8, ramp_px = 40;  // border ramp: 0 at the margin, 1 from ramp_px inside
    double power = 8;                    // winner-take-most
    double feather_deg = 3;              // the seam feather (logistic scale of the sector bias)
    double sector_floor = 0.3;           // a camera outside its sector keeps this share of its quality
    double seam_front_deg = -20, seam_rear_deg = 180;   // FIXED seams (no motion-dependent move)
    // GHOST, NEVER ERASE: within +-ghost_deg of a seam both cameras are sampled; where
    // they disagree (mean |RGB| difference, low-passed over ghost_blur px) above ghost_t0 .. ghost_t1 they are blended
    // 50 / 50 (an off-surface thing is doubled, half transparent), where they agree winner-take-most stays
    bool ghost = true;
    double ghost_deg = 15, ghost_t0 = 12, ghost_t1 = 30;
    int ghost_blur = 8;
    // STRIP
    double rho = 3, dense_h = 40, dense_e = 50;      // pane density: rho inside +-H, cosine edges E
    double phi_lo = -50, phi_hi = 25;
    bool phi_lo_auto = true;             // the panes' bottom elevation = the lowest one the rig covers at the pane's centre
                                         // (no hatch in the centre column; phi_lo then unused)
    double aspect_keep = 0.5;
    // EGG
    double egg_k = 110, egg_y = 0.28, egg_y_stop = 0.50, egg_y_rev = 0.72, egg_side = 0.10, egg_gamma = 0, egg_n = 8;   // gamma 0: the C1 join
    // MOTION
    bool adaptive = true;
    double look_t = 1.5, look_max = 60, tau = 0.6, still_v = 0.05, still_w = 0.05, still_hold_s = 1.0;
    double rev_on = -0.15, rev_off = 0.15;
    double swap_s = 1.0;                 // the reverse ROLE SWAP: a deliberate eased transition, exempt from max_move_px
    double max_move_px = 7;              // per update: nothing on the screen moves further
    // OVERLAYS
    bool overlays = true;
    bool hatch = true;                   // false: no source = black (the checks)
    int solo = -1;                       // >= 0: only this camera, weight 1 wherever it sees (the seam check)
    std::vector<double> rings{0.5, 1, 2, 4};
    double tick_deg = 30, path_s = 2.0;
    double fp_front = 0, fp_rear = 0, fp_half_w = 0;   // the chair's outline from the drive axle, m: from the generated
                                         // geometry, no default here (all 0: not drawn)
    // the chair's own body and the passenger's legs, which hide the near floor ahead: boxes in the ground
    // frame "x0:x1:y0:y1:z0:z1" ('/'-separated in the params); a camera does not paint P if its ray to P crosses one
    struct BodyBox { double x0, x1, y0, y1, z0, z1; };
    std::vector<BodyBox> body;

    // "key=value,key=value" (the keys above; rings as 0.5/1/2/4) -> "" or the first error
    std::string parse(const std::string& kv);
};

struct Motion { double v = 0, omega = 0; };   // m/s (+ forward), rad/s (+ left)

// Perception and planner overlays: drawn through world_to_px, so they REGISTER with the pixels
// (the picture is not metric beyond R0). All in the rig frame (x forward, y left, z up, origin on the floor).
struct OverlayBox {
    double x = 0, y = 0, z0 = 0, yaw = 0;   // the box's floor centre and heading (rad)
    double hx = 0.3, hy = 0.3, h = 1.7;     // half extents, height
    int cls = 0;                            // 0 other, 1 person, 2 vehicle, 3 mobility
    std::string label;                      // e.g. PERSON (the distance is added)
};
struct OverlayPlan {
    std::vector<std::pair<double, double>> path;   // floor polyline, from the chair outwards
    int state = 0;                                 // 0 go, 1 slow, 2 blocked
    std::vector<std::pair<double, double>> stops;  // stop / hold points on the floor
};
// The passenger's input in the EGG's DEAD ZONE: the chair's footprint, where no
// camera sees, shows the stick (an arrow from the centre), the button (a ring), the command actually driven (a second
// arrow: the ego's v / omega over v_max / w_max), the mode (one word) and one line of reason. No image area is lost.
struct OverlayInput {
    bool on = false;
    double x = 0, y = 0;                  // the stick, -1..1 (x forward, y left)
    bool button = false, estop = false;
    double v_max = 1.5, w_max = 1.0;      // the command arrow's full scale (the wc profile)
    std::string mode;                     // one word, e.g. LOGGED
    std::string reason;                   // one line ("" = none), e.g. the planner's limit
};
struct OverlayLayers { bool objects = true, plan = true, input = true; };

// One output pixel's source: an eye ray or a profile point.
struct Sample {
    bool valid = false;
    bool ray = true;                     // true: (theta, phi) from E; false: (theta, s) along the bowl profile
    double theta = 0, phi = 0, s = 0;    // deg, deg, m
    int part = 0;                        // the pane (STRIP: one); a cell across parts is exact
};

// The layout's free parameters, driven by Motion (all low-passed).
struct ViewState {
    double theta0 = 0, theta0_rear = 180;   // dense centres (deg)
    double swap = 0;                         // the reverse role swap, eased: 0 forward .. 1 reverse (EGG y)
    double egg_y = 0.28, egg_x = 0;          // EGG: the chair's screen position (share from bottom; share of width),
                                             // forward / standstill part (the swap blends toward egg_y_rev)
    double seam_front = -20, seam_rear = 180;
};

class Engine {
public:
    void configure(const std::vector<Camera>& rig, const Params& p);
    const Params& params() const { return p_; }
    // scene-adaptive bowl later: R0 per 5 deg bin, bin 0 centred on theta 0, counter-clockwise
    void set_r0(const std::array<double, 72>& r0) { r0_ = r0; has_r0_ = true; }
    void clear_r0() { has_r0_ = false; }

    // per frame: the motion -> ViewState (dt s; dt <= 0 snaps to the targets), then rebuild the mesh
    void update(const Motion& m, double dt);
    void set_state(const ViewState& s) { st_ = s; build_mesh(); }
    const ViewState& state() const { return st_; }
    // frames[i] = camera i's newest BGR8 image (w*3 bytes per row) or nullptr; out = out_w*out_h*3 BGR
    void render(const std::vector<const uint8_t*>& frames, std::vector<uint8_t>& out) const;
    void draw_overlays(std::vector<uint8_t>& out) const;
    void set_overlays(std::vector<OverlayBox> boxes, OverlayPlan plan, OverlayLayers layers = {}) {
        boxes_ = std::move(boxes); plan_ = std::move(plan); layers_ = layers;
    }
    void set_input(OverlayInput in) { input_ = std::move(in); }
    // a WORLD point X (rig frame) -> where the picture shows it: the camera that PAINTS that direction (the ray C_i -> X
    // meets the bowl at P_i; the camera with the largest weight at its own P_i), P -> screen. On the floor inside R0 the
    // identity (metric). Empty: no camera sees X.
    std::vector<std::pair<double, double>> world_to_px(const double X[3]) const;
    // a SURFACE point P -> screen (the layout's inverse); and the ray C -> D's first exit from the bowl
    std::vector<std::pair<double, double>> surface_to_px(const double P[3]) const;
    bool ray_exit(const double C[3], const double D[3], double P[3]) const;
    struct Timing { double mesh_ms = 0, remap_ms = 0, overlay_ms = 0; };
    mutable Timing timing;

    // the pieces (public for the tests and the tools)
    Sample layout(double u, double v) const;                     // output pixel (centre at +0.5) -> sample
    std::vector<std::pair<double, double>> layout_inverse(const Sample& s) const;   // -> 0 or 1 pixel
    bool surface(const Sample& s, double P[3]) const;            // sample -> P
    bool ray_hit(double theta_deg, double phi_deg, double P[3]) const;
    double r0(double theta_deg) const;
    double wall_arc(double x) const;                             // the wall's arc length from R0 to d = R0 + x
    double wall_x(double arc) const;                             // its inverse
    // a FLOOR point Q -> where it appears: the eye ray through Q on the surface -> output pixels
    std::vector<std::pair<double, double>> floor_to_px(double X, double Y) const;
    // per camera: pixel + weight for P (weights normalised over the cameras; cover = the best raw quality, 0: none)
    struct Src { double x = 0, y = 0, w = 0, q = 0; bool front = false; };
    // the ghost zone at P: the seam's two cameras (both see P) and the zone weight (1 near the seam, 0 beyond ghost_deg)
    bool ghost_zone(const double P[3], const std::vector<Src>& s, int& a, int& b, double& z) const;
    void sources(const double P[3], std::vector<Src>& out, double& cover) const;
    double azimuth(const double P[3]) const;                     // of P from O (deg)
    uint32_t width() const { return p_.out_w; }
    uint32_t height() const { return p_.out_h; }
    double coverage() const;                                     // share of mesh vertices some camera sees
    bool far(const double P[3]) const;                           // on the far sphere (above the wall's cap)
    // the mesh's interpolated source pixel of camera `cam` at output pixel (x, y) (what render samples); false: an
    // exact (per pixel) cell or the camera is not usable across the cell
    bool interp_source(uint32_t x, uint32_t y, int cam, double& sx, double& sy) const;

private:
    struct Axes { double f[3], l[3], u[3]; };
    struct Pane {                                                // a horizontal density table (STRIP)
        double th_l = 0, th_r = 0;                               // azimuth at u = x0 and at u = x0 + w (deg, unwrapped)
        double x0 = 0, w = 0, y0 = 0, h = 0;                     // its rectangle (px)
        double rho = 1, H = 0, E = 0, c = 0;                     // density
        double f0 = 0, vh = 0, k = 0.5, lo_phi = -50, hi_phi = 25;  // vertical map
        std::vector<double> cum;                                 // cumulative density at 0.25 deg steps from th_l
        double dens(double th) const;
        double u_of(double th) const;                            // th inside [th_l, th_r] (unwrapped)
        double th_of(double u) const;
        double f(double th) const { return f0 * (1 - k + k * dens(th) / rho); }
        void build();
    };
    void build_panes();
    void build_mesh();
    void seams();
    double egg_edge(double ax, double ay) const;
    bool cell_exact(const size_t k[4]) const;
    void ghost_pass(std::vector<uint8_t>& out) const;
    double egg_g(double t, double m) const;
    double egg_t(double g, double m) const;
    std::vector<std::pair<double, double>> probes() const;     // screen positions of fixed floor / horizon points

    Params p_;
    std::vector<Camera> rig_;
    std::vector<Axes> ax_;
    std::vector<double> lo_, hi_;                                // each camera's sector (deg, unwrapped)
    int front_seam_ = -1, rear_seam_ = -1;                       // which camera's lo_ is the front / rear seam
    std::vector<int> seam_lo_owner_;                             // per seam: the camera whose lo_ it is
    std::vector<double> seam_base_;
    std::array<double, 72> r0_{};
    bool has_r0_ = false;
    ViewState st_, vel_;                                         // vel_: the low-pass's derivative
    ViewState tgt_;
    bool reverse_ = false; double still_t_ = 0, swap_raw_ = 0;
    struct Seam { int a, b; double ang; };
    std::vector<Seam> seam_list_;
    std::vector<double> usable_;                                 // per camera (rad)
    std::vector<int8_t> mga_, mgb_;                              // [vertex] ghost pair, -1 none
    std::vector<float> mgz_;                                     // [vertex] ghost zone weight
    // the ghost pass's buffers (render is const: scratch)
    mutable std::vector<uint8_t> gA_, gB_;
    mutable std::vector<float> gD_, gZ_, gTmp_, gTmpN_;
    double phi_lo_eff_ = -50;
    double egg_cy() const { return p_.out_h * (1 - (st_.egg_y + (p_.egg_y_rev - st_.egg_y) * st_.swap)); }
    double lowest_covered(double theta) const;
    static ViewState zero_state();
    std::vector<Pane> panes_;
    // the mesh: (gw x gh) vertices, per vertex and camera
    uint32_t gw_ = 0, gh_ = 0;
    std::vector<float> mx_, my_, mw_;                            // [vertex * ncam + cam]
    std::vector<uint8_t> mf_;                                    // front flag
    std::vector<float> mc_;                                      // [vertex] cover
    std::vector<int8_t> mp_;                                     // [vertex] part, -1 none
    Motion motion_;
    std::vector<OverlayBox> boxes_;
    OverlayPlan plan_;
    OverlayLayers layers_;
    OverlayInput input_;
    void draw_world(std::vector<uint8_t>& out) const;
    void draw_input(std::vector<uint8_t>& out) const;
};

// Parse a rig string "id:x,y,z,yaw,pitch;..." into cameras with one pinhole lens.
std::vector<Camera> rig_from_string(const std::string& rig, uint32_t w, uint32_t h, double hfov_deg);

// A tiny 5x7 text (upper case, digits, a few signs) for the mode label.
void draw_text(std::vector<uint8_t>& img, uint32_t w, uint32_t h, int x, int y, const std::string& s, const uint8_t bgr[3],
               int scale = 2);

}  // namespace chariot_hmi::surround
