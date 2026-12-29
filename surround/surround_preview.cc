// surround_preview: the surround view from still images, without cameras or the rest of the software.
//   surround_preview --rig "fl:x,y,z,yaw,pitch;..." --hfov 135 --params "layout=egg,..."
//                    --in DIR [--out out.ppm] [--motion v,omega[,seconds]] [--frames N --out-pattern f%03d.ppm]
// DIR holds <id>.ppm per camera (P6, all the same size). --motion runs the adaptive state for `seconds` (default 3)
// at 15 fps first; --frames N renders N frames 1/15 s apart (the same images) into --out-pattern (a morph clip).
// Prints the time per frame and its split (mesh, remap, overlays) and the coverage.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "surround.hh"

using namespace chariot_hmi::surround;

static bool read_ppm(const std::string& path, std::vector<uint8_t>& bgr, uint32_t& w, uint32_t& h) {
    std::ifstream f(path, std::ios::binary);
    std::string magic; int mx;
    if (!(f >> magic >> w >> h >> mx) || magic != "P6") return false;
    f.get();
    std::vector<uint8_t> rgb(size_t(w) * h * 3);
    if (!f.read(reinterpret_cast<char*>(rgb.data()), rgb.size())) return false;
    bgr.resize(rgb.size());
    for (size_t i = 0; i < rgb.size(); i += 3) { bgr[i] = rgb[i + 2]; bgr[i + 1] = rgb[i + 1]; bgr[i + 2] = rgb[i]; }
    return true;
}
static void write_ppm(const std::string& path, const std::vector<uint8_t>& bgr, uint32_t w, uint32_t h) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << w << " " << h << "\n255\n";
    std::vector<uint8_t> rgb(bgr.size());
    for (size_t i = 0; i < bgr.size(); i += 3) { rgb[i] = bgr[i + 2]; rgb[i + 1] = bgr[i + 1]; rgb[i + 2] = bgr[i]; }
    f.write(reinterpret_cast<const char*>(rgb.data()), rgb.size());
}

int main(int argc, char** argv) {
    std::string rig, params, in, out = "surround.ppm", pattern, motion, boxes, plan, probe;
    double hfov = 135; int frames = 0;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string k = argv[i], v = argv[i + 1];
        if (k == "--rig") rig = v; else if (k == "--hfov") hfov = std::atof(v.c_str()); else if (k == "--params") params = v;
        else if (k == "--in") in = v; else if (k == "--out") out = v; else if (k == "--out-pattern") pattern = v;
        else if (k == "--frames") frames = std::atoi(v.c_str()); else if (k == "--motion") motion = v;
        else if (k == "--boxes") boxes = v; else if (k == "--plan") plan = v; else if (k == "--probe") probe = v;
        else { std::cerr << "unknown " << k << "\n"; return 2; }
    }
    if (rig.empty() || in.empty()) { std::cerr << "usage: see the header of surround_preview.cc\n"; return 2; }
    std::vector<std::vector<uint8_t>> img;
    uint32_t w = 0, h = 0;
    auto cams = rig_from_string(rig, 640, 480, hfov);
    for (auto& c : cams) {
        std::vector<uint8_t> b; uint32_t iw, ih;
        if (!read_ppm(in + "/" + c.id + ".ppm", b, iw, ih)) { std::cerr << "cannot read " << in << "/" << c.id << ".ppm\n"; return 1; }
        w = iw; h = ih; img.push_back(std::move(b));
    }
    cams = rig_from_string(rig, w, h, hfov);
    Params p;
    if (const auto e = p.parse(params); !e.empty()) { std::cerr << "params: " << e << "\n"; return 2; }
    Engine eng;
    eng.configure(cams, p);
    // overlays: --boxes "x,y,yaw_deg,hx,hy,h,cls[,LABEL];..." (rig frame, floor centre) --plan "x,y;x,y;...[|state]"
    std::vector<OverlayBox> bx;
    for (size_t a = 0; a < boxes.size();) {
        size_t b = boxes.find(';', a); if (b == std::string::npos) b = boxes.size();
        const std::string e = boxes.substr(a, b - a); a = b + 1;
        OverlayBox o; char lab[32] = "";
        double yaw = 0;
        if (std::sscanf(e.c_str(), "%lf,%lf,%lf,%lf,%lf,%lf,%d,%31s", &o.x, &o.y, &yaw, &o.hx, &o.hy, &o.h, &o.cls, lab) >= 7) {
            o.yaw = yaw * M_PI / 180; o.label = lab[0] ? lab : (o.cls == 1 ? "PERSON" : o.cls == 2 ? "VEHICLE" : "OBJECT");
            bx.push_back(o);
        }
    }
    OverlayPlan pl;
    {
        const size_t bar = plan.find('|');
        if (bar != std::string::npos) pl.state = std::atoi(plan.c_str() + bar + 1);
        const std::string pts = plan.substr(0, bar);
        for (size_t a = 0; a < pts.size();) {
            size_t b = pts.find(';', a); if (b == std::string::npos) b = pts.size();
            double x, y;
            if (std::sscanf(pts.substr(a, b - a).c_str(), "%lf,%lf", &x, &y) == 2) pl.path.emplace_back(x, y);
            a = b + 1;
        }
    }
    eng.set_overlays(bx, pl);
    // --probe "x,y,z;...": world points (rig frame) -> where the picture shows them (world_to_px), one line each
    for (size_t a = 0; a < probe.size();) {
        size_t b = probe.find(';', a); if (b == std::string::npos) b = probe.size();
        double X[3];
        if (std::sscanf(probe.substr(a, b - a).c_str(), "%lf,%lf,%lf", &X[0], &X[1], &X[2]) == 3) {
            const auto px = eng.world_to_px(X);
            std::printf("probe %.3f %.3f %.3f ->", X[0], X[1], X[2]);
            for (const auto& q : px) std::printf(" %.1f %.1f", q.first, q.second);
            std::printf("\n");
        }
        a = b + 1;
    }
    Motion m;
    if (!motion.empty()) {
        double sec = 3;
        std::sscanf(motion.c_str(), "%lf,%lf,%lf", &m.v, &m.omega, &sec);
        for (int k = 0; k < int(sec * 15); ++k) eng.update(m, 1.0 / 15);
    }
    std::vector<const uint8_t*> fr;
    for (auto& b : img) fr.push_back(b.data());
    std::vector<uint8_t> o;
    const int n = std::max(1, frames);
    double tm = 0, tr = 0, to = 0;
    for (int k = 0; k < n; ++k) {
        if (k) eng.update(m, 1.0 / 15);
        eng.render(fr, o);
        tm += eng.timing.mesh_ms; tr += eng.timing.remap_ms; to += eng.timing.overlay_ms;
        if (frames) { char name[512]; std::snprintf(name, sizeof name, pattern.c_str(), k); write_ppm(name, o, eng.width(), eng.height()); }
    }
    if (!frames) write_ppm(out, o, eng.width(), eng.height());
    std::printf("%s %ux%u: mesh %.1f ms, remap+blend %.1f ms, overlays %.1f ms per frame (%d); coverage %.3f\n",
                p.layout.c_str(), eng.width(), eng.height(), tm / n, tr / n, to / n, n, eng.coverage());
    return 0;
}
