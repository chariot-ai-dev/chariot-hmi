#include "display/service.hh"

#include <algorithm>

#include "display/jpeg420.hh"

namespace chariot_hmi::display {

void Config::sane() {
    const Config d;
    const auto size = [](int& w, int& h, int dw, int dh) {
        if (w < 64 || h < 64 || w > 960 || h > 960) { w = dw; h = dh; }
        w -= w % 16; h -= h % 2;
    };
    size(egg_w, egg_h, d.egg_w, d.egg_h); size(view_w, view_h, d.view_w, d.view_h);
    if (max_age_ms < 50 || max_age_ms > 2000) max_age_ms = d.max_age_ms;
    if (max_per_s < 1 || max_per_s > 15) max_per_s = d.max_per_s;
    if (quality < 20 || quality > 95) quality = d.quality;
}

Service::Service(Config cfg, const Rig& rig, CameraSource& cameras) : cfg_(cfg), rig_(rig), src_(cameras) {
    cfg_.sane();
    egg_.w = cfg_.egg_w; egg_.h = cfg_.egg_h;
}

uint8_t Service::look(uint64_t now) {
    src_.ask(now);
    asked_ns_ = now;
    uint8_t young = 0;
    const uint64_t limit = uint64_t(cfg_.max_age_ms) * 1000000;
    for (int k = 0; k < 4; ++k) {
        Held& h = cam_[size_t(k)];
        spare_.resize(chair::shelf::kBytesMax);
        chair::shelf::Meta m;
        if (src_.take(k, h.m.number, m, spare_.data())) { h.px.swap(spare_); h.m = m; }
        const CameraModel& c = rig_[size_t(k)];
        if (h.m.t_ns && h.m.t_ns <= now + chair::shelf::kAheadNs && now <= h.m.t_ns + limit && h.m.w == c.w && h.m.h == c.h) young |= uint8_t(1u << k);
    }
    return young;
}

bool Service::answer(const chair::PictureAsk& a, uint64_t now, const World& world, chair::PictureHead& head, std::vector<uint8_t>& jpeg) {
    using chair::PictureStatus;
    using chair::PictureView;
    const auto view = static_cast<unsigned>(a.view);
    if (a.magic != chair::kPictureMagic || view < 1 || view > 5 || a.zero[0] || a.zero[1] || a.zero[2]) return false;
    head = chair::PictureHead{};
    head.view = a.view; head.source = cfg_.source;
    jpeg.clear();
    State& s = view_[view - 1];
    const bool egg = a.view == PictureView::egg;
    const int w = egg ? cfg_.egg_w : cfg_.view_w, h = egg ? cfg_.egg_h : cfg_.view_h;
    const uint8_t young = look(now);
    if (!s.table.built()) {
        if (egg) s.table.build_egg(rig_, egg_);
        else s.table.build_view(rig_, a.view, w, h);
    }
    if (!egg && !s.table.cameras()) { head.status = PictureStatus::unavailable; return true; }      // no rig: nothing to show
    const uint8_t used = uint8_t(young & s.table.cameras());
    const Fresh f = egg ? fresh(world, now, uint64_t(cfg_.max_age_ms) * 1000000) : Fresh{};
    std::array<uint64_t, 7> from{};
    for (size_t k = 0; k < 4; ++k) from[k] = used & (1u << k) ? cam_[k].m.t_ns : 0;
    from[4] = f.map ? world.map.t_ns : 0; from[5] = f.tracks ? world.tracks.t_ns : 0; from[6] = f.plan ? world.plan.t_ns : 0;

    const auto give = [&] {
        head.status = PictureStatus::picture; head.valid = s.valid; head.number = s.number; head.capture_ns = s.capture_ns;
        head.bytes = uint32_t(s.jpeg.size());
        jpeg = s.jpeg;
    };
    if (!s.jpeg.empty() && s.from == from) {                    // nothing new to show
        if (a.after == s.number) { head.status = PictureStatus::no_update; head.number = s.number; }
        else give();
        return true;
    }
    if (made_ns_ && now < made_ns_ + 1000000000ull / cfg_.max_per_s) { head.status = PictureStatus::no_update; head.number = s.number; return true; }
    made_ns_ = now; ++made_;

    CameraPictures p;
    uint64_t oldest = 0;
    for (size_t k = 0; k < 4; ++k)
        if (used & (1u << k)) {
            p[k] = {cam_[k].px.data(), cam_[k].m.full_range};
            if (!oldest || cam_[k].m.t_ns < oldest) oldest = cam_[k].m.t_ns;
        }
    s.table.render(p, img_);
    if (egg) draw_overlay(img_, egg_, world, f, now);
    bool ok = encode_jpeg420(img_, cfg_.quality, s.jpeg);
    if (ok && s.jpeg.size() > chair::kPictureBytesMax) ok = encode_jpeg420(img_, 30, s.jpeg) && s.jpeg.size() <= chair::kPictureBytesMax;
    if (!ok) { s.jpeg.clear(); head.status = PictureStatus::unavailable; return true; }
    // grows, also over a restart: it starts from the computer's clock in milliseconds
    s.number = std::max(s.number + 1, now / 1000000);
    s.from = from; s.capture_ns = oldest; s.valid = used;
    give();
    return true;
}

}  // namespace chariot_hmi::display
