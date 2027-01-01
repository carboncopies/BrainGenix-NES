//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: The files of stored recordings: <owner>/Recordings/<ID>/recording.h5.
    Additional Notes: A recording arrives in pieces. They go to Recordings/.upload-<ID>/,
        which is renamed to Recordings/<ID>/ when the file is complete and its checksum
        is right, so nobody ever sees half a recording. See Docs/Metadata.md.
*/

#pragma once

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace BG {
namespace NES {
namespace Util {
namespace Recordings {

constexpr int64_t kMaxPieceBytes = 64*1024*1024;
constexpr int64_t kMaxFileBytes = int64_t(8)*1024*1024*1024;
constexpr int64_t kUploadExpires_s = 24*3600; // an upload without new pieces for this long is removed
const std::string kFileName = "recording.h5";

// Recordings have the ID that the client made: a UUID in lower case.
bool ValidRecordingID(const std::string& _ID);

struct Piece {
    std::string Owner;      // user folder
    std::string ID;
    int64_t Offset = 0;     // of this piece in the file
    std::string Data;
    int64_t FileBytes = 0;  // of the whole file
    std::string SHA256;     // of the whole file
};

enum class PutResult { Stored, Complete, Refused, Failed };

// Writes one piece. Pieces come in order; sending one again does no harm, also the last
// one of a recording that is already complete. With the last piece the file is checked and
// _Metadata (a whole document, see Metadata::NewDocument) is written with it, after nes has
// got the file's name, size and checksum. _Why says what was Refused or Failed.
PutResult Put(const Piece& _Piece, nlohmann::json _Metadata, std::string& _Why);

// Reads at most _Length bytes from _Offset on. False, with the reason in _Why, if it can't.
bool Get(const std::string& _Owner, const std::string& _ID, int64_t _Offset, int64_t _Length,
         std::string& _Data, int64_t& _FileBytes, std::string& _Why);

}; // namespace Recordings
}; // namespace Util
}; // namespace NES
}; // namespace BG
