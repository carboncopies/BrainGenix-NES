//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Stored analyses: <owner>/Analyses/<ID>/scores.json and report.html.
    Additional Notes: An analysis compares stored recordings, and is made outside NES
        (data-science, analyse_recordings.py). What it compared is read from its scores.json,
        so the links in its metadata always agree with its content. See Docs/Metadata.md.
*/

#pragma once

#include <cstdint>
#include <map>
#include <string>

#include <nlohmann/json.hpp>

namespace BG {
namespace NES {
namespace Util {
namespace Analyses {

constexpr int64_t kMaxBytes = 32*1024*1024; // both files together
const std::string kScores = "scores.json";
const std::string kReport = "report.html";

enum class PutResult { Complete, Refused, Failed };

// The recordings that a scores.json compared, as the links of its metadata:
// {"recordings": [{"condition", "role": "ground_truth" or "submission", "id", "owner", "sha256"}]}.
// False, with the reason in _Why, if it is not an analysis or a recording is not stored here.
bool Links(const std::string& _Scores, nlohmann::json& _Links, std::string& _Why);

// Stores both files (name -> content) and _Metadata (a whole document, see
// Metadata::NewDocument), after its nes has got the files with size and checksum, and its
// links the recordings. An analysis is never overwritten; sending the same one again does no harm.
PutResult Put(const std::string& _Owner, const std::string& _ID, const std::map<std::string, std::string>& _Files,
              nlohmann::json _Metadata, std::string& _Why);

// Reads one of the two files. False, with the reason in _Why, if it can't.
bool Get(const std::string& _Owner, const std::string& _ID, const std::string& _Name, std::string& _Data, std::string& _Why);

}; // namespace Analyses
}; // namespace Util
}; // namespace NES
}; // namespace BG
