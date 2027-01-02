// runner.hh: the service behind its socket, on a thread of its own: what the node and the tests run.
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "chair/convert.hh"
#include "display/server.hh"
#include "display/service.hh"
#include "ground/map_shelf.hh"

namespace chariot_hmi::display {

uint64_t mono_ns();
// The calling process (all its threads, and under a supervisor its session's scheduling group) becomes `nice`, 0..19.
void lower_priority(int nice);

// The newest messages, and the map's cells from its shelf when a question needs them. The setters are for the node's thread.
class Latest {
public:
    explicit Latest(const std::string& map_shelf) : cells_reader_(map_shelf) {}
    void pose(const chair::PoseAt& p);
    void map(const system_drive_GroundMapHeader& h);
    void tracks(const system_drive_TrackSet& t);
    void plan(const system_drive_DrivePlan& p);
    // For the one thread that answers: the map's planes lead into this object until the next call.
    void world(World& w);
private:
    std::mutex mu_;
    chair::PoseAt pose_;
    system_drive_GroundMapHeader map_{};
    chair::Tracks tracks_;
    chair::Plan plan_;
    ground::MapReader cells_reader_;
    std::vector<uint8_t> cells_ = std::vector<uint8_t>(ground::shelf::kBytes);
};

class Runner {
public:
    Runner(const Config& cfg, const Rig& rig, CameraSource& cameras, Latest& latest) : service_(cfg, rig, cameras), latest_(latest) {}
    ~Runner() { stop(); }
    bool start(const std::string& socket);
    void stop();
    // one question, with the wait for the shelf after a pause
    bool answer(const chair::PictureAsk& a, chair::PictureHead& head, std::vector<uint8_t>& jpeg);
private:
    Service service_;
    Latest& latest_;
    Server server_;
    World world_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

}  // namespace chariot_hmi::display
