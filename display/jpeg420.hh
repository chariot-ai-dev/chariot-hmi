// jpeg420.hh: JPEG straight from Y Cb Cr 4:2:0 planes (libjpeg's raw data interface): no colour conversion, no resampling.
#pragma once
#include <cstdint>
#include <vector>

#include "display/views.hh"

namespace chariot_hmi::display {

// img.w a multiple of 16, img.h even. false: not such a picture.
bool encode_jpeg420(const Image& img, int quality, std::vector<uint8_t>& out);

}  // namespace chariot_hmi::display
