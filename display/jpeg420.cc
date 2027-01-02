#include "display/jpeg420.hh"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include <jpeglib.h>

namespace chariot_hmi::display {

bool encode_jpeg420(const Image& img, int quality, std::vector<uint8_t>& out) {
    if (img.w < 16 || img.h < 2 || img.w % 16 || img.h % 2 || img.w > 4096 || img.h > 4096 ||
        img.y.size() != size_t(img.w) * img.h || img.cb.size() != img.y.size() / 4 || img.cr.size() != img.cb.size()) return false;
    jpeg_compress_struct c{};
    jpeg_error_mgr err{};
    c.err = jpeg_std_error(&err);
    jpeg_create_compress(&c);
    unsigned char* mem = nullptr;
    unsigned long bytes = 0;
    jpeg_mem_dest(&c, &mem, &bytes);
    c.image_width = JDIMENSION(img.w); c.image_height = JDIMENSION(img.h);
    c.input_components = 3; c.in_color_space = JCS_YCbCr;
    jpeg_set_defaults(&c);                // YCbCr 4:2:0
    jpeg_set_quality(&c, quality, TRUE);
    c.raw_data_in = TRUE;
    c.dct_method = JDCT_IFAST;
    jpeg_start_compress(&c, TRUE);
    JSAMPROW y[16], cb[8], cr[8];
    JSAMPARRAY planes[3] = {y, cb, cr};
    while (c.next_scanline < c.image_height) {
        const int top = int(c.next_scanline);
        for (int i = 0; i < 16; ++i) y[i] = const_cast<uint8_t*>(&img.y[size_t(std::min(top + i, img.h - 1)) * img.w]);
        for (int i = 0; i < 8; ++i) {
            const size_t at = size_t(std::min(top / 2 + i, img.h / 2 - 1)) * (img.w / 2);
            cb[i] = const_cast<uint8_t*>(&img.cb[at]); cr[i] = const_cast<uint8_t*>(&img.cr[at]);
        }
        jpeg_write_raw_data(&c, planes, 16);
    }
    jpeg_finish_compress(&c);
    out.assign(mem, mem + bytes);
    jpeg_destroy_compress(&c);
    std::free(mem);
    return true;
}

}  // namespace chariot_hmi::display
