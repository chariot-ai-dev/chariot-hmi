// service.hh: one question, one picture. Nothing is looked at or computed except inside look() and answer(), which the socket's
// server calls when somebody asks. No clock inside: the time comes in.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "chair/camera_shelf.hh"
#include "chair/picture.hh"
#include "display/overlay.hh"
#include "display/views.hh"

namespace chariot_hmi::display {

class CameraSource {                      // the camera shelf; a test's drawn pictures
public:
    virtual ~CameraSource() = default;
    virtual void ask(uint64_t now_ns) = 0;
    // camera's newest picture into `out` (chair::shelf::kBytesMax) if its number is not `have`
    virtual bool take(int cam, uint32_t have, chair::shelf::Meta& m, uint8_t* out) = 0;
};

class ShelfSource : public CameraSource {
public:
    explicit ShelfSource(std::string name) : r_(std::move(name)) {}
    void ask(uint64_t now) override { r_.ask(now); }
    bool take(int cam, uint32_t have, chair::shelf::Meta& m, uint8_t* out) override { return r_.take(uint32_t(cam), have, m, out); }
private:
    chair::shelf::Reader r_;
};

struct Config {
    int egg_w = 480, egg_h = 480, view_w = 480, view_h = 360;
    uint32_t max_age_ms = 500, max_per_s = 5;
    int quality = 70;
    chair::PictureSource source = chair::PictureSource::live;
    // sizes a table and the encoder can take, and small enough for the socket; anything else: the default
    void sane();
};

class Service {
public:
    Service(Config cfg, const Rig& rig, CameraSource& cameras);
    // "Somebody looks": tells the shelf and takes the newest pictures. Returns the cameras (bit i) with a picture young enough.
    uint8_t look(uint64_t now_ns);
    // True when nobody had asked for a second: the writer was not copying, so what is there is old.
    bool idle(uint64_t now_ns) const { return !asked_ns_ || now_ns > asked_ns_ + chair::shelf::kAskedForNs; }
    // The answer to `a`; `jpeg` is filled when head.status is picture. false: nonsense, close the connection.
    bool answer(const chair::PictureAsk& a, uint64_t now_ns, const World& world, chair::PictureHead& head, std::vector<uint8_t>& jpeg);
    uint64_t made() const { return made_; }                       // pictures computed
    const Image& image() const { return img_; }                   // the last one, for tests

private:
    struct Held { std::vector<uint8_t> px; chair::shelf::Meta m; };
    struct State {                        // of one view
        Table table;
        std::vector<uint8_t> jpeg;
        std::array<uint64_t, 7> from{};   // what the last picture was made of
        uint64_t number = 0, capture_ns = 0;
        uint8_t valid = 0;
    };
    Config cfg_;
    Rig rig_;
    CameraSource& src_;
    EggFrame egg_;
    std::array<Held, 4> cam_;
    std::vector<uint8_t> spare_;
    std::array<State, 5> view_;
    Image img_;
    uint64_t asked_ns_ = 0, made_ns_ = 0, made_ = 0;
};

}  // namespace chariot_hmi::display
