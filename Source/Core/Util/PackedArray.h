//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Compact, exact form of a float array inside a JSON response.
    Additional Notes: As JSON text a float takes about 19 characters. Packed, the
        voltages of a recording are about 6 times smaller and 4 times faster to get.
*/

#pragma once

#include <vector>

#include <nlohmann/json.hpp>

namespace BG {
namespace NES {
namespace Util {

/**
 * {"Encoding": "f32-shuffle-zlib-base64", "Length": N, "Data": "..."}
 *
 * To read it: decode base64, decompress with zlib to 4*N bytes, and take value i from
 * the bytes i, N+i, 2*N+i and 3*N+i (a little-endian 32-bit float). Keeping the first
 * bytes of all values together, then the second bytes etc. makes them compress better.
 * In Python: numpy.frombuffer(zlib.decompress(base64.b64decode(Data)), "u1")
 *                 .reshape(4, N).T.copy().view("<f4").ravel()
 * Throws std::runtime_error if zlib fails.
 */
nlohmann::json PackArray(const std::vector<float>& _Values);

}; // namespace Util
}; // namespace NES
}; // namespace BG
