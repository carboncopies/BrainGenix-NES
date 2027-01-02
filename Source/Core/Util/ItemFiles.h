//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Files inside the folder of a stored item (recordings, analyses).
    Additional Notes: The storage is writable for everyone, so nothing here follows a
        symlink in it. New items are written to <category>/.upload-<ID>/, which is renamed
        to <category>/<ID>/ when it is complete, so nobody ever sees half an item.
*/

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace BG {
namespace NES {
namespace Util {
namespace ItemFiles {

constexpr int64_t kUploadExpires_s = 24*3600; // an upload without new data for this long is removed

// The IDs that clients make for these items: a UUID in lower case.
bool ValidUUID(const std::string& _ID);

// A file descriptor that is closed when it goes out of scope.
struct File {
    int FD;
    explicit File(int _FD): FD(_FD) {}
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File();
};

// open() for a file in an item's folder; -1 when it can't, or when a symlink is on the way.
int OpenIn(const std::filesystem::path& _Folder, const std::string& _Name, int _Flags);

// -1 if it is not an open regular file.
int64_t SizeOf(int _FD);

bool WriteAll(int _FD, const std::string& _Data, int64_t _Offset);
bool ReadAll(int _FD, std::string& _Data, int64_t _Offset, int64_t _Length);

// Makes the folder for uploads of this item, and the category folder it is in.
// Removes uploads in it that stopped halfway, if they have only _Names in them.
bool StartUpload(const std::string& _Owner, const std::filesystem::path& _Upload, const std::vector<std::string>& _Names);

}; // namespace ItemFiles
}; // namespace Util
}; // namespace NES
}; // namespace BG
