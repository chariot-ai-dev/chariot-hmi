#include "surround.hh"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>
#include <thread>

namespace chariot_hmi::surround {

namespace {
constexpr double kDeg = M_PI / 180.0;
double wrap180(double a) { a = std::fmod(a + 180.0, 360.0); if (a < 0) a += 360.0; return a - 180.0; }
double wrap360(double a) { a = std::fmod(a, 360.0); return a < 0 ? a + 360.0 : a; }
double clamp01(double x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
double sigm(double x) { return 1.0 / (1.0 + std::exp(-x)); }
double now_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

// ---------------------------------------------------------------------------------------------------- lens
Lens Lens::pinhole(uint32_t w, uint32_t h, double hfov_deg) {
    Lens l; l.model = Pinhole; l.w = w; l.h = h;
    l.fx = l.fy = 0.5 * w / std::tan(0.5 * hfov_deg * kDeg); l.cx = 0.5 * w; l.cy = 0.5 * h;
    return l;
}
Lens Lens::fisheye(uint32_t w, uint32_t h, double fx, double fy, double cx, double cy, const double d[4]) {
    Lens l; l.model = Fisheye; l.w = w; l.h = h; l.fx = fx; l.fy = fy; l.cx = cx; l.cy = cy;
    for (int i = 0; i < 4; ++i) l.k[i] = d[i];
    return l;
}
bool Lens::project(double x, double y, double z, double& u, double& v) const {
    if (model == Pinhole) {
        if (x <= 1e-6) return false;
        u = cx - fx * y / x; v = cy - fy * z / x;
        return true;
    }
    const double X = -y, Y = -z, r = std::hypot(X, Y), th = std::atan2(r, x);   // OpenCV: x right, y down, z fwd
    if (th > max_rad) return false;
    const double t2 = th * th, thd = th * (1 + t2 * (k[0] + t2 * (k[1] + t2 * (k[2] + t2 * k[3]))));
    const double s = r > 1e-12 ? thd / r : 1.0;
    u = fx * X * s + cx; v = fy * Y * s + cy;
    return true;
}

// ---------------------------------------------------------------------------------------------------- params
std::string Params::parse(const std::string& kv) {
    std::map<std::string, double*> d = {
        {"ox", &ox}, {"eye_z", &eye_z}, {"r0_front", &r0_front}, {"r0_side", &r0_side}, {"r0_rear", &r0_rear},
        {"wall_a", &wall_a}, {"z_max", &z_max}, {"usable_pinhole", &usable_pinhole}, {"usable_fisheye", &usable_fisheye}, {"swap_s", &swap_s}, {"ghost_deg", &ghost_deg}, {"ghost_t0", &ghost_t0}, {"ghost_t1", &ghost_t1}, {"margin_px", &margin_px},
        {"ramp_px", &ramp_px}, {"power", &power}, {"feather_deg", &feather_deg}, {"sector_floor", &sector_floor},
        {"seam_front_deg", &seam_front_deg}, {"seam_rear_deg", &seam_rear_deg}, 
        {"rho", &rho}, {"dense_h", &dense_h}, {"dense_e", &dense_e}, {"phi_lo", &phi_lo}, {"phi_hi", &phi_hi},
        {"aspect_keep", &aspect_keep}, {"egg_k", &egg_k}, {"egg_y", &egg_y},
        {"egg_y_stop", &egg_y_stop}, {"egg_y_rev", &egg_y_rev}, {"egg_side", &egg_side}, {"egg_gamma", &egg_gamma}, {"egg_n", &egg_n},
        {"look_t", &look_t}, {"look_max", &look_max}, {"tau", &tau}, {"still_v", &still_v}, {"still_w", &still_w},
        {"still_hold_s", &still_hold_s}, {"rev_on", &rev_on}, {"rev_off", &rev_off}, 
         {"max_move_px", &max_move_px}, {"tick_deg", &tick_deg}, {"path_s", &path_s},
        {"fp_front", &fp_front}, {"fp_rear", &fp_rear}, {"fp_half_w", &fp_half_w}};
    std::stringstream ss(kv);
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (item.find_first_not_of(" \t") == std::string::npos) continue;
        const auto eq = item.find('=');
        if (eq == std::string::npos) return "no '=' in '" + item + "'";
        std::string k = item.substr(0, eq), v = item.substr(eq + 1);
        k.erase(0, k.find_first_not_of(" \t")); k.erase(k.find_last_not_of(" \t") + 1);
        v.erase(0, v.find_first_not_of(" \t")); v.erase(v.find_last_not_of(" \t") + 1);
        char* end = nullptr;
        if (k == "layout") {
            if (v != "egg" && v != "strip") return "layout '" + v + "' (egg | strip)";
            layout = v;
        } else if (k == "adaptive" || k == "overlays" || k == "phi_lo_auto") {
            const bool b = v == "1" || v == "on" || v == "true";
            if (!b && v != "0" && v != "off" && v != "false") return k + " '" + v + "'";
            (k == "adaptive" ? adaptive : k == "overlays" ? overlays : phi_lo_auto) = b;
        } else if (k == "rings") {
            rings.clear();
            std::stringstream rs(v); std::string r;
            while (std::getline(rs, r, '/')) if (!r.empty()) rings.push_back(std::strtod(r.c_str(), nullptr));
        } else if (k == "ghost") {
            ghost = v == "1" || v == "on" || v == "true";
        } else if (k == "ghost_blur") {
            ghost_blur = std::atoi(v.c_str());
        } else if (k == "body") {
            body.clear();
            std::stringstream bs(v); std::string b;
            while (std::getline(bs, b, '/')) {
                BodyBox q;
                if (std::sscanf(b.c_str(), "%lf:%lf:%lf:%lf:%lf:%lf", &q.x0, &q.x1, &q.y0, &q.y1, &q.z0, &q.z1) == 6) body.push_back(q);
                else if (!b.empty()) return "body box '" + b + "' (x0:x1:y0:y1:z0:z1)";
            }
        } else if (k == "hatch") {
            hatch = v == "1" || v == "on" || v == "true";
        } else if (k == "solo") {
            solo = std::atoi(v.c_str());
        } else if (k == "out_w" || k == "out_h" || k == "cell") {
            const long n = std::strtol(v.c_str(), &end, 10);
            if (end == v.c_str() || n <= 0) return k + " '" + v + "'";
            (k == "out_w" ? out_w : k == "out_h" ? out_h : cell) = uint32_t(n);
        } else {
            const auto it = d.find(k);
            if (it == d.end()) return "unknown key '" + k + "'";
            const double x = std::strtod(v.c_str(), &end);
            if (end == v.c_str()) return k + " '" + v + "'";
            *it->second = x;
        }
    }
    return "";
}

std::vector<Camera> rig_from_string(const std::string& rig, uint32_t w, uint32_t h, double hfov_deg) {
    std::vector<Camera> out;
    std::stringstream ss(rig);
    std::string e;
    while (std::getline(ss, e, ';')) {
        const auto k = e.find(':');
        if (k == std::string::npos) continue;
        std::vector<double> v;
        std::stringstream vs(e.substr(k + 1)); std::string n;
        while (std::getline(vs, n, ',')) v.push_back(std::strtod(n.c_str(), nullptr));
        if (v.size() < 5) continue;
        Camera c; c.id = e.substr(0, k); c.x = v[0]; c.y = v[1]; c.z = v[2]; c.yaw_deg = v[3]; c.pitch_deg = v[4];
        c.lens = Lens::pinhole(w, h, hfov_deg);
        out.push_back(c);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------- surface
double Engine::r0(double th) const {
    if (has_r0_) {
        const double b = wrap360(th) / 5.0;
        const int i = int(std::floor(b)) % 72; const double f = b - std::floor(b);
        return r0_[i] * (1 - f) + r0_[(i + 1) % 72] * f;
    }
    const double c = std::cos(th * kDeg), s = std::sin(th * kDeg), rx = c >= 0 ? p_.r0_front : p_.r0_rear;
    return 1.0 / std::sqrt((c / rx) * (c / rx) + (s / p_.r0_side) * (s / p_.r0_side));
}

double Engine::wall_arc(double x) const {
    const double a = p_.wall_a, q = 2 * a * x;
    return 0.5 * x * std::sqrt(1 + q * q) + std::asinh(q) / (4 * a);
}
double Engine::wall_x(double arc) const {
    double x = arc;   // arc >= x: Newton from above converges (arc is convex in x)
    for (int i = 0; i < 30; ++i) {
        const double q = 2 * p_.wall_a * x, f = wall_arc(x) - arc, df = std::sqrt(1 + q * q);
        const double dx = f / df;
        x -= dx;
        if (std::abs(dx) < 1e-9) break;
    }
    return std::max(0.0, x);
}

bool Engine::ray_hit(double th, double phi, double P[3]) const {
    phi = std::clamp(phi, -89.0, 89.0);
    const double ct = std::cos(th * kDeg), st = std::sin(th * kDeg), tp = std::tan(phi * kDeg), R = r0(th);
    const double h = p_.eye_z;
    if (tp < 0) {
        const double d = h / -tp;
        if (d <= R) { P[0] = p_.ox + d * ct; P[1] = d * st; P[2] = 0; return true; }
    }
    const double a = p_.wall_a, c = h + R * tp;   // the ray's height at d = R (>= 0 here)
    const double x = (tp + std::sqrt(std::max(0.0, tp * tp + 4 * a * std::max(0.0, c)))) / (2 * a);
    const double z = a * x * x;
    if (z <= p_.z_max) { P[0] = p_.ox + (R + x) * ct; P[1] = (R + x) * st; P[2] = z; return true; }
    const double dc = R + std::sqrt(p_.z_max / a);   // above the cap: the vertical cylinder through the cap
    P[0] = p_.ox + dc * ct; P[1] = dc * st; P[2] = h + dc * tp;
    return true;
}

bool Engine::far(const double P[3]) const { return P[2] > p_.z_max + 1e-6; }

bool Engine::surface(const Sample& s, double P[3]) const {
    if (!s.valid) return false;
    if (s.ray) return ray_hit(s.theta, s.phi, P);
    const double R = r0(s.theta), ct = std::cos(s.theta * kDeg), st = std::sin(s.theta * kDeg);
    double d = s.s, z = 0;
    const double xc = std::sqrt(p_.z_max / p_.wall_a), smax = R + wall_arc(xc);
    if (s.s > smax) { d = R + xc; z = p_.z_max + (s.s - smax); }   // up the cylinder
    else if (s.s > R) { const double x = wall_x(s.s - R); d = R + x; z = p_.wall_a * x * x; }
    P[0] = p_.ox + d * ct; P[1] = d * st; P[2] = z;
    return true;
}

double Engine::azimuth(const double P[3]) const { return std::atan2(P[1], P[0] - p_.ox) / kDeg; }

// ---------------------------------------------------------------------------------------------------- sources
void Engine::seams() {
    const size_t n = rig_.size();
    lo_.assign(n, -180); hi_.assign(n, 180);
    seam_list_.clear();
    if (n < 2) return;
    std::vector<int> ord(n);
    for (size_t i = 0; i < n; ++i) ord[i] = int(i);
    std::sort(ord.begin(), ord.end(), [&](int a, int b) { return wrap180(rig_[a].yaw_deg) < wrap180(rig_[b].yaw_deg); });
    // the seam between consecutive cameras a -> b (counter-clockwise): the middle, or the front / rear seam's angle
    struct S { int a, b; double start, len, mid; };
    std::vector<S> ss;
    for (size_t j = 0; j < n; ++j) {
        const int a = ord[j], b = ord[(j + 1) % n];
        const double ya = rig_[a].yaw_deg, len = n == 1 ? 360 : wrap360(rig_[b].yaw_deg - ya);
        ss.push_back({a, b, ya, len == 0 ? 360 : len, wrap180(ya + 0.5 * (len == 0 ? 360 : len))});
    }
    int fi = 0, ri = 0;
    for (size_t j = 0; j < ss.size(); ++j) {
        if (std::abs(ss[j].mid) < std::abs(ss[fi].mid)) fi = int(j);
        if (std::abs(wrap180(ss[j].mid - 180)) < std::abs(wrap180(ss[ri].mid - 180))) ri = int(j);
    }
    for (size_t j = 0; j < ss.size(); ++j) {
        const auto& s = ss[j];
        double want = s.mid;
        if (int(j) == fi) want = st_.seam_front;
        else if (int(j) == ri) want = st_.seam_rear;
        double t = wrap360(want - s.start);
        if (t > s.len) t = (t - s.len < 360 - t) ? s.len - 1 : 1;   // outside the arc a -> b: clamp to its ends
        hi_[s.a] = s.start + t;
        lo_[s.b] = rig_[s.b].yaw_deg - (s.len - t);
        seam_list_.push_back({s.a, s.b, wrap180(s.start + t)});
    }
}

bool Engine::ghost_zone(const double P[3], const std::vector<Src>& s, int& a, int& b, double& z) const {
    a = b = -1; z = 0;
    if (!p_.ghost || p_.solo >= 0) return false;
    const double th = azimuth(P);
    double best = 1e9;
    for (const auto& sm : seam_list_) {
        const double d = std::abs(wrap180(th - sm.ang));
        if (d >= p_.ghost_deg || d >= best) continue;
        if (s[sm.a].q <= 0 || s[sm.b].q <= 0) continue;   // only where both cameras see P
        best = d; a = sm.a; b = sm.b;
        const double e = clamp01((p_.ghost_deg - d) / 3.0);   // tapered over the zone's last 3 deg
        z = e * e * (3 - 2 * e);
    }
    return a >= 0;
}

void Engine::sources(const double P[3], std::vector<Src>& out, double& cover) const {
    const size_t n = rig_.size();
    out.assign(n, Src{});
    cover = 0;
    const double th = azimuth(P);
    double sum = 0;
    std::vector<double> sc(n, 0);
    for (size_t i = 0; i < n; ++i) {
        const auto& c = rig_[i];
        const auto& a = ax_[i];
        const double d[3] = {P[0] - c.x, P[1] - c.y, P[2] - c.z};
        const double x = d[0] * a.f[0] + d[1] * a.f[1] + d[2] * a.f[2];
        const double y = d[0] * a.l[0] + d[1] * a.l[1] + d[2] * a.l[2];
        const double z = d[0] * a.u[0] + d[1] * a.u[1] + d[2] * a.u[2];
        const double nn = std::sqrt(x * x + y * y + z * z);
        if (nn < 1e-9 || x < 0.05 * nn) continue;
        if (!p_.body.empty()) {   // the body of the chair or the passenger between the camera and P: this camera cannot paint P
            bool hit = false;
            for (const auto& b : p_.body) {
                double t0 = 0, t1 = 1;
                const double o[3] = {c.x, c.y, c.z}, lo[3] = {b.x0, b.y0, b.z0}, hi[3] = {b.x1, b.y1, b.z1};
                for (int k = 0; k < 3 && t0 <= t1; ++k) {
                    if (std::abs(d[k]) < 1e-12) { if (o[k] < lo[k] || o[k] > hi[k]) t1 = -1; continue; }
                    double ta = (lo[k] - o[k]) / d[k], tb = (hi[k] - o[k]) / d[k];
                    if (ta > tb) std::swap(ta, tb);
                    t0 = std::max(t0, ta); t1 = std::min(t1, tb);
                }
                if (t0 <= t1 && t1 > 1e-6 && t0 < 1 - 1e-6) { hit = true; break; }
            }
            if (hit) continue;
        }
        double u, v;
        if (!c.lens.project(x, y, z, u, v)) continue;
        out[i].x = u; out[i].y = v; out[i].front = true;
        const double ang = std::acos(std::clamp(x / nn, -1.0, 1.0));
        const double ur = usable_[i];
        const double qa = ang < ur ? std::cos(0.5 * M_PI * ang / ur) : 0;
        const double m = p_.margin_px;
        const double edge = std::min({u - m, v - m, c.lens.w - 1 - m - u, c.lens.h - 1 - m - v});
        const double q = qa * clamp01(edge / std::max(1.0, p_.ramp_px - m));
        if (q <= 0) continue;
        out[i].q = q;
        cover = std::max(cover, q);
        const double tu = c.yaw_deg + wrap180(th - c.yaw_deg), F = std::max(0.05, p_.feather_deg);
        const double in = sigm((tu - lo_[i]) / F) * sigm((hi_[i] - tu) / F);
        sc[i] = std::pow(q * (p_.sector_floor + (1 - p_.sector_floor) * in), p_.power);
        sum += sc[i];
    }
    if (p_.solo >= 0) {
        for (size_t i = 0; i < n; ++i) out[i].w = int(i) == p_.solo && sc[i] > 0 ? 1 : 0;
        cover = out[p_.solo < int(n) ? p_.solo : 0].w > 0 ? 1 : 0;
        return;
    }
    if (sum > 0)
        for (size_t i = 0; i < n; ++i) out[i].w = sc[i] / sum;
}

// ---------------------------------------------------------------------------------------------------- layouts
double Engine::Pane::dens(double th) const {
    const double x = std::abs(wrap180(th - c));
    double b = 0;
    if (x <= H) b = 1;
    else if (x < H + E) b = 0.5 * (1 + std::cos(M_PI * (x - H) / E));
    return 1 + (rho - 1) * b;
}
void Engine::Pane::build() {
    const double span = std::abs(th_r - th_l), dir = th_r > th_l ? 1 : -1;
    const int n = std::max(1, int(std::ceil(span / 0.25)));
    cum.assign(n + 1, 0);
    for (int i = 1; i <= n; ++i) cum[i] = cum[i - 1] + dens(th_l + dir * (i - 0.5) * span / n);
    f0 = h / (std::tan(hi_phi * kDeg) - std::tan(lo_phi * kDeg));
    vh = y0 + f0 * std::tan(hi_phi * kDeg);
}
double Engine::Pane::u_of(double th) const {
    const double span = std::abs(th_r - th_l), n = double(cum.size() - 1);
    const double t = std::clamp((th - th_l) / (th_r - th_l), 0.0, 1.0) * n;
    const int i = std::min(int(t), int(n) - 1);
    const double c = cum[i] + (cum[i + 1] - cum[i]) * (t - i);
    (void)span;
    return x0 + w * c / cum.back();
}
double Engine::Pane::th_of(double u) const {
    const double rel = (u - x0) / w, n = double(cum.size() - 1);
    if (rel < 0) return th_l + (th_r - th_l) * rel * cum.back() / ((cum[1] - cum[0]) * n);
    if (rel > 1) return th_r + (th_r - th_l) * (rel - 1) * cum.back() / ((cum.back() - cum[cum.size() - 2]) * n);
    const double target = rel * cum.back();
    const auto it = std::upper_bound(cum.begin(), cum.end(), target);
    int i = int(it - cum.begin()) - 1;
    i = std::clamp(i, 0, int(cum.size()) - 2);
    const double f = (target - cum[i]) / std::max(1e-12, cum[i + 1] - cum[i]);
    return th_l + (th_r - th_l) * (i + f) / double(cum.size() - 1);
}

void Engine::build_panes() {
    panes_.clear();
    const double W = p_.out_w, H = p_.out_h;
    auto mk = [&](double th_l, double th_r, double y0, double h, double rho, double dh, double de, double c, double lo, double hi) {
        Pane q; q.th_l = th_l; q.th_r = th_r; q.x0 = 0; q.w = W; q.y0 = y0; q.h = h;
        q.rho = rho; q.H = dh; q.E = de; q.c = c; q.k = p_.aspect_keep; q.lo_phi = lo; q.hi_phi = hi;
        q.build();
        panes_.push_back(q);
    };
    if (p_.layout == "strip") {
        mk(180, -180, 0, H, p_.rho, p_.dense_h, p_.dense_e, st_.theta0, phi_lo_eff_, p_.phi_hi);
    }
}

// the screen border's distance from the chair's screen point in direction (du, dv) (unit), SMOOTHED: a quadrant
// superellipse through the four border midpoints (exponent egg_n): the rectangle's distance has a kink at each corner
// direction, which folds the wall (the mesh cannot interpolate across a fold); the corners are reached at f <= 1.1
double Engine::egg_edge(double du, double dv) const {
    const double cx = 0.5 * p_.out_w + st_.egg_x * p_.out_w, cy = egg_cy();
    const double a = du >= 0 ? p_.out_w - cx : cx, b = dv >= 0 ? p_.out_h - cy : cy, n = p_.egg_n;
    return 1.0 / std::pow(std::pow(std::abs(du) / a, n) + std::pow(std::abs(dv) / b, n), 1.0 / n);
}

// the wall's share of the screen radius g (0 at R0, 1 at the border) as a function of its share of the profile t:
// g = m t / (1 + (m - 1) t): monotone, g(1) = 1, and g'(0) = m = the floor's own scale, so the floor joins the wall
// without a kink (C1). egg_gamma > 0: the design's g = t^gamma instead (gamma < 1: unbounded magnification at R0).
double Engine::egg_g(double t, double m) const {
    if (p_.egg_gamma > 0) return std::pow(std::max(0.0, t), p_.egg_gamma);
    return m * t / (1 + (m - 1) * t);
}
double Engine::egg_t(double g, double m) const {
    if (p_.egg_gamma > 0) return std::pow(std::max(0.0, g), 1.0 / p_.egg_gamma);
    return g / std::max(1e-9, m - (m - 1) * g);
}

Sample Engine::layout(double u, double v) const {
    Sample s;
    if (p_.layout == "egg") {
        const double cx = 0.5 * p_.out_w + st_.egg_x * p_.out_w, cy = egg_cy();
        const double dx = u - cx, dy = cy - v, rho = std::hypot(dx, dy);
        const double th = rho < 1e-9 ? 0 : std::atan2(-dx, dy) / kDeg;
        const double edge = egg_edge(-std::sin(th * kDeg), -std::cos(th * kDeg));
        const double R = r0(th), kr = std::min(p_.egg_k * R, 0.8 * edge);
        s.ray = false; s.theta = th; s.part = 0;
        if (rho <= kr) s.s = rho / kr * R;
        else {
            const double smax = R + wall_arc(std::sqrt(p_.z_max / p_.wall_a));
            const double f = (rho - kr) / std::max(1e-9, edge - kr);
            if (f > 1.1) return s;
            s.s = R + (smax - R) * egg_t(f, kr / R * (smax - R) / std::max(1e-9, edge - kr));
        }
        s.valid = true;
        return s;
    }
    for (size_t k = 0; k < panes_.size(); ++k) {
        const auto& q = panes_[k];
        if (panes_.size() == 2 ? (k == 0) != (v >= panes_[0].y0) : false) continue;
        const double th = q.th_of(u);
        s.theta = wrap180(th);
        s.phi = std::atan((q.vh - v) / q.f(th)) / kDeg;
        s.ray = true; s.part = int(k); s.valid = true;
        return s;
    }
    return s;
}

std::vector<std::pair<double, double>> Engine::layout_inverse(const Sample& s) const {
    std::vector<std::pair<double, double>> out;
    if (!s.valid) return out;
    if (p_.layout == "egg") {
        const double cx = 0.5 * p_.out_w + st_.egg_x * p_.out_w, cy = egg_cy();
        const double du = -std::sin(s.theta * kDeg), dv = -std::cos(s.theta * kDeg), edge = egg_edge(du, dv);
        const double R = r0(s.theta), kr = std::min(p_.egg_k * R, 0.8 * edge);
        double rho;
        if (s.s <= R) rho = s.s / R * kr;
        else {
            const double smax = R + wall_arc(std::sqrt(p_.z_max / p_.wall_a));
            const double f = egg_g((s.s - R) / (smax - R), kr / R * (smax - R) / std::max(1e-9, edge - kr));
            if (f > 1.1) return out;
            rho = kr + (edge - kr) * f;
        }
        out.emplace_back(cx + rho * du, cy + rho * dv);
        return out;
    }
    for (const auto& q : panes_) {
        const double lo = std::min(q.th_l, q.th_r), hi = std::max(q.th_l, q.th_r);
        double th = s.theta;
        while (th < lo) th += 360;
        while (th - 360 >= lo) th -= 360;
        if (th > hi) continue;
        const double v = q.vh - q.f(th) * std::tan(s.phi * kDeg);
        if (v < q.y0 || v >= q.y0 + q.h) continue;
        out.emplace_back(q.u_of(th), v);
    }
    return out;
}

std::vector<std::pair<double, double>> Engine::floor_to_px(double X, double Y) const {
    const double dx = X - p_.ox, d = std::hypot(dx, Y), th = std::atan2(Y, dx) / kDeg;
    Sample s; s.valid = true; s.theta = th;
    if (p_.layout != "egg") {
        s.ray = true; s.phi = std::atan2(-p_.eye_z, d) / kDeg;
        return layout_inverse(s);
    }
    s.ray = false;
    const double R = r0(th);
    if (d <= R) s.s = d;
    else {
        double P[3];
        ray_hit(th, std::atan2(-p_.eye_z, d) / kDeg, P);
        const double xc = std::sqrt(p_.z_max / p_.wall_a);
        s.s = P[2] > p_.z_max ? R + wall_arc(xc) + (P[2] - p_.z_max) : R + wall_arc(std::hypot(P[0] - p_.ox, P[1]) - R);
    }
    return layout_inverse(s);
}

// ---------------------------------------------------------------------------------------------------- engine
void Engine::configure(const std::vector<Camera>& rig, const Params& p) {
    p_ = p; rig_ = rig;
    if (p_.eye_z <= 0) {
        p_.eye_z = 0;
        for (const auto& c : rig_) p_.eye_z += c.z / std::max<size_t>(1, rig_.size());
    }
    ax_.clear();
    for (const auto& c : rig_) {
        const double y = c.yaw_deg * kDeg, pt = c.pitch_deg * kDeg, r = c.roll_deg * kDeg;
        Axes a{{std::cos(pt) * std::cos(y), std::cos(pt) * std::sin(y), std::sin(pt)},
               {-std::sin(y), std::cos(y), 0},
               {-std::sin(pt) * std::cos(y), -std::sin(pt) * std::sin(y), std::cos(pt)}};
        if (r != 0) {   // roll: turns the image's left / up about the optical axis
            Axes b = a;
            for (int k = 0; k < 3; ++k) {
                b.l[k] = a.l[k] * std::cos(r) - a.u[k] * std::sin(r);
                b.u[k] = a.l[k] * std::sin(r) + a.u[k] * std::cos(r);
            }
            a = b;
        }
        ax_.push_back(a);
    }
    ViewState s;
    s.egg_y = p_.egg_y; s.seam_front = p_.seam_front_deg; s.seam_rear = p_.seam_rear_deg;
    st_ = tgt_ = s; vel_ = zero_state();
    reverse_ = false; still_t_ = 0; swap_raw_ = 0;
    // the usable angle per camera: pinhole from the params; fisheye up to its image edge (the farthest corner, minus the
    // margin) unless usable_fisheye > 0; the lens then projects up to there
    usable_.clear();
    for (auto& c : rig_) {
        if (c.lens.model == Lens::Pinhole) { usable_.push_back(p_.usable_pinhole); continue; }
        const auto& L = c.lens;
        double edge = 0;
        for (double cxp : {p_.margin_px, L.w - p_.margin_px})
            for (double cyp : {p_.margin_px, L.h - p_.margin_px}) {
                const double thd = std::hypot((cxp - L.cx) / L.fx, (cyp - L.cy) / L.fy);
                double t = thd;
                for (int it = 0; it < 50; ++it) {
                    const double t2 = t * t;
                    t = thd / (1 + t2 * (L.k[0] + t2 * (L.k[1] + t2 * (L.k[2] + t2 * L.k[3]))));
                }
                edge = std::max(edge, t);
            }
        c.lens.max_rad = std::max(c.lens.max_rad, edge + 0.02);
        usable_.push_back(p_.usable_fisheye > 0 ? p_.usable_fisheye : edge + 0.01);
    }
    // the panes' bottom: the lowest elevation the rig covers at the pane's centre (computed, not typed)
    seams();
    phi_lo_eff_ = p_.phi_lo_auto ? lowest_covered(0) : p_.phi_lo;
    build_mesh();
}

ViewState Engine::zero_state() {
    ViewState z;
    z.theta0 = z.theta0_rear = z.swap = z.egg_y = z.egg_x = z.seam_front = z.seam_rear = 0;
    return z;
}

double Engine::lowest_covered(double theta) const {
    std::vector<Src> s;
    double cov, P[3];
    for (double phi = -85; phi < 0; phi += 0.25) {
        ray_hit(theta, phi, P);
        sources(P, s, cov);
        if (cov > 0.03) return std::ceil(phi);   // rounded up: the pane's bottom row is covered
    }
    return -45;
}

void Engine::update(const Motion& m, double dt) {
    motion_ = m;
    const bool still = std::abs(m.v) < p_.still_v && std::abs(m.omega) < p_.still_w;
    still_t_ = still ? still_t_ + std::max(0.0, dt) : 0;
    ViewState fwd;
    fwd.egg_y = p_.egg_y; fwd.seam_front = p_.seam_front_deg; fwd.seam_rear = p_.seam_rear_deg;
    if (!p_.adaptive) {
        tgt_ = fwd; reverse_ = false;
    } else if (!still) {
        if (m.v < p_.rev_on) reverse_ = true;
        else if (m.v > p_.rev_off) reverse_ = false;
        // look: the direction of the point reached in look_t on the arc (v, omega), relative to the travel direction
        const double T = p_.look_t, w = m.omega;
        double look;
        if (std::abs(m.v) < p_.still_v) look = (w > 0 ? 1 : -1) * std::min(p_.look_max, std::abs(w) * T / kDeg);
        else {
            const double x = std::abs(w) < 1e-6 ? m.v * T : m.v * std::sin(w * T) / w;
            const double y = std::abs(w) < 1e-6 ? 0 : m.v * (1 - std::cos(w * T)) / w;
            look = m.v >= 0 ? std::atan2(y, x) / kDeg : wrap180(std::atan2(y, x) / kDeg - 180);
        }
        look = std::clamp(look, -p_.look_max, p_.look_max);
        ViewState t = fwd;
        if (reverse_) {
            t.theta0 = 0; t.theta0_rear = 180 + look;
            t.egg_x = look / p_.look_max * p_.egg_side;   // the rear is at the bottom: look > 0 = to the right of 180
        } else {
            t.theta0 = look;
            t.egg_x = look / p_.look_max * p_.egg_side;   // look left -> the chair moves right: more screen to the left
        }
        tgt_ = t;
    } else if (still_t_ >= p_.still_hold_s) {
        tgt_ = fwd; tgt_.egg_y = p_.egg_y_stop; reverse_ = false;
    }
    // the role swap: a deliberate transition, eased in / out over swap_s, not capped
    const double sw_t = reverse_ ? 1.0 : 0.0;
    if (dt <= 0) swap_raw_ = sw_t;
    else swap_raw_ += std::clamp(sw_t - swap_raw_, -dt / std::max(0.05, p_.swap_s), dt / std::max(0.05, p_.swap_s));
    const double swap = swap_raw_ * swap_raw_ * (3 - 2 * swap_raw_);
    if (dt <= 0) { st_ = tgt_; st_.swap = swap; vel_ = zero_state(); }
    else {
        st_.swap = swap;
        const int n = std::max(1, int(std::ceil(dt / (p_.tau / 8))));
        const double h = dt / n, wn = 1.0 / p_.tau;
        auto damp = [&](double& x, double& v, double t) {   // critically damped
            for (int i = 0; i < n; ++i) { const double a = wn * wn * (t - x) - 2 * wn * v; v += a * h; x += v * h; }
        };
        const ViewState s0 = st_, v0 = vel_;
        damp(st_.theta0, vel_.theta0, tgt_.theta0);
        damp(st_.theta0_rear, vel_.theta0_rear, tgt_.theta0_rear);
        damp(st_.egg_y, vel_.egg_y, tgt_.egg_y);
        damp(st_.egg_x, vel_.egg_x, tgt_.egg_x);
        st_.seam_front = p_.seam_front_deg; st_.seam_rear = p_.seam_rear_deg;   // fixed seams
        // the CONTINUOUS adaptation moves nothing on the screen more than max_move_px per update (probe
        // points on the floor and the horizon, measured at the new swap value); a larger step is shortened
        if (p_.max_move_px > 0) {
            const ViewState s1 = st_, v1 = vel_;
            st_ = s0; build_panes();
            const auto a = probes();
            static constexpr double ViewState::*kF[] = {&ViewState::theta0, &ViewState::theta0_rear, &ViewState::egg_y,
                                                        &ViewState::egg_x, &ViewState::seam_front, &ViewState::seam_rear};
            double f = 1;
            for (int it = 0; it < 4; ++it) {
                for (auto mp : kF) { st_.*mp = s0.*mp + f * (s1.*mp - s0.*mp); vel_.*mp = v0.*mp + f * (v1.*mp - v0.*mp); }
                build_panes();
                const auto b = probes();
                double mv = 0;
                for (size_t i = 0; i < a.size() && i < b.size(); ++i)
                    if (std::isfinite(a[i].first) && std::isfinite(b[i].first))
                        mv = std::max(mv, std::hypot(a[i].first - b[i].first, a[i].second - b[i].second));
                if (mv <= p_.max_move_px) break;
                f *= 0.95 * p_.max_move_px / mv;
            }
        }
    }
    build_mesh();
}

void Engine::build_mesh() {
    const double t0 = now_ms();
    seams();
    build_panes();
    const uint32_t c = std::max<uint32_t>(2, p_.cell);
    gw_ = (p_.out_w + c - 1) / c + 1; gh_ = (p_.out_h + c - 1) / c + 1;
    const size_t n = rig_.size(), nv = size_t(gw_) * gh_;
    mx_.assign(nv * n, 0); my_.assign(nv * n, 0); mw_.assign(nv * n, 0); mf_.assign(nv * n, 0);
    mc_.assign(nv, 0); mp_.assign(nv, -1);
    mga_.assign(nv, -1); mgb_.assign(nv, -1); mgz_.assign(nv, 0);
    std::vector<Src> src;
    for (uint32_t gy = 0; gy < gh_; ++gy)
        for (uint32_t gx = 0; gx < gw_; ++gx) {
            const size_t k = size_t(gy) * gw_ + gx;
            // the last row / column: evaluated just inside the image (the pane test is half-open)
            const Sample s = layout(gx * c + 0.5, gy * c + 0.5);
            double P[3];
            if (!surface(s, P)) continue;
            mp_[k] = int8_t(s.part * 2 + (far(P) ? 1 : 0));   // a cell across a pane boundary or the cap (a kink) is exact
            double cov;
            sources(P, src, cov);
            mc_[k] = float(cov);
            int ga, gb; double gz;
            if (ghost_zone(P, src, ga, gb, gz)) { mga_[k] = int8_t(ga); mgb_[k] = int8_t(gb); mgz_[k] = float(gz); }
            for (size_t i = 0; i < n; ++i) {
                mx_[k * n + i] = float(src[i].x); my_[k * n + i] = float(src[i].y);
                mw_[k * n + i] = float(src[i].w); mf_[k * n + i] = src[i].front;
            }
        }
    timing.mesh_ms = now_ms() - t0;
}

std::vector<std::pair<double, double>> Engine::probes() const {
    std::vector<std::pair<double, double>> o;
    const double nan = std::nan("");
    for (double r : {0.8, 1.5, 3.0, 6.0})
        for (int a = 0; a < 360; a += 30) {
            const auto px = floor_to_px(p_.ox + r * std::cos(a * kDeg), r * std::sin(a * kDeg));
            o.push_back(px.empty() ? std::make_pair(nan, nan) : px[0]);
        }
    if (p_.layout != "egg")
        for (int a = -180; a < 180; a += 30) {
            Sample s; s.valid = true; s.theta = a; s.phi = 10;
            const auto px = layout_inverse(s);
            o.push_back(px.empty() ? std::make_pair(nan, nan) : px[0]);
        }
    return o;
}

bool Engine::cell_exact(const size_t k[4]) const {
    return mp_[k[0]] < 0 || mp_[k[0]] != mp_[k[1]] || mp_[k[0]] != mp_[k[2]] || mp_[k[0]] != mp_[k[3]];
}

bool Engine::interp_source(uint32_t x, uint32_t y, int cam, double& sx, double& sy) const {
    const uint32_t c = std::max<uint32_t>(2, p_.cell), gx = x / c, gy = y / c, n = uint32_t(rig_.size());
    if (gx + 1 >= gw_ || gy + 1 >= gh_ || cam < 0 || uint32_t(cam) >= n) return false;
    const size_t k[4] = {size_t(gy) * gw_ + gx, size_t(gy) * gw_ + gx + 1, size_t(gy + 1) * gw_ + gx, size_t(gy + 1) * gw_ + gx + 1};
    if (cell_exact(k)) return false;
    for (int j = 0; j < 4; ++j) if (!mf_[k[j] * n + cam]) return false;
    const double fx = double(x - gx * c) / c, fy = double(y - gy * c) / c;
    const double b[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
    sx = sy = 0;
    for (int j = 0; j < 4; ++j) { sx += b[j] * mx_[k[j] * n + cam]; sy += b[j] * my_[k[j] * n + cam]; }
    return true;
}

double Engine::coverage() const {
    size_t a = 0;
    for (float c : mc_) a += c > 0;
    return mc_.empty() ? 0 : double(a) / mc_.size();
}

namespace {
// (x, y): continuous image coordinates (pixel i covers [i, i + 1): its centre at i + 0.5; the lens's cx = w / 2 is the
// image centre in the same convention)
inline void sample_bgr(const uint8_t* img, uint32_t w, uint32_t h, double x, double y, double out[3]) {
    x -= 0.5; y -= 0.5;
    x = std::clamp(x, 0.0, w - 1.001); y = std::clamp(y, 0.0, h - 1.001);
    const int ix = int(x), iy = int(y);
    const double fx = x - ix, fy = y - iy;
    const uint8_t* p = img + (size_t(iy) * w + ix) * 3;
    const uint8_t* q = p + size_t(w) * 3;
    for (int k = 0; k < 3; ++k)
        out[k] = (p[k] * (1 - fx) + p[k + 3] * fx) * (1 - fy) + (q[k] * (1 - fx) + q[k + 3] * fx) * fy;
}
inline void hatch(uint8_t* o, uint32_t x, uint32_t y, double a, const double c[3], bool on = true) {
    const double g = !on ? 0 : ((x + y) / 6) % 2 ? 70 : 38;
    for (int k = 0; k < 3; ++k) o[k] = uint8_t(std::lround(a * c[k] + (1 - a) * g));
}
}  // namespace

void Engine::render(const std::vector<const uint8_t*>& frames, std::vector<uint8_t>& out) const {
    const double t0 = now_ms();
    const uint32_t W = p_.out_w, H = p_.out_h, c = std::max<uint32_t>(2, p_.cell);
    out.resize(size_t(W) * H * 3);
    const size_t n = rig_.size();
    auto have = [&](size_t i) { return i < frames.size() && frames[i]; };
    const bool ghost = p_.ghost && p_.solo < 0;
    if (ghost) {
        gA_.assign(size_t(W) * H * 3, 0); gB_.assign(size_t(W) * H * 3, 0);
        gD_.assign(size_t(W) * H, 0); gZ_.assign(size_t(W) * H, 0);
    }
    auto rows = [&](uint32_t gy0, uint32_t gy1) {
        std::vector<Src> src;
        std::vector<int> act;
        for (uint32_t gy = gy0; gy < gy1; ++gy)
            for (uint32_t gx = 0; gx + 1 < gw_; ++gx) {
                const size_t k[4] = {size_t(gy) * gw_ + gx, size_t(gy) * gw_ + gx + 1, size_t(gy + 1) * gw_ + gx,
                                     size_t(gy + 1) * gw_ + gx + 1};
                const bool exact = cell_exact(k);
                // the cell's ghost pair: one pair (or none) at its corners, both cameras usable across the cell
                int ga = -1, gb = -1;
                if (ghost && !exact) {
                    for (int j = 0; j < 4; ++j)
                        if (mga_[k[j]] >= 0) {
                            if (ga < 0) { ga = mga_[k[j]]; gb = mgb_[k[j]]; }
                            else if (ga != mga_[k[j]] || gb != mgb_[k[j]]) { ga = -2; break; }
                        }
                    if (ga >= 0 && (!have(ga) || !have(gb))) ga = -1;
                    for (int j = 0; ga >= 0 && j < 4; ++j)
                        if (!mf_[k[j] * n + ga] || !mf_[k[j] * n + gb]) ga = -1;
                    if (ga < 0) gb = -1;
                }
                act.clear();
                if (!exact)
                    for (size_t i = 0; i < n; ++i) {
                        if (!have(i)) continue;
                        bool f = true; float wm = 0;
                        for (int j = 0; j < 4; ++j) { f = f && mf_[k[j] * n + i]; wm = std::max(wm, mw_[k[j] * n + i]); }
                        if (f && wm > 1e-4f) act.push_back(int(i));
                    }
                const uint32_t x0 = gx * c, y0 = gy * c, x1 = std::min(W, x0 + c), y1 = std::min(H, y0 + c);
                for (uint32_t y = y0; y < y1; ++y) {
                    const double fy = double(y - y0) / c;
                    uint8_t* o = &out[(size_t(y) * W + x0) * 3];
                    for (uint32_t x = x0; x < x1; ++x, o += 3) {
                        double acc[3] = {0, 0, 0}, ws = 0, cov;
                        if (exact) {   // a pane boundary inside the cell: per pixel
                            const Sample s = layout(x + 0.5, y + 0.5);
                            double P[3];
                            if (!surface(s, P)) { hatch(o, x, y, 0, acc, p_.hatch); continue; }
                            sources(P, src, cov);
                            int ea, eb; double ez;
                            if (ghost && ghost_zone(P, src, ea, eb, ez) && have(ea) && have(eb)) {
                                const size_t pi = size_t(y) * W + x;
                                double pa[3], pb[3];
                                sample_bgr(frames[ea], rig_[ea].lens.w, rig_[ea].lens.h, src[ea].x, src[ea].y, pa);
                                sample_bgr(frames[eb], rig_[eb].lens.w, rig_[eb].lens.h, src[eb].x, src[eb].y, pb);
                                for (int q = 0; q < 3; ++q) { gA_[pi * 3 + q] = uint8_t(pa[q] + 0.5); gB_[pi * 3 + q] = uint8_t(pb[q] + 0.5); }
                                gD_[pi] = float((std::abs(pa[0] - pb[0]) + std::abs(pa[1] - pb[1]) + std::abs(pa[2] - pb[2])) / 3);
                                gZ_[pi] = float(ez);
                            }
                            for (size_t i = 0; i < n; ++i) {
                                if (src[i].w <= 0 || !have(i)) continue;
                                double px[3];
                                sample_bgr(frames[i], rig_[i].lens.w, rig_[i].lens.h, src[i].x, src[i].y, px);
                                for (int q = 0; q < 3; ++q) acc[q] += src[i].w * px[q];
                                ws += src[i].w;
                            }
                        } else {
                            const double fx = double(x - x0) / c;
                            const double b[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
                            cov = b[0] * mc_[k[0]] + b[1] * mc_[k[1]] + b[2] * mc_[k[2]] + b[3] * mc_[k[3]];
                            if (ga >= 0) {
                                const double z = b[0] * mgz_[k[0]] + b[1] * mgz_[k[1]] + b[2] * mgz_[k[2]] + b[3] * mgz_[k[3]];
                                if (z > 0) {
                                    double pc[2][3];
                                    const int gc[2] = {ga, gb};
                                    for (int e = 0; e < 2; ++e) {
                                        double sx = 0, sy = 0;
                                        for (int j = 0; j < 4; ++j) { const size_t m = k[j] * n + gc[e]; sx += b[j] * mx_[m]; sy += b[j] * my_[m]; }
                                        sample_bgr(frames[gc[e]], rig_[gc[e]].lens.w, rig_[gc[e]].lens.h, sx, sy, pc[e]);
                                    }
                                    const size_t pi = size_t(y) * W + x;
                                    for (int q = 0; q < 3; ++q) { gA_[pi * 3 + q] = uint8_t(pc[0][q] + 0.5); gB_[pi * 3 + q] = uint8_t(pc[1][q] + 0.5); }
                                    gD_[pi] = float((std::abs(pc[0][0] - pc[1][0]) + std::abs(pc[0][1] - pc[1][1]) + std::abs(pc[0][2] - pc[1][2])) / 3);
                                    gZ_[pi] = float(z);
                                }
                            }
                            for (int i : act) {
                                double sx = 0, sy = 0, sw = 0;
                                for (int j = 0; j < 4; ++j) {
                                    const size_t m = k[j] * n + i;
                                    sx += b[j] * mx_[m]; sy += b[j] * my_[m]; sw += b[j] * mw_[m];
                                }
                                if (sw <= 1e-6) continue;
                                double px[3];
                                sample_bgr(frames[i], rig_[i].lens.w, rig_[i].lens.h, sx, sy, px);
                                for (int q = 0; q < 3; ++q) acc[q] += sw * px[q];
                                ws += sw;
                            }
                        }
                        if (ws <= 1e-9) { hatch(o, x, y, 0, acc, p_.hatch); continue; }
                        for (int q = 0; q < 3; ++q) acc[q] /= ws;
                        hatch(o, x, y, p_.hatch ? clamp01(cov / 0.03) : 1.0, acc, p_.hatch);
                    }
                }
            }
    };
    const uint32_t cells = gh_ - 1;
    const uint32_t nt = std::clamp<uint32_t>(std::thread::hardware_concurrency(), 1, 8);
    std::vector<std::thread> th;
    for (uint32_t t = 0; t < nt; ++t) {
        const uint32_t a = cells * t / nt, b = cells * (t + 1) / nt;
        if (a < b) th.emplace_back(rows, a, b);
    }
    for (auto& t : th) t.join();
    if (ghost) ghost_pass(out);
    timing.remap_ms = now_ms() - t0;
    if (p_.overlays) draw_overlays(out);
}

// GHOST, NEVER ERASE: the cameras' difference inside the zones, low-passed (a normalised box over ghost_blur px, zone
// pixels only, so texture noise and the zone edge do not trigger), -> alpha (ghost_t0 .. ghost_t1, times the zone
// weight) -> out = (1 - alpha) winner + alpha (A + B) / 2
void Engine::ghost_pass(std::vector<uint8_t>& out) const {
    const uint32_t W = p_.out_w, H = p_.out_h;
    const int r = std::max(1, p_.ghost_blur / 2);
    gTmp_.assign(size_t(W) * H, 0); gTmpN_.assign(size_t(W) * H, 0);
    for (uint32_t y = 0; y < H; ++y) {   // horizontal running sums
        const float* d = &gD_[size_t(y) * W]; const float* z = &gZ_[size_t(y) * W];
        double s = 0, c = 0;
        for (int x = -r; x < int(W); ++x) {
            const int xa = x + r, xr = x - r - 1;
            if (xa < int(W) && z[xa] > 0) { s += d[xa]; c += 1; }
            if (xr >= 0 && z[xr] > 0) { s -= d[xr]; c -= 1; }
            if (x >= 0) { gTmp_[size_t(y) * W + x] = float(s); gTmpN_[size_t(y) * W + x] = float(c); }
        }
    }
    const double t0 = p_.ghost_t0, t1 = std::max(p_.ghost_t0 + 1, p_.ghost_t1);
    for (uint32_t x = 0; x < W; ++x) {   // vertical running sums -> alpha -> blend
        double s = 0, c = 0;
        for (int y = -r; y < int(H); ++y) {
            const int ya = y + r, yr = y - r - 1;
            if (ya < int(H)) { s += gTmp_[size_t(ya) * W + x]; c += gTmpN_[size_t(ya) * W + x]; }
            if (yr >= 0) { s -= gTmp_[size_t(yr) * W + x]; c -= gTmpN_[size_t(yr) * W + x]; }
            if (y < 0) continue;
            const size_t pi = size_t(y) * W + x;
            if (gZ_[pi] <= 0 || c < 0.5) continue;
            const double e = clamp01((s / c - t0) / (t1 - t0));
            const double a = e * e * (3 - 2 * e) * gZ_[pi];   // smoothstep x the zone weight: 0 .. 1
            if (a <= 0) continue;
            uint8_t* o = &out[pi * 3];
            for (int q = 0; q < 3; ++q)
                o[q] = uint8_t(std::lround((1 - a) * o[q] + a * 0.5 * (gA_[pi * 3 + q] + gB_[pi * 3 + q])));
        }
    }
}

// ---------------------------------------------------------------------------------------------------- overlays
namespace {
void dot(std::vector<uint8_t>& img, uint32_t w, uint32_t h, long x, long y, const uint8_t c[3]) {
    if (x < 0 || y < 0 || x >= long(w) || y >= long(h)) return;
    uint8_t* p = &img[(size_t(y) * w + x) * 3];
    p[0] = c[0]; p[1] = c[1]; p[2] = c[2];
}
void seg(std::vector<uint8_t>& img, uint32_t w, uint32_t h, double x0, double y0, double x1, double y1, const uint8_t c[3]) {
    const int n = std::max(1, int(std::ceil(std::max(std::abs(x1 - x0), std::abs(y1 - y0)))));
    for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n, x = x0 + t * (x1 - x0), y = y0 + t * (y1 - y0);
        for (int d = 0; d < 4; ++d) dot(img, w, h, std::lround(x - 0.5) + (d & 1), std::lround(y - 0.5) + (d >> 1), c);
    }
}
}  // namespace

void Engine::draw_overlays(std::vector<uint8_t>& out) const {
    const double t0 = now_ms();
    const uint32_t W = p_.out_w, H = p_.out_h;
    // a floor polyline through the mapping: consecutive points joined where their images are close
    auto poly = [&](const std::vector<std::pair<double, double>>& pts, const uint8_t c[3]) {
        std::vector<std::pair<double, double>> prev;
        for (const auto& [X, Y] : pts) {
            const auto cur = floor_to_px(X, Y);
            for (const auto& q : cur) {
                double best = 1e9; std::pair<double, double> bp;
                for (const auto& p : prev) {
                    const double d = std::hypot(p.first - q.first, p.second - q.second);
                    if (d < best) { best = d; bp = p; }
                }
                if (best < 40) seg(out, W, H, bp.first, bp.second, q.first, q.second, c);
            }
            prev = cur;
        }
    };
    auto densify = [](std::vector<std::pair<double, double>> pts, bool closed) {
        std::vector<std::pair<double, double>> o;
        if (closed && !pts.empty()) pts.push_back(pts.front());
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const int n = std::max(1, int(std::hypot(pts[i + 1].first - pts[i].first, pts[i + 1].second - pts[i].second) / 0.02));
            for (int k = 0; k < n; ++k)
                o.emplace_back(pts[i].first + (pts[i + 1].first - pts[i].first) * k / n,
                               pts[i].second + (pts[i + 1].second - pts[i].second) * k / n);
        }
        if (!pts.empty()) o.push_back(pts.back());
        return o;
    };
    static const uint8_t ring[3] = {210, 210, 210}, fp[3] = {0, 170, 255}, path[3] = {60, 230, 60},
                         lab[3] = {255, 255, 255};
    for (double r : p_.rings) {
        std::vector<std::pair<double, double>> c;
        for (int k = 0; k <= 720; ++k) c.emplace_back(p_.ox + r * std::cos(k * 0.5 * kDeg), r * std::sin(k * 0.5 * kDeg));
        poly(c, ring);
    }
    if (p_.tick_deg > 0)
        for (double a = 0; a < 360 - 1e-9; a += p_.tick_deg) {
            const double r0t = 1.8, r1t = 2.2;
            poly(densify({{p_.ox + r0t * std::cos(a * kDeg), r0t * std::sin(a * kDeg)},
                          {p_.ox + r1t * std::cos(a * kDeg), r1t * std::sin(a * kDeg)}}, false), ring);
        }
    const bool outline = p_.fp_half_w > 0 && p_.fp_front + p_.fp_rear > 0;
    if (outline && p_.layout == "egg")
        poly(densify({{p_.fp_front, p_.fp_half_w}, {p_.fp_front, -p_.fp_half_w}, {-p_.fp_rear, -p_.fp_half_w},
                      {-p_.fp_rear, p_.fp_half_w}}, true), fp);
    else if (outline)
        poly(densify({{p_.fp_front, p_.fp_half_w}, {p_.fp_front, -p_.fp_half_w}}, false), fp);
    // the predicted swept path: the footprint's leading corners along the arc (v, omega) for path_s
    if (!(layers_.plan && plan_.path.size() >= 2) && (std::abs(motion_.v) >= p_.still_v || std::abs(motion_.omega) >= p_.still_w)) {
        const double xc = motion_.v >= 0 ? p_.fp_front : -p_.fp_rear;
        for (double yc : {p_.fp_half_w, -p_.fp_half_w}) {
            std::vector<std::pair<double, double>> c;
            for (int k = 0; k <= 100; ++k) {
                const double t = p_.path_s * k / 100, psi = motion_.omega * t;
                const double bx = std::abs(motion_.omega) < 1e-6 ? motion_.v * t : motion_.v * std::sin(psi) / motion_.omega;
                const double by = std::abs(motion_.omega) < 1e-6 ? 0 : motion_.v * (1 - std::cos(psi)) / motion_.omega;
                c.emplace_back(bx + xc * std::cos(psi) - yc * std::sin(psi), by + xc * std::sin(psi) + yc * std::cos(psi));
            }
            poly(c, path);
        }
    }
    draw_world(out);
    if (layers_.input && input_.on) draw_input(out);
    std::string label = p_.layout == "egg" ? "EGG" : "STRIP";
    label += p_.adaptive ? " ADAPTIVE ON" : " ADAPTIVE OFF";
    draw_text(out, W, H, 10, int(H) - 24, label, lab, 2);
    timing.overlay_ms = now_ms() - t0;
}

// the dead zone : on the floor inside the footprint, so metric and unoccluded
void Engine::draw_input(std::vector<uint8_t>& out) const {
    const uint32_t W = p_.out_w, H = p_.out_h;
    const double cx = 0.5 * (p_.fp_front - p_.fp_rear), lx = 0.45 * (p_.fp_front + p_.fp_rear), ly = 0.9 * p_.fp_half_w;
    const auto px = [&](double X, double Y, double& u, double& v) {
        const auto q = floor_to_px(X, Y);
        if (q.empty()) return false;
        u = q[0].first; v = q[0].second;
        return true;
    };
    double u0, v0;
    if (!px(cx, 0, u0, v0)) return;
    auto arrow = [&](double ax, double ay, const uint8_t c[3]) {
        const double n = std::hypot(ax, ay);
        if (n < 0.02) return;
        double u1, v1;
        if (!px(cx + ax * lx, ay * ly, u1, v1)) return;
        for (int d = -1; d <= 1; ++d) seg(out, W, H, u0 + d, v0, u1 + d, v1, c);   // 3 px wide
        const double a = std::atan2(v1 - v0, u1 - u0), hl = 10;
        for (double b : {a + 2.6, a - 2.6}) seg(out, W, H, u1, v1, u1 + hl * std::cos(b), v1 + hl * std::sin(b), c);
    };
    static const uint8_t stick[3] = {0, 220, 255}, cmd[3] = {255, 160, 40}, btn[3] = {255, 60, 255}, stop[3] = {40, 40, 255},
                         txt[3] = {255, 255, 255};
    if (input_.button || input_.estop) {   // the ring: the button held (magenta), the estop (red, doubled)
        const double r = 0.6 * std::min(lx, ly);
        for (int k = 0; k < 72; ++k) {
            double ua, va, ub, vb;
            if (px(cx + r * std::cos(k * 5 * kDeg), r * std::sin(k * 5 * kDeg), ua, va) &&
                px(cx + r * std::cos((k + 1) * 5 * kDeg), r * std::sin((k + 1) * 5 * kDeg), ub, vb))
                for (int d = 0; d <= (input_.estop ? 2 : 0); ++d) seg(out, W, H, ua, va + d, ub, vb + d, input_.estop ? stop : btn);
        }
    }
    arrow(input_.x, input_.y, stick);
    const double wv = input_.w_max > 0 ? motion_.omega / input_.w_max : 0, vv = input_.v_max > 0 ? motion_.v / input_.v_max : 0;
    arrow(std::clamp(vv, -1.0, 1.0), std::clamp(wv, -1.0, 1.0), cmd);
    std::string m = input_.estop ? "ESTOP" : input_.mode;
    for (auto& ch : m) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    if (!m.empty()) draw_text(out, W, H, int(u0) - 6 * int(m.size()), int(v0) + 8, m, txt, 2);
    if (!input_.reason.empty()) {
        std::string r = input_.reason.substr(0, 40);
        for (auto& ch : r) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        draw_text(out, W, H, int(u0) - 3 * int(r.size()), int(v0) + 26, r, txt, 1);
    }
}

// ---------------------------------------------------------------------------------------------------- world overlays
bool Engine::ray_exit(const double C[3], const double D[3], double P[3]) const {
    const double n = std::sqrt(D[0] * D[0] + D[1] * D[1] + D[2] * D[2]);
    if (n < 1e-9) return false;
    const double d[3] = {D[0] / n, D[1] / n, D[2] / n};
    const double xc = std::sqrt(p_.z_max / p_.wall_a);
    auto inside = [&](double t) {
        const double x = C[0] + t * d[0] - p_.ox, y = C[1] + t * d[1], z = C[2] + t * d[2];
        if (z < 0) return false;
        const double r = std::hypot(x, y), R = r0(std::atan2(y, x) / kDeg);
        if (r <= R) return true;
        if (r > R + xc) return false;
        return z >= p_.wall_a * (r - R) * (r - R);
    };
    // the floor first (inside R0 the ray cannot have left through the wall: its distance from O is convex in t)
    if (d[2] < -1e-9) {
        const double t = -C[2] / d[2], x = C[0] + t * d[0] - p_.ox, y = C[1] + t * d[1];
        if (std::hypot(x, y) <= r0(std::atan2(y, x) / kDeg)) { P[0] = C[0] + t * d[0]; P[1] = C[1] + t * d[1]; P[2] = 0; return true; }
    }
    double t0 = 0, t1 = -1;
    for (double t = 0.25; t < 60; t += 0.25) { if (!inside(t)) { t1 = t; break; } t0 = t; }
    if (t1 < 0) return false;
    for (int i = 0; i < 24; ++i) { const double m = 0.5 * (t0 + t1); (inside(m) ? t0 : t1) = m; }
    for (int k = 0; k < 3; ++k) P[k] = C[k] + t0 * d[k];
    return true;
}

std::vector<std::pair<double, double>> Engine::surface_to_px(const double P[3]) const {
    Sample s; s.valid = true; s.theta = azimuth(P);
    const double d = std::hypot(P[0] - p_.ox, P[1]), R = r0(s.theta), xc = std::sqrt(p_.z_max / p_.wall_a);
    if (p_.layout == "egg") {
        s.ray = false;
        if (d <= R + 1e-6 && P[2] < 1e-3) s.s = d;
        else if (P[2] <= p_.z_max) s.s = R + wall_arc(std::max(0.0, d - R));
        else s.s = R + wall_arc(xc) + (P[2] - p_.z_max);
    } else {
        s.ray = true; s.phi = std::atan2(P[2] - p_.eye_z, d) / kDeg;
    }
    return layout_inverse(s);
}

std::vector<std::pair<double, double>> Engine::world_to_px(const double X[3]) const {
    std::vector<Src> s, s2;
    double cov;
    sources(X, s, cov);   // which cameras see X at all (q > 0)
    // every camera that sees X: its ray's hit P_i on the bowl. P_i SHOWS X if camera i paints it there: as the winner
    // (weight >= 0.25) or as one half of a ghost (P_i in a ghost zone of camera i's seam). Near a seam an off-surface X is
    // shown twice (both ghost halves) or, with the ghost off, nowhere: all showing positions are returned, the strongest
    // first; if none shows X, the best by weight (the overlay then marks where X would be).
    struct Cand { double w; bool shows; std::vector<std::pair<double, double>> px; };
    std::vector<Cand> cs;
    for (size_t i = 0; i < rig_.size(); ++i) {
        if (s[i].q <= 0) continue;
        const double C[3] = {rig_[i].x, rig_[i].y, rig_[i].z}, D[3] = {X[0] - C[0], X[1] - C[1], X[2] - C[2]};
        double P[3];
        if (!ray_exit(C, D, P)) continue;
        sources(P, s2, cov);
        int ga, gb; double gz;
        const bool ghost = ghost_zone(P, s2, ga, gb, gz) && gz > 0.5 && (ga == int(i) || gb == int(i));
        cs.push_back({s2[i].w, s2[i].w >= 0.25 || ghost, surface_to_px(P)});
    }
    if (cs.empty()) return {};
    std::sort(cs.begin(), cs.end(), [](const Cand& a, const Cand& b) { return a.shows != b.shows ? a.shows : a.w > b.w; });
    std::vector<std::pair<double, double>> out;
    for (const auto& c : cs)
        if (c.shows || out.empty()) out.insert(out.end(), c.px.begin(), c.px.end());
    return out;
}

namespace {
const uint8_t* cls_colour(int c) {   // BGR: person red, vehicle orange, mobility green, other magenta
    static const uint8_t k[4][3] = {{220, 60, 220}, {40, 40, 240}, {0, 150, 255}, {60, 220, 60}};
    return k[c >= 0 && c < 4 ? c : 0];
}
}  // namespace

void Engine::draw_world(std::vector<uint8_t>& out) const {
    const uint32_t W = p_.out_w, H = p_.out_h;
    // a polyline of world points: consecutive points joined where their images are close (a jump = a seam / pane)
    auto poly = [&](const std::vector<std::array<double, 3>>& pts, const uint8_t c[3], bool thick) {
        std::vector<std::pair<double, double>> prev;
        for (const auto& X : pts) {
            const auto cur = world_to_px(X.data());
            for (const auto& q : cur)
                for (const auto& p : prev)
                    if (std::hypot(p.first - q.first, p.second - q.second) < 40) {
                        seg(out, W, H, p.first, p.second, q.first, q.second, c);
                        if (thick) seg(out, W, H, p.first + 1, p.second, q.first + 1, q.second, c);
                    }
            prev = cur;
        }
    };
    auto dense = [](std::array<double, 3> a, std::array<double, 3> b, double step) {
        std::vector<std::array<double, 3>> o;
        const int n = std::max(1, int(std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) / step));
        for (int k = 0; k <= n; ++k) o.push_back({a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n, a[2] + (b[2] - a[2]) * k / n});
        return o;
    };
    if (layers_.objects)
        for (const auto& b : boxes_) {
            const double c = std::cos(b.yaw), s = std::sin(b.yaw);
            std::array<double, 3> f[4], t[4];
            const double sx[4] = {1, 1, -1, -1}, sy[4] = {1, -1, -1, 1};
            for (int k = 0; k < 4; ++k) {
                const double lx = sx[k] * b.hx, ly = sy[k] * b.hy;
                f[k] = {b.x + c * lx - s * ly, b.y + s * lx + c * ly, b.z0};
                t[k] = {f[k][0], f[k][1], b.z0 + b.h};
            }
            const uint8_t* col = cls_colour(b.cls);
            std::vector<std::array<double, 3>> fp;
            for (int k = 0; k < 4; ++k) { auto e = dense(f[k], f[(k + 1) % 4], 0.05); fp.insert(fp.end(), e.begin(), e.end()); }
            poly(fp, col, true);                                     // the footprint: solid
            for (int k = 0; k < 4; ++k) {
                poly(dense(f[k], t[k], 0.1), col, false);            // vertical edges + top: thin
                poly(dense(t[k], t[(k + 1) % 4], 0.1), col, false);
            }
            // the label at the footprint's centre: class + distance (the metric number the picture cannot give)
            const double C0[3] = {b.x, b.y, b.z0};
            const auto px = world_to_px(C0);
            if (!px.empty()) {
                // the CLEARANCE: from the chair's footprint (rig file) to the box (its corners), in metres
                double clr = 1e9;
                for (int k = 0; k < 4; ++k) {
                    const double dx = std::max({-p_.fp_rear - f[k][0], 0.0, f[k][0] - p_.fp_front});
                    const double dy = std::max(std::abs(f[k][1]) - p_.fp_half_w, 0.0);
                    clr = std::min(clr, std::hypot(dx, dy));
                }
                char txt[48];
                std::snprintf(txt, sizeof txt, "%s %.1fM", b.label.c_str(), clr);
                draw_text(out, W, H, int(px[0].first) - 6 * int(std::string(txt).size()), int(px[0].second) + 6, txt, col, 2);
            }
        }
    if (layers_.plan && plan_.path.size() >= 2) {
        static const uint8_t st_col[3][3] = {{255, 224, 0}, {0, 200, 255}, {40, 40, 240}};   // go cyan, slow amber, blocked red
        const uint8_t* col = st_col[plan_.state >= 0 && plan_.state < 3 ? plan_.state : 0];
        std::vector<std::array<double, 3>> path, el, er;
        for (size_t i = 0; i + 1 < plan_.path.size(); ++i) {
            const auto [x0, y0] = plan_.path[i];
            const auto [x1, y1] = plan_.path[i + 1];
            const double L = std::hypot(x1 - x0, y1 - y0);
            if (L < 1e-6) continue;
            const double nx = -(y1 - y0) / L, ny = (x1 - x0) / L;
            const int n = std::max(1, int(L / 0.1));
            for (int k = 0; k < n; ++k) {
                const double x = x0 + (x1 - x0) * k / n, y = y0 + (y1 - y0) * k / n;
                path.push_back({x, y, 0});
                el.push_back({x + nx * p_.fp_half_w, y + ny * p_.fp_half_w, 0});
                er.push_back({x - nx * p_.fp_half_w, y - ny * p_.fp_half_w, 0});
            }
        }
        poly(path, col, true);
        poly(el, col, false); poly(er, col, false);   // the swept corridor
        const auto [gx, gy] = plan_.path.back();         // the goal: a small floor cross
        poly(dense({gx - 0.2, gy, 0}, {gx + 0.2, gy, 0}, 0.05), col, true);
        poly(dense({gx, gy - 0.2, 0}, {gx, gy + 0.2, 0}, 0.05), col, true);
        static const uint8_t red[3] = {40, 40, 240};
        for (const auto& [sx, sy] : plan_.stops) poly(dense({sx, sy - p_.fp_half_w, 0}, {sx, sy + p_.fp_half_w, 0}, 0.05), red, true);
    }
}

void draw_text(std::vector<uint8_t>& img, uint32_t w, uint32_t h, int x, int y, const std::string& s, const uint8_t c[3],
               int scale) {
    static const std::map<char, std::array<uint8_t, 7>> g = {
        {'A', {14, 17, 17, 31, 17, 17, 17}}, {'D', {30, 17, 17, 17, 17, 17, 30}}, {'E', {31, 16, 16, 30, 16, 16, 31}},
        {'F', {31, 16, 16, 30, 16, 16, 16}}, {'G', {14, 17, 16, 23, 17, 17, 15}}, {'I', {14, 4, 4, 4, 4, 4, 14}},
        {'N', {17, 25, 21, 19, 17, 17, 17}}, {'O', {14, 17, 17, 17, 17, 17, 14}}, {'P', {30, 17, 17, 30, 16, 16, 16}},
        {'R', {30, 17, 17, 30, 20, 18, 17}}, {'S', {15, 16, 16, 14, 1, 1, 30}}, {'T', {31, 4, 4, 4, 4, 4, 4}},
        {'V', {17, 17, 17, 17, 17, 10, 4}},
        {'B', {30, 17, 17, 30, 17, 17, 30}}, {'C', {14, 17, 16, 16, 16, 17, 14}}, {'H', {17, 17, 17, 31, 17, 17, 17}},
        {'L', {16, 16, 16, 16, 16, 16, 31}}, {'M', {17, 27, 21, 21, 17, 17, 17}}, {'U', {17, 17, 17, 17, 17, 17, 14}},
        {'Y', {17, 17, 10, 4, 4, 4, 4}}, {'K', {17, 18, 20, 24, 20, 18, 17}}, {'W', {17, 17, 17, 21, 21, 21, 10}},
        {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}}, {'2', {14, 17, 1, 2, 4, 8, 31}},
        {'3', {31, 2, 4, 2, 1, 17, 14}}, {'4', {2, 6, 10, 18, 31, 2, 2}}, {'5', {31, 16, 30, 1, 1, 17, 14}},
        {'6', {6, 8, 16, 30, 17, 17, 14}}, {'7', {31, 1, 2, 4, 8, 8, 8}}, {'8', {14, 17, 17, 14, 17, 17, 14}},
        {'9', {14, 17, 17, 15, 1, 2, 12}}, {'.', {0, 0, 0, 0, 0, 12, 12}}};
    static const uint8_t shadow[3] = {0, 0, 0};
    for (int pass = 0; pass < 2; ++pass) {
        int cx = x + (pass == 0 ? 1 : 0);
        const int cy = y + (pass == 0 ? 1 : 0);
        for (char ch : s) {
            const auto it = g.find(ch);
            if (it != g.end())
                for (int r = 0; r < 7; ++r)
                    for (int b = 0; b < 5; ++b)
                        if (it->second[r] & (16 >> b))
                            for (int sy = 0; sy < scale; ++sy)
                                for (int sx = 0; sx < scale; ++sx)
                                    dot(img, w, h, cx + b * scale + sx, cy + r * scale + sy, pass == 0 ? shadow : c);
            cx += 6 * scale;
        }
    }
}

}  // namespace chariot_hmi::surround
