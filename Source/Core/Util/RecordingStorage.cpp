//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <Util/RecordingStorage.h>
#include <Util/ItemFiles.h>
#include <Util/Metadata.h>
#include <Util/SHA256.h>

#include <algorithm>
#include <filesystem>
#include <regex>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
namespace Meta = BG::NES::Util::Metadata;

namespace BG {
namespace NES {
namespace Util {
namespace Recordings {

using ItemFiles::File;
using ItemFiles::OpenIn;
using ItemFiles::SizeOf;

namespace {

const std::string kHDF5Signature("\x89HDF\r\n\x1a\n", 8);

} // namespace


bool ValidRecordingID(const std::string& _ID) {
    return ItemFiles::ValidUUID(_ID);
}

PutResult Put(const Piece& _Piece, nlohmann::json _Metadata, std::string& _Why) {
    static const std::regex Checksum("[0-9a-f]{64}");
    const int64_t Length = int64_t(_Piece.Data.size());
    const int64_t PieceEnd = _Piece.Offset + Length;
    if (!ValidRecordingID(_Piece.ID)) {
        _Why = "RecordingID must be a UUID in lower case";
    } else if (!std::regex_match(_Piece.SHA256, Checksum)) {
        _Why = "SHA256 must be 64 hexadecimal digits in lower case";
    } else if (_Piece.FileBytes < 1 || _Piece.FileBytes > kMaxFileBytes) {
        _Why = "FileBytes must be from 1 to " + std::to_string(kMaxFileBytes);
    } else if (Length < 1 || Length > kMaxPieceBytes || _Piece.Offset < 0 || PieceEnd > _Piece.FileBytes) {
        _Why = "the piece is empty, too large, or outside the file";
    } else if (_Piece.Offset == 0 && _Piece.Data.compare(0, kHDF5Signature.size(), kHDF5Signature) != 0) {
        _Why = "a recording must be an HDF5 file";
    }
    if (!_Why.empty()) return PutResult::Refused;

    const fs::path Final(Meta::ItemPath(Meta::Kind::Recording, _Piece.Owner, _Piece.ID));
    const fs::path Folder = Final.parent_path() / (Meta::kUploadPrefix + _Piece.ID);
    std::error_code Error;
    if (fs::exists(fs::symlink_status(Final, Error))) {
        // The reply to the last piece may have got lost, and the client sent it again.
        nlohmann::json Existing;
        if (PieceEnd == _Piece.FileBytes && Meta::Read(Meta::MetadataPath(Meta::Kind::Recording, _Piece.Owner, _Piece.ID), Existing)
            && Existing.contains("/nes/files/0/sha256"_json_pointer)
            && Existing["/nes/files/0/sha256"_json_pointer] == _Piece.SHA256) {
            return PutResult::Complete;
        }
        _Why = "there is already a recording with this ID";
        return PutResult::Refused;
    }

    if (_Piece.Offset == 0) {
        if (!ItemFiles::StartUpload(_Piece.Owner, Folder, {kFileName})) {
            _Why = "cannot make the folder for the recording";
            return PutResult::Failed;
        }
    }
    {
        File Part(OpenIn(Folder, kFileName, O_RDWR | (_Piece.Offset == 0 ? O_CREAT : 0)));
        const int64_t Before = SizeOf(Part.FD);
        if (Before < 0) {
            _Why = _Piece.Offset == 0 ? "cannot make the file" : "there is no upload with this ID; start again with the first piece";
            return _Piece.Offset == 0 ? PutResult::Failed : PutResult::Refused;
        }
        if (_Piece.Offset > Before) {
            _Why = "a piece is missing: there are " + std::to_string(Before) + " bytes so far";
            return PutResult::Refused;
        }
        if (!ItemFiles::WriteAll(Part.FD, _Piece.Data, _Piece.Offset)) {
            _Why = "cannot write the file (is the disk full?)";
            return PutResult::Failed;
        }
        if (PieceEnd < _Piece.FileBytes) return PutResult::Stored;
        if (SizeOf(Part.FD) != _Piece.FileBytes || fchmod(Part.FD, 0666) != 0 || fsync(Part.FD) != 0) {
            _Why = "the file is not complete; start again with the first piece";
            unlink((Folder / kFileName).c_str());
            return PutResult::Failed;
        }
    }

    if (SHA256File((Folder / kFileName).string()) != _Piece.SHA256) {
        _Why = "the checksum is wrong: the file was damaged on the way; start again with the first piece";
        unlink((Folder / kFileName).c_str());
        return PutResult::Refused;
    }
    nlohmann::json& Nes = _Metadata["nes"];
    Nes["files"] = nlohmann::json::array({{{"name", kFileName}, {"bytes", _Piece.FileBytes}, {"sha256", _Piece.SHA256}}});
    Nes["file_count"] = 1;
    Nes["total_bytes"] = _Piece.FileBytes;
    Nes["finished"] = Meta::NowUTC();
    if (!Meta::Update((Folder / "metadata.json").string(), [&](nlohmann::json& _Doc) { _Doc = _Metadata; return true; })) {
        _Why = "cannot write the metadata";
        return PutResult::Failed;
    }
    fs::rename(Folder, Final, Error);
    if (Error) {
        _Why = "cannot put the recording in its place: " + Error.message();
        return PutResult::Failed;
    }
    return PutResult::Complete;
}

bool Get(const std::string& _Owner, const std::string& _ID, int64_t _Offset, int64_t _Length,
         std::string& _Data, int64_t& _FileBytes, std::string& _Why) {
    if (!ValidRecordingID(_ID) || _Offset < 0 || _Length < 1) {
        _Why = "ID, Offset or Length is not valid";
        return false;
    }
    File Stored(OpenIn(Meta::ItemPath(Meta::Kind::Recording, _Owner, _ID), kFileName, O_RDONLY));
    _FileBytes = SizeOf(Stored.FD);
    if (_FileBytes < 0 || _Offset > _FileBytes) {
        _Why = _FileBytes < 0 ? "the recording has no file" : "Offset is past the end of the file";
        return false;
    }
    if (!ItemFiles::ReadAll(Stored.FD, _Data, _Offset, std::min({_Length, kMaxPieceBytes, _FileBytes - _Offset}))) {
        _Why = "cannot read the file";
        return false;
    }
    return true;
}

}; // namespace Recordings
}; // namespace Util
}; // namespace NES
}; // namespace BG
