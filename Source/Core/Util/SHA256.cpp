#include <Util/SHA256.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>

namespace BG {
namespace NES {
namespace Util {

namespace {
constexpr uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t Rotr(uint32_t _X, int _N) { return (_X >> _N) | (_X << (32 - _N)); }
} // namespace

SHA256::SHA256() {
    const uint32_t Init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                              0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::memcpy(State_, Init, sizeof(Init));
}

void SHA256::Transform(const uint8_t* _Block) {
    uint32_t W[64];
    for (int i = 0; i < 16; i++) {
        W[i] = (uint32_t(_Block[4 * i]) << 24) | (uint32_t(_Block[4 * i + 1]) << 16)
             | (uint32_t(_Block[4 * i + 2]) << 8) | uint32_t(_Block[4 * i + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t S0 = Rotr(W[i - 15], 7) ^ Rotr(W[i - 15], 18) ^ (W[i - 15] >> 3);
        uint32_t S1 = Rotr(W[i - 2], 17) ^ Rotr(W[i - 2], 19) ^ (W[i - 2] >> 10);
        W[i] = W[i - 16] + S0 + W[i - 7] + S1;
    }
    uint32_t A = State_[0], B = State_[1], C = State_[2], D = State_[3];
    uint32_t E = State_[4], F = State_[5], G = State_[6], H = State_[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = Rotr(E, 6) ^ Rotr(E, 11) ^ Rotr(E, 25);
        uint32_t Ch = (E & F) ^ (~E & G);
        uint32_t T1 = H + S1 + Ch + K[i] + W[i];
        uint32_t S0 = Rotr(A, 2) ^ Rotr(A, 13) ^ Rotr(A, 22);
        uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
        uint32_t T2 = S0 + Maj;
        H = G; G = F; F = E; E = D + T1;
        D = C; C = B; B = A; A = T1 + T2;
    }
    State_[0] += A; State_[1] += B; State_[2] += C; State_[3] += D;
    State_[4] += E; State_[5] += F; State_[6] += G; State_[7] += H;
}

void SHA256::Update(const void* _Data, size_t _Length) {
    const uint8_t* Bytes = static_cast<const uint8_t*>(_Data);
    BitLength_ += uint64_t(_Length) * 8;
    while (_Length > 0) {
        size_t Take = std::min(_Length, sizeof(Buffer_) - BufferLength_);
        std::memcpy(Buffer_ + BufferLength_, Bytes, Take);
        BufferLength_ += Take;
        Bytes += Take;
        _Length -= Take;
        if (BufferLength_ == sizeof(Buffer_)) {
            Transform(Buffer_);
            BufferLength_ = 0;
        }
    }
}

std::string SHA256::HexDigest() {
    uint64_t Bits = BitLength_;
    uint8_t Pad = 0x80;
    Update(&Pad, 1);
    uint8_t Zero = 0;
    while (BufferLength_ != 56) {
        Update(&Zero, 1);
    }
    uint8_t Length[8];
    for (int i = 0; i < 8; i++) {
        Length[i] = uint8_t(Bits >> (56 - 8 * i));
    }
    Update(Length, 8);

    static const char* Hex = "0123456789abcdef";
    std::string Out;
    Out.reserve(64);
    for (uint32_t Word : State_) {
        for (int Shift = 28; Shift >= 0; Shift -= 4) {
            Out += Hex[(Word >> Shift) & 0xf];
        }
    }
    return Out;
}

std::string SHA256Hex(const std::string& _Data) {
    SHA256 Hash;
    Hash.Update(_Data);
    return Hash.HexDigest();
}

std::string SHA256File(const std::string& _Path) {
    std::ifstream File(_Path, std::ios::binary);
    if (!File.is_open()) {
        return "";
    }
    SHA256 Hash;
    std::vector<char> Chunk(1 << 20);
    while (File) {
        File.read(Chunk.data(), Chunk.size());
        std::streamsize Got = File.gcount();
        if (Got > 0) {
            Hash.Update(Chunk.data(), size_t(Got));
        }
    }
    if (File.bad()) {
        return "";
    }
    return Hash.HexDigest();
}

}; // namespace Util
}; // namespace NES
}; // namespace BG
