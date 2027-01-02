// State of ChairDisplay: the newest messages, and the service behind its socket (display/runner.hh).
#pragma once
#include <memory>

#include "display/runner.hh"

namespace ara::display {

struct ChairDisplayState {
    // in this order: the runner's thread ends first
    std::unique_ptr<::chariot_hmi::display::ShelfSource> cameras;
    std::unique_ptr<::chariot_hmi::display::Latest> latest;
    std::unique_ptr<::chariot_hmi::display::Runner> runner;
};

}  // namespace ara::display
