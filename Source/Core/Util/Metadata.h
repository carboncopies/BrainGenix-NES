//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Metadata files of stored items (Netmorph outputs, saved
                 simulations, models, renders, Neuroglancer datasets,
                 recordings, analyses).
    Additional Notes: Format and rules in Docs/Metadata.md.
*/

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace BG {
namespace NES {
namespace Util {
namespace Metadata {

constexpr int kFormat = 1;
constexpr size_t kMaxUserSectionBytes = 64 * 1024;

enum class Kind { NetmorphOutput, SavedSimulation, Model, Renders, NeuroglancerDataset, Recording, Analysis, Unknown };

std::string KindName(Kind _Kind);
Kind KindFromName(const std::string& _Name);
// The folder under a user root that holds items of this kind.
std::string KindFolder(Kind _Kind);
// The kind whose items live in this folder (Unknown for others, e.g. Meshes).
Kind KindFromFolder(const std::string& _Folder);

// IDs are folder or file names: no separators, no "..", no leading '.',
// and never a metadata file name.
bool ValidID(const std::string& _ID);

// True for "<x>.metadata.json", "metadata.json" and their temporary files.
bool IsMetadataFile(const std::string& _FileName);

// Folders of recordings and analyses that are still being uploaded (Util/ItemFiles.h).
// Lists leave them out.
const std::string kUploadPrefix = ".upload-";
bool IsUploadFolder(const std::string& _Name);

// The stored item and its metadata file for this owner (no check that they exist).
std::string ItemPath(Kind _Kind, const std::string& _Owner, const std::string& _ID);
std::string MetadataPath(Kind _Kind, const std::string& _Owner, const std::string& _ID);

// The owners (user folders) that hold this item, sorted. Names that users
// choose (models) can be there for several. Symlinked folders are never followed.
std::vector<std::string> Owners(Kind _Kind, const std::string& _ID);

// The owner whose item a request means: the one in its optional Owner field;
// else _Preferred (who asks) if they have the item; else the only owner that
// has it. "" with the reason in _Why if there is none, or if several others
// have one: NES doesn't guess whose is meant.
std::string ResolveOwner(Kind _Kind, const std::string& _ID, const nlohmann::json& _Request,
                         const std::string& _Preferred, std::string& _Why);

// For a stored file (model, saved simulation): why it may not be replaced,
// because it is marked do_not_delete; "" if it may. The path may have "..".
std::string WhyProtected(const std::string& _FilePath);

// "" if missing or not a JSON object.
bool Read(const std::string& _MetadataPath, nlohmann::json& _Out);

// Read, change and write back under one process-wide lock. _Change returns
// false to leave the file as it was. A missing file starts as {}. The file is
// written to a temporary name and renamed, and made world-readable/writable
// like the rest of the shared storage.
bool Update(const std::string& _MetadataPath, const std::function<bool(nlohmann::json&)>& _Change);

// A new document: format, nes (kind, id, owner, created_by, created, versions),
// and empty client, user, links, changes.
nlohmann::json NewDocument(Kind _Kind, const std::string& _ID, const std::string& _Owner, const std::string& _CreatedBy);

// Writes the metadata of a new single-file item (saved simulation, model):
// nes (with the file's size and checksum, plus _ExtraNes), client, user, links.
bool WriteFileItem(Kind _Kind, const std::string& _Owner, const std::string& _ID, const std::string& _CreatedBy,
                   const nlohmann::json& _Client, const nlohmann::json& _User, const nlohmann::json& _Links,
                   const nlohmann::json& _ExtraNes = nlohmann::json::object());

// Starts the metadata of a folder item (renders) if it has none yet. Cheap
// when it exists, so callers may call it for every part they write.
bool EnsureFolderItem(Kind _Kind, const std::string& _Owner, const std::string& _ID, const std::string& _CreatedBy,
                      const nlohmann::json& _Links);

// Fills in what a new document has but _Doc lacks (for items made before
// metadata, the file starts "partial").
void EnsureSections(nlohmann::json& _Doc, Kind _Kind, const std::string& _ID, const std::string& _Owner);

// Each regular file in _Dir (not metadata files, no symlinks) with name, bytes
// and, if _Checksums, sha256. Sets files, file_count and total_bytes in _Nes.
void SetFileList(nlohmann::json& _Nes, const std::string& _Dir, bool _Checksums);
// One file (a saved simulation or model).
void SetSingleFile(nlohmann::json& _Nes, const std::string& _Path, bool _Checksums);
// Only file_count and total_bytes, of all files below _Dir (renders, datasets).
void SetFileCounts(nlohmann::json& _Nes, const std::string& _Dir);

void AppendChange(nlohmann::json& _Doc, const std::string& _Who, const std::string& _What);

// UTC, ISO 8601, seconds.
std::string NowUTC();

// "" if _Value is a valid cell_types value, else why not.
std::string CheckCellTypes(const nlohmann::json& _Value);

// "" if these user fields may be set, else why not. Checks cell_types and,
// against _Current, the size of the resulting user section.
std::string CheckUserFields(const nlohmann::json& _Fields, const nlohmann::json& _CurrentUser);

// The optional metadata fields of a request that creates an item:
// ClientContext (object), Metadata (object: first user fields) and, if
// _AllowCellTypesFromRegions, CellTypesFromRegions (bool). False, with the
// reason in _Why, if any is malformed.
bool ParseCreateRequest(const nlohmann::json& _Request, nlohmann::json& _ClientContext, nlohmann::json& _UserFields,
                        bool& _CellTypesFromRegions, std::string& _Why, bool _AllowCellTypesFromRegions = true);

// Netmorph's randomseed= setting in a model text, if it has one.
bool ModelRandomSeed(const std::string& _ModelText, int64_t& _Seed);

// --- Walking the stored items (Storage/List and Manage/ListExperiments) ---

// Calls _Visit for every entry directly in a user root's category folders
// (and, with Category "Other", for anything else directly in a user root),
// skipping symlinks and metadata files. _OwnerFilter "" = all owners.
// _Visit returns false to stop the walk.
void ForEachStoredEntry(const std::string& _OwnerFilter,
                        const std::function<bool(const std::string& _Owner, const std::string& _Category,
                                                 const std::filesystem::directory_entry& _Entry)>& _Visit,
                        std::error_code& _Error);

// The category folders NES writes under a user root.
bool IsKnownCategory(const std::string& _Folder);

}; // namespace Metadata
}; // namespace Util
}; // namespace NES
}; // namespace BG
