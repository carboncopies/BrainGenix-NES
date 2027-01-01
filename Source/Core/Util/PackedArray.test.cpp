//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <zlib.h>
#include <cpp-base64/base64.h>

#include <Util/PackedArray.h>

namespace {

// Reads a packed array as Docs/API.md describes.
std::vector<float> Unpack(const nlohmann::json& _Packed) {
    const size_t N = _Packed.at("Length").get<size_t>();
    const std::string Data = base64_decode(_Packed.at("Data").get<std::string>());
    std::vector<unsigned char> Bytes(4*N + 1); // never empty
    uLongf Size = Bytes.size();
    EXPECT_EQ(uncompress(Bytes.data(), &Size, reinterpret_cast<const unsigned char*>(Data.data()), Data.size()), Z_OK);
    EXPECT_EQ(Size, 4*N);
    std::vector<float> Values(N);
    for (size_t i = 0; i < N; i++) {
        uint32_t Bits = 0;
        for (size_t Byte = 0; Byte < 4; Byte++) Bits |= uint32_t(Bytes[Byte*N + i]) << (8*Byte);
        std::memcpy(&Values[i], &Bits, 4);
    }
    return Values;
}

} // namespace

TEST(PackedArrayTest, ValuesAreExact) {
    std::vector<float> Values = {0.0f, -70.0f, 0.1f, 1.0e-30f, std::numeric_limits<float>::max(), -65.4321f};
    for (int i = 0; i < 10000; i++) Values.push_back(-65.0f + 0.001f*float(i % 977));

    nlohmann::json Packed = BG::NES::Util::PackArray(Values);
    EXPECT_EQ(Packed["Encoding"], "f32-shuffle-zlib-base64");
    EXPECT_EQ(Unpack(Packed), Values);
    EXPECT_LT(Packed.dump().size(), nlohmann::json(Values).dump().size()/4);
}

TEST(PackedArrayTest, EmptyArray) {
    nlohmann::json Packed = BG::NES::Util::PackArray({});
    EXPECT_EQ(Packed["Length"], 0);
    EXPECT_TRUE(Unpack(Packed).empty());
}
