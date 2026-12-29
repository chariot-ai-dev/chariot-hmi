// surround_test: the engine's geometry on a chair-like rig and on a car's, with synthetic images. Exit 0 = all pass.
// Both rigs are fixtures: the limits below were set with them. They are NOT the chair's current geometry, which is generated in
// the chariot master (config/geometry).
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "surround.hh"

using namespace chariot_hmi::surround;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// an earlier estimate of the chair: four cameras, its outline, and its body with the legs as occluders
static const char* kChair = "fl:0.36,0.28,0.75,25,-15;fr:0.36,-0.28,0.75,-25,-15;rl:0.05,0.24,0.95,140,-15;rr:0.05,-0.24,0.95,-140,-15";
static const char* kChairParams = "ox=0.30,eye_z=0,fp_front=0.80,fp_rear=0.20,fp_half_w=0.32,"
                                  "body=0.45:0.80:-0.22:0.22:0:0.60/0.03:0.49:-0.23:0.23:0.40:0.56";
static const char* kCar = "fl:0.30,0.275,1.65,18.5,-10;fr:0.30,-0.275,1.65,-18.5,-10;rl:-0.30,0.275,1.65,140.5,-10;rr:-0.30,-0.275,1.65,-140.5,-10";

static Engine make(const char* rig, const std::string& kv, double hfov = 135) {
    Params p;
    const auto e = p.parse((rig == kChair ? std::string(kChairParams) + "," : std::string()) + kv);
    if (!e.empty()) { std::printf("params: %s\n", e.c_str()); ++fails; }
    Engine g;
    g.configure(rig_from_string(rig, 640, 480, hfov), p);
    return g;
}

int main() {
    // params
    { Params p; CHECK(!p.parse("nonsense=1").empty(), "unknown key accepted"); CHECK(p.parse("layout=egg,rings=1/2").empty() && p.rings.size() == 2, "rings"); }

    // 12: surface: floor inside R0, wall beyond (z = a (d - R0)^2), a cylinder above the cap; P lies on the ray
    {
        Engine g = make(kChair, "layout=strip");
        for (double th : {0.0, 30.0, 90.0, 150.0, 180.0, -60.0})
            for (double phi : {-60.0, -30.0, -20.0, -10.0, -3.0, 0.0, 5.0, 20.0}) {
                double P[3];
                g.ray_hit(th, phi, P);
                const double dx = P[0] - g.params().ox, d = std::hypot(dx, P[1]), R = g.r0(th);
                const double az = std::atan2(P[1], dx) * 180 / M_PI;
                CHECK(std::abs(std::remainder(az - th, 360.0)) < 1e-6, "azimuth %g vs %g", az, th);
                const double el = std::atan2(P[2] - g.params().eye_z, d) * 180 / M_PI;
                CHECK(std::abs(el - phi) < 1e-6, "P not on the ray: elevation %g vs %g", el, phi);
                if (d <= R + 1e-9) CHECK(std::abs(P[2]) < 1e-9, "floor z %g", P[2]);
                else if (P[2] <= g.params().z_max + 1e-9)
                    CHECK(std::abs(P[2] - g.params().wall_a * (d - R) * (d - R)) < 1e-6, "wall z %g at d %g", P[2], d);
                else CHECK(std::abs(d - (R + std::sqrt(g.params().z_max / g.params().wall_a))) < 1e-6, "cylinder above the cap: d %g", d);
            }
        // the cap is continuous (no jump to a far sphere): P moves little across it
        for (double th : {0.0, 90.0, 180.0}) {
            double prev[3] = {0, 0, 0}, worst = 0;
            for (double phi = 0; phi <= 30; phi += 0.05) {
                double P[3]; g.ray_hit(th, phi, P);
                if (phi > 0) worst = std::max(worst, std::hypot(P[0] - prev[0], P[1] - prev[1], P[2] - prev[2]));
                for (int k = 0; k < 3; ++k) prev[k] = P[k];
            }
            CHECK(worst < 0.1, "surface jump %.2f m between rays 0.05 deg apart at theta %g", worst, th);
        }
        for (double x : {0.0, 0.3, 1.0, 4.0}) CHECK(std::abs(g.wall_x(g.wall_arc(x)) - x) < 1e-6, "wall arc inverse at %g", x);
    }

    // 12: layout forward / inverse round trip, every layout
    for (const char* lay : {"egg", "strip"}) {
        Engine g = make(kChair, std::string("layout=") + lay + "");
        double worst = 0;
        for (double v = 3.5; v < 720; v += 37)
            for (double u = 2.5; u < 1280; u += 41) {
                const Sample s = g.layout(u, v);
                if (!s.valid) continue;
                const auto px = g.layout_inverse(s);
                double best = 1e9;
                for (const auto& q : px) best = std::min(best, std::hypot(q.first - u, q.second - v));
                worst = std::max(worst, best);
            }
        CHECK(worst < 0.05, "%s round trip error %.3f px", lay, worst);
    }

    // 12: sources: winner-take-most (one camera dominates away from seams; the front seam where the design puts it)
    {
        Engine g = make(kChair, "layout=strip,body=");
        std::vector<Engine::Src> s;
        double cov, P[3];
        auto winner = [&](double th, double phi) {
            g.ray_hit(th, phi, P); g.sources(P, s, cov);
            int b = -1; double w = 0;
            for (size_t i = 0; i < s.size(); ++i) if (s[i].w > w) { w = s[i].w; b = int(i); }
            return std::make_pair(b, w);
        };
        CHECK(winner(0, -5).first == 0, "fl paints straight ahead (front seam at -20)");
        CHECK(winner(-35, -5).first == 1, "fr paints -35");
        CHECK(winner(110, -5).first == 2 && winner(-110, -5).first == 3, "rear cameras paint the rear sides");
        CHECK(winner(0, -5).second > 0.99 && winner(50, -5).second > 0.99, "winner-take-most away from seams");
        // the feather around the front seam is narrow (<= 5 deg between 10 % and 90 %)
        double a10 = 0, a90 = 0;
        for (double th = -40; th <= 0; th += 0.1) {
            const double w = winner(th, -5).first == 0 ? winner(th, -5).second : 1 - winner(th, -5).second;
            if (w > 0.1 && a10 == 0) a10 = th;
            if (w > 0.9 && a90 == 0) a90 = th;
        }
        CHECK(a90 - a10 <= 5.0 && a90 != 0, "front feather %.1f deg (%.1f .. %.1f)", a90 - a10, a10, a90);
        // coverage: the straight-ahead floor at 1 m and the horizon all round are seen (the near side floor is the rig's
        // blind zone)
        g.ray_hit(0, -40, P); g.sources(P, s, cov); CHECK(cov > 0, "front floor not seen");
        for (double th = -180; th < 180; th += 5) { g.ray_hit(th, 0, P); g.sources(P, s, cov); CHECK(cov > 0, "horizon at %g not seen", th); }
    }

    // 13 (synthetic): GHOST, NEVER ERASE: fl uniform grey 60, fr uniform grey 200 (they disagree everywhere): at the front
    // seam both are blended ~50/50; 20 deg from the seam winner-take-most (pure fl or fr)
    for (const char* lay : {"egg", "strip"}) {
        Engine g = make(kChair, std::string("layout=") + lay + ",overlays=0,body=");
        std::vector<std::vector<uint8_t>> img(4, std::vector<uint8_t>(640 * 480 * 3, 128));
        std::fill(img[0].begin(), img[0].end(), 60); std::fill(img[1].begin(), img[1].end(), 200);
        std::vector<const uint8_t*> fr; for (auto& i : img) fr.push_back(i.data());
        std::vector<uint8_t> out; g.render(fr, out);
        auto at = [&](double th, double phi_or_d) {   // EGG: floor point at distance d; STRIP: ray (th, phi)
            std::vector<std::pair<double, double>> px;
            if (std::string(lay) == "egg") px = g.floor_to_px(g.params().ox + phi_or_d * std::cos(th * M_PI / 180), phi_or_d * std::sin(th * M_PI / 180));
            else { Sample s; s.valid = true; s.theta = th; s.phi = phi_or_d; px = g.layout_inverse(s); }
            if (px.empty()) return -1;
            return int(out[(size_t(px[0].second) * 1280 + size_t(px[0].first)) * 3]);
        };
        const double q = std::string(lay) == "egg" ? 1.6 : -10;
        const int seam = at(-20, q), left = at(5, q), right = at(-45, q);
        CHECK(seam >= 110 && seam <= 150, "%s: at the seam %d (want ~130: both cameras)", lay, seam);
        CHECK(left == 60 && right == 200, "%s: away from the seam %d / %d (want 60 / 200: winner-take-most)", lay, left, right);
        std::printf("ghost %s: seam %d, +25 deg %d, -25 deg %d\n", lay, seam, left, right);
    }

    // OVERLAYS: world_to_px REGISTERS: at the returned pixel the picture samples the painting camera exactly where that
    // camera sees the world point X (floor inside R0: the identity; beyond R0 and above the floor: through the camera's
    // ray onto the bowl); checked through interp_source (what render samples) vs the camera's own projection of X
    for (const char* lay : {"egg", "strip"}) {
        Engine g = make(kChair, std::string("layout=") + lay + ",body=");
        const auto cams = rig_from_string(kChair, 640, 480, 135);
        double worst = 0; int n = 0;
        for (double d : {1.0, 1.5, 2.5, 4.0})
            for (double th : {-60.0, -25.0, 0.0, 30.0, 70.0, 160.0})
                for (double z : {0.0, 0.5, 1.5}) {
                    const double X[3] = {g.params().ox + d * std::cos(th * M_PI / 180), d * std::sin(th * M_PI / 180), z};
                    const auto pxs = g.world_to_px(X);
                    for (const auto& px : pxs) {   // every position where the picture shows X
                    const double u = px.first, v = px.second;
                    if (u < 1 || v < 1 || u > 1278 || v > 718) continue;
                    // the cameras visibly painting there (weight >= 0.25: the winner, or both halves of a ghost near a seam,
                    // where an off-surface X is shown twice): X must be at the sampled source pixel of one of them
                    double P[3]; std::vector<Engine::Src> s; double cov;
                    if (!g.surface(g.layout(u, v), P)) continue;
                    g.sources(P, s, cov);
                    double best = 1e9;
                    int ga, gb; double gz;
                    const bool gh = g.ghost_zone(P, s, ga, gb, gz) && gz > 0.5;
                    for (size_t i = 0; i < s.size(); ++i) {
                        if (s[i].w < 0.25 && !(gh && (ga == int(i) || gb == int(i)))) continue;
                        const auto& c = cams[i];
                        const double y = c.yaw_deg * M_PI / 180, pt = c.pitch_deg * M_PI / 180;
                        const double f[3] = {std::cos(pt) * std::cos(y), std::cos(pt) * std::sin(y), std::sin(pt)}, l[3] = {-std::sin(y), std::cos(y), 0},
                                     up[3] = {-std::sin(pt) * std::cos(y), -std::sin(pt) * std::sin(y), std::cos(pt)};
                        const double D[3] = {X[0] - c.x, X[1] - c.y, X[2] - c.z};
                        double cu, cv;
                        if (!c.lens.project(D[0] * f[0] + D[1] * f[1] + D[2] * f[2], D[0] * l[0] + D[1] * l[1] + D[2] * l[2],
                                            D[0] * up[0] + D[1] * up[1] + D[2] * up[2], cu, cv)) continue;
                        best = std::min(best, std::hypot(s[i].x - cu, s[i].y - cv));
                    }
                    if (best > 1e8) continue;
                    worst = std::max(worst, best); ++n;
                    }
                }
        CHECK(n > 20 && worst < 1.5, "%s: world_to_px off by %.2f source px (%d points)", lay, worst, n);
        std::printf("overlays %s: world_to_px registers within %.2f px of the painting camera's own projection (%d points)\n", lay, worst, n);
    }

    // the chair's BODY (the legs and the footrest, the seat): the floor straight ahead just
    // beyond the footrest is hidden from both front cameras with the body, seen without it; the sides are unaffected
    {
        Engine with = make(kChair, "layout=egg"), without = make(kChair, "layout=egg,body=");
        std::vector<Engine::Src> s; double cw, cn;
        const double ahead[3] = {0.80 + 0.3, 0, 0}, side[3] = {0.3, 1.2, 0};
        with.sources(ahead, s, cw); without.sources(ahead, s, cn);
        CHECK(cw == 0 && cn > 0, "the floor 0.3 m ahead of the footrest: cover with the body %.2f (want 0), without %.2f", cw, cn);
        with.sources(side, s, cw); without.sources(side, s, cn);
        CHECK(cw > 0 && std::abs(cw - cn) < 1e-9, "the side floor: with the body %.2f, without %.2f (want equal)", cw, cn);
    }

    // STRIP: no hatch in the centre column down to the bottom row; the side blind zone (floor beside the
    // chair no camera sees)
    {
        Engine g = make(kChair, "layout=strip");
        std::vector<Engine::Src> s; double cov, P[3];
        for (double v : {719.0, 700.0}) {
            g.surface(g.layout(640, v), P); g.sources(P, s, cov);
            CHECK(cov > 0.02, "centre column hatched at v %g (cover %.3f)", v, cov);
        }
        // beside the chair (x from the rear to the front edge), the nearest covered floor point on each side
        double worst = 0, wx = 0;
        for (double x = -0.35; x <= 0.75 + 1e-9; x += 0.05)
            for (int side : {1, -1}) {
                double y = 0.35;
                for (; y < 4; y += 0.01) {
                    const double Q[3] = {x, side * y, 0};
                    g.sources(Q, s, cov);
                    if (cov > 0.03) break;
                }
                if (y - 0.35 > worst) { worst = y - 0.35; wx = x; }
            }
        std::printf("side blind zone: floor beside the chair seen from %.2f m out of its side at worst (at x %.2f)\n", worst, wx);
    }

    // 6: EGG: the 1 m ring is a circle around the centre, directions are true
    {
        Engine g = make(kChair, "layout=egg");
        const double cx = 640, cy = 720 * (1 - 0.28), k = 110, ox = g.params().ox;   // the chair's screen point = O
        double err = 0, derr = 0;
        for (int a = 0; a < 360; a += 3) {
            const double th = a * M_PI / 180;
            const auto px = g.floor_to_px(ox + std::cos(th), std::sin(th));
            if (px.empty()) { CHECK(false, "ring point %d not shown", a); continue; }
            const double du = px[0].first - cx, dv = cy - px[0].second;
            err = std::max(err, std::abs(std::hypot(du, dv) - k));
            derr = std::max(derr, std::abs(std::remainder(std::atan2(-du, dv) * 180 / M_PI - a, 360.0)));
        }
        CHECK(err <= 2.0, "1 m ring radius error %.2f px", err);
        CHECK(derr <= 1.0, "direction error %.2f deg", derr);
    }

    // mesh accuracy: the interpolated source pixel vs the exact one, as an error ON THE SCREEN (through the local
    // inverse Jacobian): the seam break budget is 2 px, the mesh may use at most half of it
    for (const char* lay : {"egg", "strip"}) {
        Engine g = make(kChair, std::string("layout=") + lay + "");
        std::vector<Engine::Src> s0, s1, s2;
        double worst = 0, cov, P[3];
        auto exact = [&](double u, double v, std::vector<Engine::Src>& s) {
            if (!g.surface(g.layout(u, v), P)) return false;
            g.sources(P, s, cov); return true;
        };
        for (uint32_t v = 3; v < 720; v += 7)
            for (uint32_t u = 5; u < 1280; u += 11) {
                if (!exact(u + 0.5, v + 0.5, s0) || !exact(u + 1.5, v + 0.5, s1) || !exact(u + 0.5, v + 1.5, s2)) continue;
                for (int cam = 0; cam < 4; ++cam) {
                    if (s0[cam].w < 0.01) continue;   // where it is used
                    double sx, sy;
                    if (!g.interp_source(u, v, cam, sx, sy)) continue;
                    const double a = s1[cam].x - s0[cam].x, b = s2[cam].x - s0[cam].x, c = s1[cam].y - s0[cam].y, d = s2[cam].y - s0[cam].y;
                    const double det = a * d - b * c;
                    if (std::abs(det) < 1e-9) continue;
                    const double ex = sx - s0[cam].x, ey = sy - s0[cam].y;
                    const double du = (d * ex - b * ey) / det, dv = (-c * ex + a * ey) / det;
                    worst = std::max(worst, std::hypot(du, dv));
                }
            }
        CHECK(worst <= 1.0, "%s mesh error %.2f px on the screen", lay, worst);
        std::printf("mesh %s: worst interpolation error %.2f px on the screen\n", lay, worst);
    }

    // 8: motion: straight -> left -> reverse -> stop: no screen jump > 8 px between frames (15 fps), no drift at rest
    for (const char* lay : {"egg", "strip"}) {
        Engine g = make(kChair, std::string("layout=") + lay + "");
        std::vector<std::pair<double, double>> probes = {{2, 0}, {1.5, 1}, {1.5, -1}, {-1.5, 0.5}, {0.2, 1.1}};
        auto at = [&]() { std::vector<std::pair<double, double>> o; for (auto& [x, y] : probes) { auto p = g.floor_to_px(x, y); o.push_back(p.empty() ? std::make_pair(-1e9, -1e9) : p[0]); } return o; };
        struct Leg { double v, w, s; };
        const Leg legs[] = {{0, 0, 1}, {0.8, 0, 3}, {0.6, 0.5, 3}, {0.6, -0.5, 3}, {0.4, 0, 1}, {-0.5, 0, 3}, {-0.4, 0.4, 2}, {0, 0, 4}};
        auto prev = at();
        double worst = 0, swap_prev = g.state().swap;
        int swap_frames = 0;
        for (const auto& L : legs)
            for (int k = 0; k < int(L.s * 15); ++k) {
                g.update(Motion{L.v, L.w}, 1.0 / 15);
                const auto cur = at();
                const bool swapping = g.state().swap != swap_prev;   // the role swap: deliberate, eased, exempt
                swap_frames += swapping && swap_prev == 0;
                if (swapping && (g.state().swap == 1)) std::printf("motion %s: role swap reached 1\n", lay);
                if (!swapping)
                    for (size_t i = 0; i < cur.size(); ++i)
                        if (cur[i].first > -1e8 && prev[i].first > -1e8)
                            worst = std::max(worst, std::hypot(cur[i].first - prev[i].first, cur[i].second - prev[i].second));
                prev = cur; swap_prev = g.state().swap;
            }
        CHECK(worst <= 8.0, "%s: a jump of %.1f px between frames", lay, worst);
        CHECK(swap_frames >= 1, "%s: no role swap seen", lay);
        for (int k = 0; k < 150; ++k) g.update(Motion{0, 0}, 1.0 / 15);   // settle
        const auto rest = at();
        for (int k = 0; k < 30; ++k) g.update(Motion{0.01, -0.01}, 1.0 / 15);
        const auto rest2 = at();
        double drift = 0;
        for (size_t i = 0; i < rest.size(); ++i) drift = std::max(drift, std::hypot(rest2[i].first - rest[i].first, rest2[i].second - rest[i].second));
        CHECK(drift < 0.5, "%s: drift at standstill %.2f px", lay, drift);
        std::printf("motion %s: worst frame-to-frame move %.1f px, standstill drift %.2f px\n", lay, worst, drift);
    }

    // 11: the same engine on the car rig (137 deg pinholes)
    {
        Engine g = make(kCar, "layout=egg,ox=0,eye_z=1.65,fp_front=2.4,fp_rear=2.4,fp_half_w=1.08", 137);
        CHECK(g.coverage() > 0.6, "car coverage %.2f", g.coverage());
        std::vector<uint8_t> out;
        std::vector<std::vector<uint8_t>> img(4, std::vector<uint8_t>(640 * 480 * 3, 128));
        std::vector<const uint8_t*> fr; for (auto& i : img) fr.push_back(i.data());
        g.render(fr, out);
        CHECK(out.size() == 1280u * 720 * 3, "car render");
    }

    // no outline given: none is drawn, and nothing crashes; a camera without a picture leaves its part hatched, not old
    {
        Params p;
        CHECK(p.fp_front == 0 && p.fp_rear == 0 && p.fp_half_w == 0, "an outline by default: whose?");
        Engine g; g.configure(rig_from_string(kCar, 640, 480, 137), p);
        std::vector<std::vector<uint8_t>> img(4, std::vector<uint8_t>(640 * 480 * 3, 200));
        std::vector<const uint8_t*> all, none(4, nullptr); for (auto& i : img) all.push_back(i.data());
        std::vector<uint8_t> a, b;
        g.render(all, a); g.render(none, b);
        const size_t mid = (size_t(200) * 1280 + 640) * 3;
        CHECK(a[mid] == 200, "with pictures: %d", a[mid]);
        CHECK(b[mid] == 70 || b[mid] == 38, "without pictures the image must be hatched: %d", b[mid]);
    }

    if (fails) std::printf("%d FAILED\n", fails);
    else std::printf("all passed\n");
    return fails ? 1 : 0;
}
