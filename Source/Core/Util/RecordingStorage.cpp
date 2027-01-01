//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <Util/RecordingStorage.h>
#include <Util/Metadata.h>
#include <Util/SHA256.h>
#include <Util/StoragePaths.h>

#include <algorithm>
#include <cerrno>
#include <ctime>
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

namespace {

const std::string kHDF5Signature("\x89HDF\r\n\x1a\n", 8);

// Closes the file when it goes out of scope.
struct File {
    int FD;
    explicit File(int _FD): FD(_FD) {}
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() { if (FD >= 0) close(FD); }
};

// The storage is writable for everyone, so never follow a symlink in it.
int OpenIn(const fs::path& _Folder, int _Flags) {
    File Parent(open(_Folder.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (Parent.FD < 0) return -1;
    File Folder(openat(Parent.FD, _Folder.filename().c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (Folder.FD < 0) return -1;
    return openat(Folder.FD, kFileName.c_str(), _Flags | O_NOFOLLOW | O_CLOEXEC, 0666);
}

int64_t SizeOf(int _FD) {
    struct stat Info;
    return (_FD >= 0 && fstat(_FD, &Info) == 0 && S_ISREG(Info.st_mode)) ? int64_t(Info.st_size) : -1;
}

bool WriteAll(int _FD, const std::string& _Data, int64_t _Offset) {
    size_t Done = 0;
    while (Done < _Data.size()) {
        ssize_t N = pwrite(_FD, _Data.data() + Done, _Data.size() - Done, off_t(_Offset + int64_t(Done)));
        if (N < 0 && errno == EINTR) continue;
        if (N <= 0) return false;
        Done += size_t(N);
    }
    return true;
}

// Removes what is left of uploads that stopped halfway, and nothing else.
void RemoveExpiredUploads(const fs::path& _Recordings) {
    std::error_code Error;
    for (fs::directory_iterator It(_Recordings, Error), End; !Error && It != End; It.increment(Error)) {
        const std::string Name = It->path().filename().string();
        if (!Meta::IsUploadFolder(Name) || !ValidRecordingID(Name.substr(Meta::kUploadPrefix.size()))) continue;
        struct stat Info;
        fs::path Part = It->path() / kFileName;
        if (lstat(Part.c_str(), &Info) != 0 && lstat(It->path().c_str(), &Info) != 0) continue;
        if (std::time(nullptr) - Info.st_mtime < kUploadExpires_s) continue;
        unlink(Part.c_str());
        unlink((It->path() / "metadata.json").c_str());
        rmdir(It->path().c_str()); // only when empty
    }
}

} // namespace


bool ValidRecordingID(const std::string& _ID) {
    static const std::regex UUID("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}");
    return std::regex_match(_ID, UUID);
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
        if (!Storage::EnsureUserRoot(_Piece.Owner)) {
            _Why = "cannot make the user's folder";
            return PutResult::Failed;
        }
        fs::create_directory(Final.parent_path(), Error);
        if (!Error) Storage::ApplyWorldRwx(Final.parent_path().string());
        RemoveExpiredUploads(Final.parent_path());
        fs::create_directory(Folder, Error);
        if (!Error) Storage::ApplyWorldRwx(Folder.string());
    }
    {
        File Part(OpenIn(Folder, O_RDWR | (_Piece.Offset == 0 ? O_CREAT : 0)));
        const int64_t Before = SizeOf(Part.FD);
        if (Before < 0) {
            _Why = _Piece.Offset == 0 ? "cannot make the file" : "there is no upload with this ID; start again with the first piece";
            return _Piece.Offset == 0 ? PutResult::Failed : PutResult::Refused;
        }
        if (_Piece.Offset > Before) {
            _Why = "a piece is missing: there are " + std::to_string(Before) + " bytes so far";
            return PutResult::Refused;
        }
        if (!WriteAll(Part.FD, _Piece.Data, _Piece.Offset)) {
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
    File Stored(OpenIn(Meta::ItemPath(Meta::Kind::Recording, _Owner, _ID), O_RDONLY));
    _FileBytes = SizeOf(Stored.FD);
    if (_FileBytes < 0 || _Offset > _FileBytes) {
        _Why = _FileBytes < 0 ? "the recording has no file" : "Offset is past the end of the file";
        return false;
    }
    _Data.assign(size_t(std::min({_Length, kMaxPieceBytes, _FileBytes - _Offset})), '\0');
    size_t Done = 0;
    while (Done < _Data.size()) {
        ssize_t N = pread(Stored.FD, _Data.data() + Done, _Data.size() - Done, off_t(_Offset + int64_t(Done)));
        if (N < 0 && errno == EINTR) continue;
        if (N <= 0) {
            _Why = "cannot read the file";
            return false;
        }
        Done += size_t(N);
    }
    return true;
}

}; // namespace Recordings
}; // namespace Util
}; // namespace NES
}; // namespace BG
