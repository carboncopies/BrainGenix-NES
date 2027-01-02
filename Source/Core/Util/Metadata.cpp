#include <Util/Metadata.h>

#include <Util/SHA256.h>
#include <Util/StoragePaths.h>
#include <Version.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <vector>

#include <unistd.h>

namespace fs = std::filesystem;

namespace BG {
namespace NES {
namespace Util {
namespace Metadata {

namespace {

std::mutex UpdateMtx_; // One read-modify-write of any metadata file at a time.
std::atomic<uint64_t> TempCounter_{0};

const std::set<std::string> kKnownCategories = {"SavedSimulations", "Models", "NeuroglancerDatasets", "Renders", "Meshes", "NetmorphOutput", "Recordings", "Analyses"};

bool EndsWith(const std::string& _S, const std::string& _Suffix) {
    return _S.size() >= _Suffix.size() && _S.compare(_S.size() - _Suffix.size(), _Suffix.size(), _Suffix) == 0;
}

// A real directory or file, not a symlink.
bool IsReal(const fs::path& _Path, bool _Directory) {
    std::error_code Error;
    fs::file_status Status = fs::symlink_status(_Path, Error);
    if (Error) {
        return false;
    }
    return _Directory ? fs::is_directory(Status) : fs::is_regular_file(Status);
}

bool ItemIsDirectory(Kind _Kind) {
    return _Kind == Kind::NetmorphOutput || _Kind == Kind::Renders || _Kind == Kind::NeuroglancerDataset
        || _Kind == Kind::Recording || _Kind == Kind::Analysis;
}

// Whether this user's folder has the item (no symlinks on the way).
bool Holds(Kind _Kind, const std::string& _User, const std::string& _ID) {
    fs::path UserDir(Storage::UserRoot(_User));
    return IsReal(UserDir, true) && IsReal(UserDir / KindFolder(_Kind), true)
        && IsReal(ItemPath(_Kind, _User, _ID), ItemIsDirectory(_Kind));
}

} // namespace


std::string KindName(Kind _Kind) {
    switch (_Kind) {
    case Kind::NetmorphOutput: return "NetmorphOutput";
    case Kind::SavedSimulation: return "SavedSimulation";
    case Kind::Model: return "Model";
    case Kind::Renders: return "Renders";
    case Kind::NeuroglancerDataset: return "NeuroglancerDataset";
    case Kind::Recording: return "Recording";
    case Kind::Analysis: return "Analysis";
    default: return "";
    }
}

Kind KindFromName(const std::string& _Name) {
    for (Kind K : {Kind::NetmorphOutput, Kind::SavedSimulation, Kind::Model, Kind::Renders, Kind::NeuroglancerDataset, Kind::Recording, Kind::Analysis}) {
        if (_Name == KindName(K)) {
            return K;
        }
    }
    return Kind::Unknown;
}

std::string KindFolder(Kind _Kind) {
    switch (_Kind) {
    case Kind::NetmorphOutput: return "NetmorphOutput";
    case Kind::SavedSimulation: return "SavedSimulations";
    case Kind::Model: return "Models";
    case Kind::Renders: return "Renders";
    case Kind::NeuroglancerDataset: return "NeuroglancerDatasets";
    case Kind::Recording: return "Recordings";
    case Kind::Analysis: return "Analyses";
    default: return "";
    }
}

Kind KindFromFolder(const std::string& _Folder) {
    for (Kind K : {Kind::NetmorphOutput, Kind::SavedSimulation, Kind::Model, Kind::Renders, Kind::NeuroglancerDataset, Kind::Recording, Kind::Analysis}) {
        if (_Folder == KindFolder(K)) {
            return K;
        }
    }
    return Kind::Unknown;
}

bool ValidID(const std::string& _ID) {
    if (_ID.empty() || _ID.size() > 200 || _ID[0] == '.') {
        return false;
    }
    if (_ID.find("..") != std::string::npos || IsMetadataFile(_ID)) {
        return false;
    }
    for (unsigned char C : _ID) {
        if (C == '/' || C == '\\' || C < 32 || C == 127) {
            return false;
        }
    }
    return true;
}

bool IsMetadataFile(const std::string& _FileName) {
    if (_FileName == "metadata.json" || EndsWith(_FileName, ".metadata.json")) {
        return true;
    }
    // Temporary files from Update: "<metadata file>.tmp.<pid>.<n>"
    return _FileName.find("metadata.json.tmp.") != std::string::npos;
}

bool IsUploadFolder(const std::string& _Name) {
    return _Name.compare(0, kUploadPrefix.size(), kUploadPrefix) == 0;
}

std::string ItemPath(Kind _Kind, const std::string& _Owner, const std::string& _ID) {
    fs::path Path = fs::path(Storage::UserRoot(_Owner)) / KindFolder(_Kind) / _ID;
    if (_Kind == Kind::SavedSimulation) {
        Path += ".NES";
    }
    return Path.string();
}

std::string MetadataPath(Kind _Kind, const std::string& _Owner, const std::string& _ID) {
    std::string Item = ItemPath(_Kind, _Owner, _ID);
    if (ItemIsDirectory(_Kind)) {
        return (fs::path(Item) / "metadata.json").string();
    }
    return Item + ".metadata.json";
}

std::vector<std::string> Owners(Kind _Kind, const std::string& _ID) {
    std::vector<std::string> Found;
    if (_Kind == Kind::Unknown || !ValidID(_ID)) {
        return Found;
    }
    std::error_code Error;
    fs::directory_iterator It(Storage::GetOutputBasePath(), Error), End;
    for (; !Error && It != End; It.increment(Error)) {
        std::string User = It->path().filename().string();
        if (User == Storage::SanitizeUsername(User) && Holds(_Kind, User, _ID)) {
            Found.push_back(User);
        }
    }
    std::sort(Found.begin(), Found.end());
    return Found;
}

std::string ResolveOwner(Kind _Kind, const std::string& _ID, const nlohmann::json& _Request,
                         const std::string& _Preferred, std::string& _Why) {
    _Why.clear();
    const std::string Item = "stored " + KindName(_Kind) + " '" + _ID + "'";
    if (_Kind == Kind::Unknown || !ValidID(_ID)) {
        _Why = "no " + Item;
        return "";
    }
    if (_Request.is_object() && _Request.contains("Owner") && !_Request["Owner"].is_null() && _Request["Owner"] != "") {
        if (!_Request["Owner"].is_string()) {
            _Why = "Owner must be a user name";
            return "";
        }
        std::string Owner = _Request["Owner"].get<std::string>();
        if (Owner != Storage::SanitizeUsername(Owner) || !Holds(_Kind, Owner, _ID)) {
            _Why = "no " + Item + " of owner '" + Owner + "'";
            return "";
        }
        return Owner;
    }
    std::string Preferred = _Preferred.empty() ? "" : Storage::SanitizeUsername(_Preferred);
    if (!Preferred.empty() && Holds(_Kind, Preferred, _ID)) {
        return Preferred;
    }
    std::vector<std::string> Found = Owners(_Kind, _ID);
    if (Found.size() == 1) {
        return Found[0];
    }
    if (Found.empty()) {
        _Why = "no " + Item;
        return "";
    }
    std::string Names;
    for (const std::string& Name : Found) {
        Names += (Names.empty() ? "" : ", ") + Name;
    }
    _Why = "several owners have a " + Item + " (" + Names + "): say whose with Owner";
    return "";
}

std::string WhyProtected(const std::string& _FilePath) {
    std::error_code Error;
    fs::path Path = fs::weakly_canonical(_FilePath, Error);
    if (Error || !fs::exists(Path, Error)) {
        return "";
    }
    nlohmann::json Doc;
    if (!Read(Path.string() + ".metadata.json", Doc) || !Doc.contains("do_not_delete") || !Doc["do_not_delete"].is_object()) {
        return "";
    }
    const nlohmann::json& Mark = Doc["do_not_delete"];
    if (!Mark.contains("value") || Mark["value"] != true) {
        return "";
    }
    auto Text = [&](const char* _Key) {
        return Mark.contains(_Key) && Mark[_Key].is_string() ? Mark[_Key].get<std::string>() : std::string();
    };
    std::string Why = "'" + Path.filename().string() + "' is marked do_not_delete";
    if (!Text("set_by").empty()) {
        Why += " by " + Text("set_by");
    }
    if (!Text("reason").empty()) {
        Why += " (" + Text("reason") + ")";
    }
    return Why + ", so it can't be replaced: use another name, or clear the mark first";
}

bool Read(const std::string& _MetadataPath, nlohmann::json& _Out) {
    if (!IsReal(_MetadataPath, false)) {
        return false;
    }
    std::ifstream File(_MetadataPath);
    if (!File.is_open()) {
        return false;
    }
    nlohmann::json Doc = nlohmann::json::parse(File, nullptr, false);
    if (Doc.is_discarded() || !Doc.is_object()) {
        return false;
    }
    _Out = std::move(Doc);
    return true;
}

bool Update(const std::string& _MetadataPath, const std::function<bool(nlohmann::json&)>& _Change) {
    std::lock_guard<std::mutex> Lock(UpdateMtx_);

    // Never write through a symlink (the storage is world-writable).
    std::error_code Error;
    fs::file_status Status = fs::symlink_status(_MetadataPath, Error);
    if (!Error && fs::is_symlink(Status)) {
        return false;
    }

    nlohmann::json Doc = nlohmann::json::object();
    Read(_MetadataPath, Doc);
    if (!_Change(Doc)) {
        return false;
    }

    std::string Temp = _MetadataPath + ".tmp." + std::to_string(getpid()) + "." + std::to_string(TempCounter_++);
    {
        std::ofstream File(Temp, std::ios::trunc);
        if (!File.is_open()) {
            return false;
        }
        File << Doc.dump(2) << '\n';
        File.close();
        if (File.fail()) {
            fs::remove(Temp, Error);
            return false;
        }
    }
    // Like the rest of the shared storage: any OS user's NES may update it.
    fs::permissions(Temp, fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read
                    | fs::perms::group_write | fs::perms::others_read | fs::perms::others_write,
                    fs::perm_options::replace, Error);
    Error.clear();
    fs::rename(Temp, _MetadataPath, Error);
    if (Error) {
        std::error_code Ignored;
        fs::remove(Temp, Ignored);
        return false;
    }
    return true;
}

std::string NowUTC() {
    std::time_t T = std::time(nullptr);
    std::tm UTC;
    gmtime_r(&T, &UTC);
    std::ostringstream Out;
    Out << std::put_time(&UTC, "%Y-%m-%dT%H:%M:%SZ");
    return Out.str();
}

nlohmann::json NewDocument(Kind _Kind, const std::string& _ID, const std::string& _Owner, const std::string& _CreatedBy) {
    nlohmann::json Doc;
    Doc["format"] = kFormat;
    nlohmann::json& Nes = Doc["nes"];
    Nes["kind"] = KindName(_Kind);
    Nes["id"] = _ID;
    Nes["owner"] = _Owner;
    Nes["created_by"] = _CreatedBy;
    Nes["created"] = NowUTC();
    Nes["nes_version"] = VERSION;
    Nes["netmorph_version"] = NETMORPH_VERSION;
    Doc["client"] = nlohmann::json::object();
    Doc["user"] = nlohmann::json::object();
    Doc["links"] = nlohmann::json::object();
    Doc["changes"] = nlohmann::json::array();
    return Doc;
}

bool WriteFileItem(Kind _Kind, const std::string& _Owner, const std::string& _ID, const std::string& _CreatedBy,
                   const nlohmann::json& _Client, const nlohmann::json& _User, const nlohmann::json& _Links,
                   const nlohmann::json& _ExtraNes) {
    if (!ValidID(_ID)) {
        return false;
    }
    nlohmann::json Doc = NewDocument(_Kind, _ID, _Owner, _CreatedBy);
    for (const auto& Item : _ExtraNes.items()) {
        Doc["nes"][Item.key()] = Item.value();
    }
    SetSingleFile(Doc["nes"], ItemPath(_Kind, _Owner, _ID), true);
    Doc["client"] = _Client.is_object() ? _Client : nlohmann::json::object();
    Doc["user"] = _User.is_object() ? _User : nlohmann::json::object();
    Doc["links"] = _Links.is_object() ? _Links : nlohmann::json::object();
    // A file saved again under the same name keeps its marks, user fields
    // set later and history; the rest describes the new file.
    return Update(MetadataPath(_Kind, _Owner, _ID), [&](nlohmann::json& _Old) {
        if (_Old.is_object() && !_Old.empty()) {
            if (_Old.contains("do_not_delete")) {
                Doc["do_not_delete"] = _Old["do_not_delete"];
            }
            if (_Old.contains("user") && _Old["user"].is_object()) {
                nlohmann::json User = _Old["user"];
                for (const auto& Item : Doc["user"].items()) {
                    User[Item.key()] = Item.value();
                }
                Doc["user"] = User;
            }
            if (_Old.contains("changes") && _Old["changes"].is_array()) {
                Doc["changes"] = _Old["changes"];
            }
            AppendChange(Doc, _CreatedBy, "saved again; nes, client and links describe the new file");
        }
        _Old = Doc;
        return true;
    });
}

bool EnsureFolderItem(Kind _Kind, const std::string& _Owner, const std::string& _ID, const std::string& _CreatedBy,
                      const nlohmann::json& _Links) {
    if (!ValidID(_ID)) {
        return false;
    }
    std::string Path = MetadataPath(_Kind, _Owner, _ID);
    nlohmann::json Existing;
    if (Read(Path, Existing)) {
        return true;
    }
    return Update(Path, [&](nlohmann::json& _Doc) {
        if (!_Doc.empty()) {
            return false; // written meanwhile
        }
        _Doc = NewDocument(_Kind, _ID, _Owner, _CreatedBy);
        _Doc["links"] = _Links;
        return true;
    });
}

void EnsureSections(nlohmann::json& _Doc, Kind _Kind, const std::string& _ID, const std::string& _Owner) {
    if (!_Doc.is_object()) {
        _Doc = nlohmann::json::object();
    }
    if (!_Doc.contains("format")) {
        _Doc["format"] = kFormat;
    }
    if (!_Doc.contains("nes") || !_Doc["nes"].is_object()) {
        nlohmann::json Nes;
        Nes["kind"] = KindName(_Kind);
        Nes["id"] = _ID;
        Nes["owner"] = _Owner;
        Nes["partial"] = true; // made before metadata existed: only what is certain
        _Doc["nes"] = Nes;
    }
    for (const char* Section : {"client", "user", "links"}) {
        if (!_Doc.contains(Section) || !_Doc[Section].is_object()) {
            _Doc[Section] = nlohmann::json::object();
        }
    }
    if (!_Doc.contains("changes") || !_Doc["changes"].is_array()) {
        _Doc["changes"] = nlohmann::json::array();
    }
}

void SetSingleFile(nlohmann::json& _Nes, const std::string& _Path, bool _Checksums) {
    std::error_code Error;
    nlohmann::json Entry;
    Entry["name"] = fs::path(_Path).filename().string();
    uintmax_t Bytes = fs::file_size(_Path, Error);
    Entry["bytes"] = Error ? 0 : uint64_t(Bytes);
    if (_Checksums) {
        Entry["sha256"] = SHA256File(_Path);
    }
    _Nes["files"] = nlohmann::json::array({Entry});
    _Nes["file_count"] = 1;
    _Nes["total_bytes"] = Entry["bytes"];
}

void SetFileList(nlohmann::json& _Nes, const std::string& _Dir, bool _Checksums) {
    nlohmann::json Files = nlohmann::json::array();
    uint64_t Total = 0;
    std::vector<fs::path> Paths;
    std::error_code Error;
    fs::directory_iterator It(_Dir, Error), End;
    for (; !Error && It != End; It.increment(Error)) {
        std::error_code EntryError;
        if (It->is_symlink(EntryError) || !It->is_regular_file(EntryError)) {
            continue;
        }
        if (IsMetadataFile(It->path().filename().string())) {
            continue;
        }
        Paths.push_back(It->path());
    }
    std::sort(Paths.begin(), Paths.end());
    for (const fs::path& Path : Paths) {
        std::error_code SizeError;
        uintmax_t Bytes = fs::file_size(Path, SizeError);
        if (SizeError) {
            continue; // removed meanwhile
        }
        nlohmann::json Entry;
        Entry["name"] = Path.filename().string();
        Entry["bytes"] = uint64_t(Bytes);
        if (_Checksums) {
            Entry["sha256"] = SHA256File(Path.string());
        }
        Total += Bytes;
        Files.push_back(Entry);
    }
    _Nes["file_count"] = Files.size();
    _Nes["total_bytes"] = Total;
    _Nes["files"] = Files;
}

void SetFileCounts(nlohmann::json& _Nes, const std::string& _Dir) {
    uint64_t Count = 0, Total = 0;
    std::error_code Error;
    fs::recursive_directory_iterator It(_Dir, fs::directory_options::skip_permission_denied, Error), End;
    for (; !Error && It != End; It.increment(Error)) {
        std::error_code EntryError;
        if (It->is_symlink(EntryError)) {
            if (It->is_directory(EntryError)) {
                It.disable_recursion_pending();
            }
            continue;
        }
        if (It->is_regular_file(EntryError) && !IsMetadataFile(It->path().filename().string())) {
            uintmax_t Bytes = It->file_size(EntryError);
            if (!EntryError) {
                Count++;
                Total += Bytes;
            }
        }
    }
    _Nes["file_count"] = Count;
    _Nes["total_bytes"] = Total;
}

void AppendChange(nlohmann::json& _Doc, const std::string& _Who, const std::string& _What) {
    if (!_Doc.contains("changes") || !_Doc["changes"].is_array()) {
        _Doc["changes"] = nlohmann::json::array();
    }
    _Doc["changes"].push_back({{"who", _Who}, {"when", NowUTC()}, {"what", _What}});
}

std::string CheckCellTypes(const nlohmann::json& _Value) {
    if (!_Value.is_object()) {
        return "cell_types must be an object {\"by\": \"region\" or \"neuron\", \"map\": {name: type}}";
    }
    if (!_Value.contains("by") || !_Value["by"].is_string()
        || (_Value["by"] != "region" && _Value["by"] != "neuron")) {
        return "cell_types.by must be \"region\" or \"neuron\"";
    }
    if (!_Value.contains("map") || !_Value["map"].is_object()) {
        return "cell_types.map must be an object mapping names to cell types";
    }
    for (const auto& Item : _Value["map"].items()) {
        if (!Item.value().is_string() || Item.value().get<std::string>().empty()) {
            return "cell_types.map['" + Item.key() + "'] must be a non-empty string";
        }
    }
    return "";
}

std::string CheckUserFields(const nlohmann::json& _Fields, const nlohmann::json& _CurrentUser) {
    if (!_Fields.is_object()) {
        return "Fields must be an object";
    }
    if (_Fields.contains("cell_types")) {
        std::string Why = CheckCellTypes(_Fields["cell_types"]);
        if (!Why.empty()) {
            return Why;
        }
    }
    if (_Fields.contains("tags")) {
        const nlohmann::json& Tags = _Fields["tags"];
        if (!Tags.is_array() || !std::all_of(Tags.begin(), Tags.end(), [](const nlohmann::json& T) { return T.is_string(); })) {
            return "tags must be a list of strings";
        }
    }
    nlohmann::json Merged = _CurrentUser.is_object() ? _CurrentUser : nlohmann::json::object();
    for (const auto& Item : _Fields.items()) {
        Merged[Item.key()] = Item.value();
    }
    if (Merged.dump().size() > kMaxUserSectionBytes) {
        return "the user section would exceed " + std::to_string(kMaxUserSectionBytes / 1024)
            + " KB; store data in files, and results and labels in metadata";
    }
    return "";
}

bool ParseCreateRequest(const nlohmann::json& _Request, nlohmann::json& _ClientContext, nlohmann::json& _UserFields,
                        bool& _CellTypesFromRegions, std::string& _Why, bool _AllowCellTypesFromRegions) {
    _ClientContext = nlohmann::json::object();
    _UserFields = nlohmann::json::object();
    _CellTypesFromRegions = false;
    if (_Request.contains("ClientContext") && !_Request["ClientContext"].is_null()) {
        if (!_Request["ClientContext"].is_object()) {
            _Why = "ClientContext must be an object";
            return false;
        }
        _ClientContext = _Request["ClientContext"];
        if (_ClientContext.dump().size() > kMaxUserSectionBytes) {
            _Why = "ClientContext is larger than " + std::to_string(kMaxUserSectionBytes / 1024) + " KB";
            return false;
        }
    }
    if (_Request.contains("Metadata") && !_Request["Metadata"].is_null()) {
        _Why = CheckUserFields(_Request["Metadata"], nlohmann::json::object());
        if (!_Why.empty()) {
            _Why = "Metadata: " + _Why;
            return false;
        }
        _UserFields = _Request["Metadata"];
    }
    if (_Request.contains("CellTypesFromRegions")) {
        if (!_AllowCellTypesFromRegions) {
            _Why = "CellTypesFromRegions applies to Netmorph/StartSimulation only";
            return false;
        }
        if (!_Request["CellTypesFromRegions"].is_boolean()) {
            _Why = "CellTypesFromRegions must be true or false";
            return false;
        }
        _CellTypesFromRegions = _Request["CellTypesFromRegions"].get<bool>();
    }
    return true;
}

bool ModelRandomSeed(const std::string& _ModelText, int64_t& _Seed) {
    // Netmorph takes the last setting of a parameter; lines may hold several.
    static const std::regex Pattern("(^|[;\\s])randomseed\\s*=\\s*(-?[0-9]+)");
    bool Found = false;
    for (auto It = std::sregex_iterator(_ModelText.begin(), _ModelText.end(), Pattern); It != std::sregex_iterator(); ++It) {
        try {
            _Seed = std::stoll((*It)[2].str());
            Found = true;
        } catch (...) {
        }
    }
    return Found;
}

bool IsKnownCategory(const std::string& _Folder) {
    return kKnownCategories.count(_Folder) > 0;
}

void ForEachStoredEntry(const std::string& _OwnerFilter,
                        const std::function<bool(const std::string&, const std::string&, const fs::directory_entry&)>& _Visit,
                        std::error_code& _Error) {
    std::string Base = Storage::GetOutputBasePath();
    std::string Owner = _OwnerFilter.empty() ? "" : Storage::SanitizeUsername(_OwnerFilter);
    _Error.clear();
    fs::directory_iterator UserIt(Base, fs::directory_options::skip_permission_denied, _Error), End;
    for (; !_Error && UserIt != End; UserIt.increment(_Error)) {
        std::error_code E;
        if (UserIt->is_symlink(E) || !UserIt->is_directory(E)) {
            continue;
        }
        std::string User = UserIt->path().filename().string();
        if (!Owner.empty() && User != Owner) {
            continue;
        }
        fs::directory_iterator TopIt(UserIt->path(), fs::directory_options::skip_permission_denied, E);
        for (; !E && TopIt != End; TopIt.increment(E)) {
            std::error_code TE;
            if (TopIt->is_symlink(TE)) {
                continue;
            }
            std::string TopName = TopIt->path().filename().string();
            if (TopIt->is_directory(TE) && IsKnownCategory(TopName)) {
                fs::directory_iterator ItemIt(TopIt->path(), fs::directory_options::skip_permission_denied, TE);
                for (; !TE && ItemIt != End; ItemIt.increment(TE)) {
                    std::error_code IE;
                    const std::string ItemName = ItemIt->path().filename().string();
                    if (ItemIt->is_symlink(IE) || IsMetadataFile(ItemName) || IsUploadFolder(ItemName)) {
                        continue;
                    }
                    if (!_Visit(User, TopName, *ItemIt)) {
                        return;
                    }
                }
            } else if (!IsMetadataFile(TopName)) {
                if (!_Visit(User, "Other", *TopIt)) {
                    return;
                }
            }
        }
    }
}

}; // namespace Metadata
}; // namespace Util
}; // namespace NES
}; // namespace BG
