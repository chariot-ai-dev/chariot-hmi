// server.hh: the local stream socket of chair/picture.hh. One asker at a time. It never waits on an asker for longer than
// kPatienceMs: a half question, a silent connection or a full pipe that long, and the asker is gone.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "chair/picture.hh"

namespace chariot_hmi::display {

constexpr int kPatienceMs = 1000;

// The answer to one question; false: nonsense, close the connection.
using Answer = std::function<bool(const chair::PictureAsk&, chair::PictureHead&, std::vector<uint8_t>&)>;

class Server {
public:
    Server() = default;
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    ~Server();
    // mode 0660. A socket left by an earlier run is replaced; anything else in the way is left alone.
    bool open(const std::string& path);
    // Until `stop`. Looks at it every 100 ms.
    void run(const std::atomic<bool>& stop, const Answer& answer);
private:
    int fd_ = -1;
    std::string path_;
};

}  // namespace chariot_hmi::display
