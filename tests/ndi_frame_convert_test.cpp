#include <gtest/gtest.h>

#include <vector>

#include "ndi/frame_convert.hpp"

using namespace hb::ndi;

namespace {
std::vector<std::uint8_t> frame(int w, int h, int stride, std::uint8_t seed) {
    std::vector<std::uint8_t> v(static_cast<std::size_t>(stride) * h);
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = static_cast<std::uint8_t>(seed + i * 7);
    return v;
}
}  // namespace

TEST(NdiFrameConvert, SizesAnEmptyOutputVector) {
    // The regression: the Windows backend passed a brand-new EMPTY vector and the converter wrote through
    // out.data() (null) -> access violation on the first received NDI frame.
    const auto src = frame(16, 9, 16 * 4, 1);
    std::vector<std::uint8_t> out;   // empty, exactly as NdiSource::run hands it over
    ASSERT_TRUE(convertVideoToBgra(16, 9, kFourCcBgra, src.data(), 16 * 4, out));
    ASSERT_EQ(out.size(), 16u * 9u * 4u);
    EXPECT_EQ(out, src);   // BGRA is a straight copy
}

TEST(NdiFrameConvert, BgrxBecomesOpaqueAndStridePaddingIsSkipped) {
    const int w = 5, h = 3, stride = w * 4 + 12;
    auto src = frame(w, h, stride, 9);
    std::vector<std::uint8_t> out;
    ASSERT_TRUE(convertVideoToBgra(w, h, kFourCcBgrx, src.data(), stride, out));
    ASSERT_EQ(out.size(), static_cast<std::size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto* s = src.data() + static_cast<std::size_t>(y) * stride + x * 4;
            const auto* d = out.data() + (static_cast<std::size_t>(y) * w + x) * 4;
            EXPECT_EQ(d[0], s[0]);
            EXPECT_EQ(d[1], s[1]);
            EXPECT_EQ(d[2], s[2]);
            EXPECT_EQ(d[3], 255);
        }
}

TEST(NdiFrameConvert, RgbaSwapsRedAndBlue) {
    const std::uint8_t px[4] = {10, 20, 30, 40};   // R G B A
    std::vector<std::uint8_t> out;
    ASSERT_TRUE(convertVideoToBgra(1, 1, kFourCcRgba, px, 0, out));
    EXPECT_EQ(out, (std::vector<std::uint8_t>{30, 20, 10, 40}));
    ASSERT_TRUE(convertVideoToBgra(1, 1, kFourCcRgbx, px, 0, out));
    EXPECT_EQ(out, (std::vector<std::uint8_t>{30, 20, 10, 255}));
}

TEST(NdiFrameConvert, UyvyWhiteAndBlackAndOddWidth) {
    const std::uint8_t row[4] = {128, 16, 128, 235};   // U Y0 V Y1: black, white
    std::vector<std::uint8_t> out;
    ASSERT_TRUE(convertVideoToBgra(2, 1, kFourCcUyvy, row, 0, out));
    EXPECT_EQ(out[0], 0);
    EXPECT_GE(out[4], 250);
    // odd width: the last column has no chroma pair - it must be defined (zero), not garbage, and in bounds
    std::vector<std::uint8_t> big(64, 128);
    ASSERT_TRUE(convertVideoToBgra(3, 1, kFourCcUyvy, big.data(), 0, out));
    ASSERT_EQ(out.size(), 12u);
    EXPECT_EQ(out[8], 0);
    EXPECT_EQ(out[11], 0);
}

TEST(NdiFrameConvert, RejectsHostileOrInconsistentFramesWithoutTouchingOutput) {
    const std::uint8_t px[64] = {0};
    std::vector<std::uint8_t> out = {1, 2, 3};
    EXPECT_FALSE(convertVideoToBgra(0, 4, kFourCcBgra, px, 0, out));
    EXPECT_FALSE(convertVideoToBgra(4, -1, kFourCcBgra, px, 0, out));
    EXPECT_FALSE(convertVideoToBgra(4, 4, kFourCcBgra, nullptr, 0, out));
    EXPECT_FALSE(convertVideoToBgra(20000, 4, kFourCcBgra, px, 0, out));      // absurd dimension
    EXPECT_FALSE(convertVideoToBgra(4, 4, kFourCcBgra, px, 4 * 4 - 1, out));   // stride smaller than a row
    EXPECT_FALSE(convertVideoToBgra(4, 4, makeFourCc('N', 'V', '1', '2'), px, 0, out));   // unsupported format
    EXPECT_EQ(out, (std::vector<std::uint8_t>{1, 2, 3}));
}
