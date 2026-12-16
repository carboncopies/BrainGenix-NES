//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: SHA-256 (FIPS 180-4) for file checksums in stored-item metadata.
    Additional Notes: Small and self-contained, so NES needs no extra library.
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace BG {
namespace NES {
namespace Util {

class SHA256 {
public:
    SHA256();
    void Update(const void* _Data, size_t _Length);
    void Update(const std::string& _Data) { Update(_Data.data(), _Data.size()); }
    std::string HexDigest(); // Finishes the hash; call once.

private:
    void Transform(const uint8_t* _Block);
    uint32_t State_[8];
    uint8_t Buffer_[64];
    uint64_t BitLength_ = 0;
    size_t BufferLength_ = 0;
};

std::string SHA256Hex(const std::string& _Data);

// Checksum of a file's content; "" if it can't be read.
std::string SHA256File(const std::string& _Path);

}; // namespace Util
}; // namespace NES
}; // namespace BG
