//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <Util/AnalysisStorage.h>
#include <Util/ItemFiles.h>
#include <Util/Metadata.h>
#include <Util/SHA256.h>

#include <filesystem>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
namespace Meta = BG::NES::Util::Metadata;

namespace BG {
namespace NES {
namespace Util {
namespace Analyses {

bool Links(const std::string& _Scores, nlohmann::json& _Links, std::string& _Why) {
    const nlohmann::json Scores = nlohmann::json::parse(_Scores, nullptr, false);
    if (!Scores.is_object() || !Scores.contains("kind") || Scores["kind"] != "Analysis"
        || !Scores.contains("conditions") || !Scores["conditions"].is_object() || Scores["conditions"].empty()) {
        _Why = kScores + " is not the JSON of an analysis";
        return false;
    }
    nlohmann::json Recordings = nlohmann::json::array();
    for (const auto& [Condition, Pair] : Scores["conditions"].items()) {
        for (const char* Role : {"ground_truth", "submission"}) {
            if (!Pair.is_object() || !Pair.contains(Role) || !Pair[Role].is_object() || !Pair[Role].contains("id")
                || !Pair[Role]["id"].is_string() || !ItemFiles::ValidUUID(Pair[Role]["id"].get<std::string>())) {
                _Why = kScores + " doesn't give the ID of the " + Role + " recording, " + Condition;
                return false;
            }
            const std::string ID = Pair[Role]["id"].get<std::string>();
            // IDs of recordings are unique, so there is at most one owner.
            const std::vector<std::string> Owners = Meta::Owners(Meta::Kind::Recording, ID);
            nlohmann::json Doc;
            if (Owners.empty() || !Meta::Read(Meta::MetadataPath(Meta::Kind::Recording, Owners[0], ID), Doc)) {
                _Why = "there is no stored recording " + ID;
                return false;
            }
            nlohmann::json Link = {{"condition", Condition}, {"role", Role}, {"id", ID}, {"owner", Owners[0]}};
            const auto Checksum = "/nes/files/0/sha256"_json_pointer;
            if (Doc.contains(Checksum)) {
                Link["sha256"] = Doc[Checksum];
                if (Pair[Role].contains("sha256") && Pair[Role]["sha256"].is_string() && Pair[Role]["sha256"] != Doc[Checksum]) {
                    _Why = "the analysis was made from another file than the stored recording " + ID;
                    return false;
                }
            }
            Recordings.push_back(Link);
        }
    }
    _Links = {{"recordings", Recordings}};
    return true;
}

PutResult Put(const std::string& _Owner, const std::string& _ID, const std::map<std::string, std::string>& _Files,
              nlohmann::json _Metadata, std::string& _Why) {
    int64_t Total = 0;
    nlohmann::json List = nlohmann::json::array();
    for (const auto& [Name, Data] : _Files) {
        Total += int64_t(Data.size());
        List.push_back({{"name", Name}, {"bytes", Data.size()}, {"sha256", SHA256Hex(Data)}});
    }
    if (!ItemFiles::ValidUUID(_ID)) {
        _Why = "AnalysisID must be a UUID in lower case";
    } else if (_Files.size() != 2 || !_Files.count(kScores) || !_Files.count(kReport)
               || _Files.at(kScores).empty() || _Files.at(kReport).empty()) {
        _Why = "an analysis has two files: " + kScores + " and " + kReport;
    } else if (Total > kMaxBytes) {
        _Why = "the files are larger than " + std::to_string(kMaxBytes) + " bytes together";
    }
    if (!_Why.empty()) return PutResult::Refused;

    const fs::path Final(Meta::ItemPath(Meta::Kind::Analysis, _Owner, _ID));
    std::error_code Error;
    if (fs::exists(fs::symlink_status(Final, Error))) {
        // The reply may have got lost, and the client sent it again.
        nlohmann::json Existing;
        if (Meta::Read(Meta::MetadataPath(Meta::Kind::Analysis, _Owner, _ID), Existing)
            && Existing.contains("/nes/files"_json_pointer) && Existing["/nes/files"_json_pointer] == List) {
            return PutResult::Complete;
        }
        _Why = "there is already an analysis with this ID";
        return PutResult::Refused;
    }
    if (!Links(_Files.at(kScores), _Metadata["links"], _Why)) return PutResult::Refused;

    const fs::path Folder = Final.parent_path() / (Meta::kUploadPrefix + _ID);
    bool Written = ItemFiles::StartUpload(_Owner, Folder, {kScores, kReport});
    for (const auto& [Name, Data] : _Files) {
        if (!Written) break;
        ItemFiles::File Part(ItemFiles::OpenIn(Folder, Name, O_WRONLY | O_CREAT | O_TRUNC));
        Written = Part.FD >= 0 && ItemFiles::WriteAll(Part.FD, Data, 0) && fchmod(Part.FD, 0666) == 0 && fsync(Part.FD) == 0;
    }
    nlohmann::json& Nes = _Metadata["nes"];
    Nes["files"] = List;
    Nes["file_count"] = List.size();
    Nes["total_bytes"] = Total;
    Nes["finished"] = Meta::NowUTC();
    if (!Written || !Meta::Update((Folder / "metadata.json").string(), [&](nlohmann::json& _Doc) { _Doc = _Metadata; return true; })) {
        _Why = "cannot write the files (is the disk full?)";
        return PutResult::Failed;
    }
    fs::rename(Folder, Final, Error);
    if (Error) {
        _Why = "cannot put the analysis in its place: " + Error.message();
        return PutResult::Failed;
    }
    return PutResult::Complete;
}

bool Get(const std::string& _Owner, const std::string& _ID, const std::string& _Name, std::string& _Data, std::string& _Why) {
    if (!ItemFiles::ValidUUID(_ID) || (_Name != kScores && _Name != kReport)) {
        _Why = "ID is not valid, or Name is not " + kScores + " or " + kReport;
        return false;
    }
    ItemFiles::File Stored(ItemFiles::OpenIn(Meta::ItemPath(Meta::Kind::Analysis, _Owner, _ID), _Name, O_RDONLY));
    const int64_t Bytes = ItemFiles::SizeOf(Stored.FD);
    if (Bytes < 0 || Bytes > kMaxBytes || !ItemFiles::ReadAll(Stored.FD, _Data, 0, Bytes)) {
        _Why = "cannot read " + _Name + " of this analysis";
        return false;
    }
    return true;
}

}; // namespace Analyses
}; // namespace Util
}; // namespace NES
}; // namespace BG
