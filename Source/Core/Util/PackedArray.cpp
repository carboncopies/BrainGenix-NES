//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

#include <zlib.h>
#include <cpp-base64/base64.h>

#include <Util/PackedArray.h>

namespace BG {
namespace NES {
namespace Util {

nlohmann::json PackArray(const std::vector<float>& _Values) {
    static_assert(sizeof(float) == 4, "PackArray needs 32-bit floats");
    const size_t Length = _Values.size();

    std::vector<unsigned char> Shuffled(4*Length);
    for (size_t i = 0; i < Length; i++) {
        uint32_t Bits;
        std::memcpy(&Bits, &_Values[i], 4);
        for (size_t Byte = 0; Byte < 4; Byte++) {
            Shuffled[Byte*Length + i] = static_cast<unsigned char>(Bits >> (8*Byte));
        }
    }

    uLongf PackedSize = compressBound(Shuffled.size());
    std::vector<unsigned char> Packed(PackedSize);
    if (compress2(Packed.data(), &PackedSize, Shuffled.data(), Shuffled.size(), 4) != Z_OK) {
        throw std::runtime_error("PackArray: zlib could not compress the array");
    }

    return {
        {"Encoding", "f32-shuffle-zlib-base64"},
        {"Length", Length},
        {"Data", base64_encode(Packed.data(), PackedSize)}
    };
}

}; // namespace Util
}; // namespace NES
}; // namespace BG
