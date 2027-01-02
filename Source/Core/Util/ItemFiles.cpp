//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <Util/ItemFiles.h>
#include <Util/Metadata.h>
#include <Util/StoragePaths.h>

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <regex>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
namespace Meta = BG::NES::Util::Metadata;

namespace BG {
namespace NES {
namespace Util {
namespace ItemFiles {

namespace {

// Removes what is left of uploads that stopped halfway, and nothing else.
void RemoveExpiredUploads(const fs::path& _Category, const std::vector<std::string>& _Names) {
    std::error_code Error;
    for (fs::directory_iterator It(_Category, Error), End; !Error && It != End; It.increment(Error)) {
        const std::string Name = It->path().filename().string();
        if (!Meta::IsUploadFolder(Name) || !ValidUUID(Name.substr(Meta::kUploadPrefix.size()))) continue;
        struct stat Info;
        if (lstat(It->path().c_str(), &Info) != 0 || !S_ISDIR(Info.st_mode)) continue;
        std::time_t Newest = 0;
        for (const std::string& Part : _Names) {
            struct stat PartInfo;
            if (lstat((It->path() / Part).c_str(), &PartInfo) == 0) Newest = std::max(Newest, PartInfo.st_mtime);
        }
        if (std::time(nullptr) - (Newest ? Newest : Info.st_mtime) < kUploadExpires_s) continue;
        for (const std::string& Part : _Names) unlink((It->path() / Part).c_str());
        unlink((It->path() / "metadata.json").c_str());
        rmdir(It->path().c_str()); // only when empty
    }
}

} // namespace


bool ValidUUID(const std::string& _ID) {
    static const std::regex UUID("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}");
    return std::regex_match(_ID, UUID);
}

File::~File() {
    if (FD >= 0) close(FD);
}

int OpenIn(const fs::path& _Folder, const std::string& _Name, int _Flags) {
    File Parent(open(_Folder.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (Parent.FD < 0) return -1;
    File Folder(openat(Parent.FD, _Folder.filename().c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (Folder.FD < 0) return -1;
    return openat(Folder.FD, _Name.c_str(), _Flags | O_NOFOLLOW | O_CLOEXEC, 0666);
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

bool ReadAll(int _FD, std::string& _Data, int64_t _Offset, int64_t _Length) {
    _Data.assign(size_t(_Length), '\0');
    size_t Done = 0;
    while (Done < _Data.size()) {
        ssize_t N = pread(_FD, _Data.data() + Done, _Data.size() - Done, off_t(_Offset + int64_t(Done)));
        if (N < 0 && errno == EINTR) continue;
        if (N <= 0) return false;
        Done += size_t(N);
    }
    return true;
}

bool StartUpload(const std::string& _Owner, const fs::path& _Upload, const std::vector<std::string>& _Names) {
    if (!Storage::EnsureUserRoot(_Owner)) return false;
    std::error_code Error;
    // The folders are made world-writable only when they are new: ApplyWorldRwx of a symlink would follow it.
    if (fs::create_directory(_Upload.parent_path(), Error)) Storage::ApplyWorldRwx(_Upload.parent_path().string());
    RemoveExpiredUploads(_Upload.parent_path(), _Names);
    if (fs::create_directory(_Upload, Error)) Storage::ApplyWorldRwx(_Upload.string());
    return fs::is_directory(fs::symlink_status(_Upload, Error));
}

}; // namespace ItemFiles
}; // namespace Util
}; // namespace NES
}; // namespace BG
