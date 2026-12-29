// jpeg_test: what encode_jpeg writes, read back with the same library: size, colour order, downscale, refused input.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <jpeglib.h>

#include "jpeg.hh"

using namespace chariot_hmi;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Image { uint32_t w = 0, h = 0, n = 0; std::vector<uint8_t> px; };
static Image decode(const std::string& s) {
    Image o;
    jpeg_decompress_struct d{}; jpeg_error_mgr e{};
    d.err = jpeg_std_error(&e);
    jpeg_create_decompress(&d);
    jpeg_mem_src(&d, reinterpret_cast<const unsigned char*>(s.data()), s.size());
    jpeg_read_header(&d, TRUE);
    jpeg_start_decompress(&d);
    o.w = d.output_width; o.h = d.output_height; o.n = d.output_components;
    o.px.resize(size_t(o.w) * o.h * o.n);
    while (d.output_scanline < d.output_height) { JSAMPROW r = &o.px[size_t(d.output_scanline) * o.w * o.n]; jpeg_read_scanlines(&d, &r, 1); }
    jpeg_finish_decompress(&d); jpeg_destroy_decompress(&d);
    return o;
}

int main() {
    // left half red, right half blue, rows with 5 spare bytes, in each colour order
    const uint32_t W = 64, H = 32;
    const struct { PixelOrder o; uint32_t bpp, r, b; } orders[] = {{PixelOrder::RGB, 3, 0, 2}, {PixelOrder::BGR, 3, 2, 0}, {PixelOrder::BGRA, 4, 2, 0}};
    for (const auto& t : orders)
        for (uint32_t out_w : {0u, 32u, 500u}) {
            const uint32_t stride = W * t.bpp + 5;
            std::vector<uint8_t> px(size_t(stride) * H, 0);
            for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x) px[y * stride + x * t.bpp + (x < W / 2 ? t.r : t.b)] = 255;
            std::string s; uint32_t w = 0, h = 0;
            CHECK(encode_jpeg(px.data(), W, H, stride, t.o, out_w, 95, s, &w, &h), "refused");
            const Image i = decode(s);
            const uint32_t want = out_w == 32 ? 32 : 64;
            CHECK(i.w == want && i.h == want / 2 && w == i.w && h == i.h && i.n == 3, "size %ux%u", i.w, i.h);
            const uint8_t* l = &i.px[(size_t(i.h / 2) * i.w + 4) * 3]; const uint8_t* r = &i.px[(size_t(i.h / 2) * i.w + i.w - 5) * 3];
            CHECK(l[0] > 230 && l[2] < 25 && r[0] < 25 && r[2] > 230, "colours: left %d %d %d right %d %d %d", l[0], l[1], l[2], r[0], r[1], r[2]);
        }
    std::vector<uint8_t> grey(size_t(W) * H, 77); std::string s;
    CHECK(encode_jpeg(grey.data(), W, H, W, PixelOrder::GRAY, 0, 90, s, nullptr, nullptr) && decode(s).n == 1 && abs(decode(s).px[100] - 77) <= 2, "grey");
    CHECK(!encode_jpeg(nullptr, W, H, W, PixelOrder::GRAY, 0, 90, s, nullptr, nullptr), "no pixels accepted");
    CHECK(!encode_jpeg(grey.data(), W, H, W - 1, PixelOrder::GRAY, 0, 90, s, nullptr, nullptr), "short stride accepted");
    CHECK(!encode_jpeg(grey.data(), 70000, 1, 70000, PixelOrder::GRAY, 0, 90, s, nullptr, nullptr), "too wide accepted");
    std::printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
