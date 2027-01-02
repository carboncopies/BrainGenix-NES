#include <Management/StorageRPCInterface.h>
#include <Netmorph/NetmorphRPCInterface.h>

#include <RPC/APIStatusCode.h>
#include <RPC/RPCHandlerHelper.h>
#include <Simulator/Structs/Simulation.h>
#include <Util/AnalysisStorage.h>
#include <Util/Metadata.h>
#include <Util/RecordingStorage.h>
#include <Util/StoragePaths.h>
#include <VSDA/EM/NeuroglancerConversionPool/NeuroglancerConverter.h>

#include <cpp-base64/base64.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <chrono>
#include <filesystem>

namespace fs = std::filesystem;
namespace Meta = BG::NES::Util::Metadata;

namespace BG {
namespace NES {
namespace Management {

namespace {

constexpr size_t kMaxItems = 20000;
constexpr size_t kMaxFilesPerRequest = 2000000; // size walks of items without metadata

int64_t ToUnixSeconds(fs::file_time_type _Time) {
    auto SystemTime = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        _Time - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(SystemTime.time_since_epoch()).count();
}

// "2026-12-16T21:44:33Z" (NowUTC) -> Unix seconds; -1 when it is not that form.
int64_t ISOToUnixSeconds(const nlohmann::json& _Value) {
    if (!_Value.is_string()) {
        return -1;
    }
    std::tm T{};
    char Z = 0;
    if (std::sscanf(_Value.get<std::string>().c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%c",
                    &T.tm_year, &T.tm_mon, &T.tm_mday, &T.tm_hour, &T.tm_min, &T.tm_sec, &Z) != 7 || Z != 'Z') {
        return -1;
    }
    T.tm_year -= 1900;
    T.tm_mon -= 1;
    return int64_t(timegm(&T));
}

std::string Error(API::HandlerData& _Handle, API::BGStatusCode _Code, const std::string& _Why, BG::Common::Logger::LoggingSystem* _Logger, const std::string& _Route) {
    _Logger->Log(_Route + ": " + _Why, 6);
    nlohmann::json Response;
    Response["StatusCode"] = int(_Code);
    Response["Error"] = _Why;
    return Response.dump();
}

// Kind and ID from a request; "" if both are fine, else why not.
std::string ReadKindAndID(API::HandlerData& _Handle, Meta::Kind& _Kind, std::string& _ID) {
    const nlohmann::json& Request = _Handle.ReqJSON();
    if (!Request.contains("Kind") || !Request["Kind"].is_string()) {
        return "Kind is missing (NetmorphOutput, SavedSimulation, Model, Renders, NeuroglancerDataset, Recording or Analysis)";
    }
    _Kind = Meta::KindFromName(Request["Kind"].get<std::string>());
    if (_Kind == Meta::Kind::Unknown) {
        return "unknown Kind '" + Request["Kind"].get<std::string>() + "'";
    }
    if (!Request.contains("ID") || !Request["ID"].is_string() || !Meta::ValidID(Request["ID"].get<std::string>())) {
        return "ID is missing or not a valid item name";
    }
    _ID = Request["ID"].get<std::string>();
    return "";
}

bool MayChange(API::HandlerData& _Handle, const std::string& _Owner) {
    return _Handle.RequestUserRole() == "admin"
        || Util::Storage::SanitizeUsername(_Handle.RequestUsername()) == _Owner;
}

// Bytes below _Path, within a budget shared by the whole request.
uint64_t WalkBytes(const fs::path& _Path, size_t& _Budget, bool& _Partial) {
    std::error_code Error;
    if (!fs::is_directory(fs::symlink_status(_Path, Error))) {
        uintmax_t Bytes = fs::file_size(_Path, Error);
        return Error ? 0 : uint64_t(Bytes);
    }
    uint64_t Total = 0;
    fs::recursive_directory_iterator It(_Path, fs::directory_options::skip_permission_denied, Error), End;
    for (; !Error && It != End; It.increment(Error)) {
        if (_Budget == 0) {
            _Partial = true;
            break;
        }
        std::error_code EntryError;
        if (It->is_symlink(EntryError)) {
            if (It->is_directory(EntryError)) {
                It.disable_recursion_pending();
            }
            continue;
        }
        if (It->is_regular_file(EntryError)) {
            uintmax_t Bytes = It->file_size(EntryError);
            if (!EntryError) {
                Total += Bytes;
            }
            _Budget--;
        }
    }
    return Total;
}

} // namespace


StorageRPCInterface::StorageRPCInterface(BG::Common::Logger::LoggingSystem* _Logger,
                                         ConcurrentUniquePtrRegistry<Simulator::Simulation>* _Simulations,
                                         Simulator::NetmorphRPCInterface* _Netmorph,
                                         API::RPCManager* _RPCManager) {
    Logger_ = _Logger;
    Simulations_ = _Simulations;
    Netmorph_ = _Netmorph;

    _RPCManager->AddRoute("Storage/List",               std::bind(&StorageRPCInterface::List, this, std::placeholders::_1));
    _RPCManager->AddRoute("Storage/GetMetadata",        std::bind(&StorageRPCInterface::GetMetadata, this, std::placeholders::_1));
    _RPCManager->AddRoute("Storage/SetMetadata",        std::bind(&StorageRPCInterface::SetMetadata, this, std::placeholders::_1));
    _RPCManager->AddRoute("Storage/SetDoNotDelete",     std::bind(&StorageRPCInterface::SetDoNotDelete, this, std::placeholders::_1));
    _RPCManager->AddRoute("Storage/GetNeuroglancerURL", std::bind(&StorageRPCInterface::GetNeuroglancerURL, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/SaveRecording",   std::bind(&StorageRPCInterface::SaveRecording, this, std::placeholders::_1));
    _RPCManager->AddRoute("Storage/GetRecordingFile",   std::bind(&StorageRPCInterface::GetRecordingFile, this, std::placeholders::_1));
    _RPCManager->AddRoute("Storage/SaveAnalysis",       std::bind(&StorageRPCInterface::SaveAnalysis, this, std::placeholders::_1));
    _RPCManager->AddRoute("Storage/GetAnalysisFile",    std::bind(&StorageRPCInterface::GetAnalysisFile, this, std::placeholders::_1));
}


/**
 * Request: {"Kind": "" or a kind, "Owner": "", "DoNotDelete": true/false,
 *           "Tag": "", "Simulation": "<SimulationUUID>"} (all optional)
 * Reply:   {"StatusCode": 0, "Items": [...], "Truncated": false}
 */
std::string StorageRPCInterface::List(std::string _JSONRequest) {
    const std::string Route = "Storage/List";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    const nlohmann::json& Request = Handle.ReqJSON();

    Meta::Kind KindFilter = Meta::Kind::Unknown; // Unknown = all kinds
    std::string Owner, Tag, Simulation;
    bool FilterDoNotDelete = false, DoNotDeleteValue = false;
    if (Request.contains("Kind")) {
        if (!Request["Kind"].is_string()) {
            return Error(Handle, API::BGStatusInvalidParametersPassed, "Kind must be a string", Logger_, Route);
        }
        std::string Name = Request["Kind"].get<std::string>();
        if (!Name.empty()) {
            KindFilter = Meta::KindFromName(Name);
            if (KindFilter == Meta::Kind::Unknown) {
                return Error(Handle, API::BGStatusInvalidParametersPassed, "unknown Kind '" + Name + "'", Logger_, Route);
            }
        }
    }
    for (auto [Key, Target] : {std::pair<const char*, std::string*>{"Owner", &Owner}, {"Tag", &Tag}, {"Simulation", &Simulation}}) {
        if (Request.contains(Key)) {
            if (!Request[Key].is_string()) {
                return Error(Handle, API::BGStatusInvalidParametersPassed, std::string(Key) + " must be a string", Logger_, Route);
            }
            *Target = Request[Key].get<std::string>();
        }
    }
    if (Request.contains("DoNotDelete") && !Request["DoNotDelete"].is_null()) {
        if (!Request["DoNotDelete"].is_boolean()) {
            return Error(Handle, API::BGStatusInvalidParametersPassed, "DoNotDelete must be true, false or null", Logger_, Route);
        }
        FilterDoNotDelete = true;
        DoNotDeleteValue = Request["DoNotDelete"].get<bool>();
    }

    nlohmann::json Items = nlohmann::json::array();
    bool Truncated = false;
    size_t Budget = kMaxFilesPerRequest;
    std::error_code WalkError;
    Meta::ForEachStoredEntry(Owner, [&](const std::string& _Owner, const std::string& _Category, const fs::directory_entry& _Entry) {
        Meta::Kind Kind = Meta::KindFromFolder(_Category);
        if (Kind == Meta::Kind::Unknown || (KindFilter != Meta::Kind::Unknown && Kind != KindFilter)) {
            return true;
        }
        std::error_code E;
        bool IsDir = _Entry.is_directory(E);
        std::string ID = _Entry.path().filename().string();
        if (Kind == Meta::Kind::SavedSimulation) {
            const std::string Suffix = ".NES";
            if (IsDir || ID.size() <= Suffix.size() || ID.compare(ID.size() - Suffix.size(), Suffix.size(), Suffix) != 0) {
                return true; // not a save file
            }
            ID = ID.substr(0, ID.size() - Suffix.size());
        } else if (Kind == Meta::Kind::Model) {
            if (IsDir) {
                return true;
            }
        } else if (!IsDir) {
            return true; // folder kinds: stray files are not items
        }
        if (!Meta::ValidID(ID)) {
            return true;
        }

        nlohmann::json Doc;
        bool HasMetadata = Meta::Read(Meta::MetadataPath(Kind, _Owner, ID), Doc);
        nlohmann::json Nes = HasMetadata && Doc.contains("nes") && Doc["nes"].is_object() ? Doc["nes"] : nlohmann::json::object();
        nlohmann::json User = HasMetadata && Doc.contains("user") && Doc["user"].is_object() ? Doc["user"] : nlohmann::json::object();
        nlohmann::json Links = HasMetadata && Doc.contains("links") && Doc["links"].is_object() ? Doc["links"] : nlohmann::json::object();
        bool DoNotDelete = HasMetadata && Doc.contains("do_not_delete") && Doc["do_not_delete"].is_object()
            && Doc["do_not_delete"].value("value", false);
        nlohmann::json Tags = User.contains("tags") && User["tags"].is_array() ? User["tags"] : nlohmann::json::array();

        if (FilterDoNotDelete && DoNotDelete != DoNotDeleteValue) {
            return true;
        }
        if (!Tag.empty() && std::find(Tags.begin(), Tags.end(), Tag) == Tags.end()) {
            return true;
        }
        if (!Simulation.empty()) {
            bool Match = (Links.contains("simulation") && Links["simulation"] == Simulation)
                || (Kind == Meta::Kind::Renders && ID == Simulation);
            if (!Match) {
                return true;
            }
        }
        if (Items.size() >= kMaxItems) {
            Truncated = true;
            return false;
        }

        nlohmann::json Item;
        Item["Kind"] = Meta::KindName(Kind);
        Item["ID"] = ID;
        Item["Owner"] = _Owner;
        Item["HasMetadata"] = HasMetadata;
        // A folder's own time changes whenever its metadata file is written,
        // so use the time the metadata records for its content when it has one.
        int64_t Modified = std::max(ISOToUnixSeconds(Nes.value("finished", nlohmann::json())),
                                    ISOToUnixSeconds(Nes.value("last_modified", nlohmann::json())));
        Item["Modified"] = Modified >= 0 ? Modified : ToUnixSeconds(_Entry.last_write_time(E));
        if (Nes.contains("created")) {
            Item["Created"] = Nes["created"];
        }
        if (Nes.contains("outcome")) {
            Item["Outcome"] = Nes["outcome"];
        }
        if (Nes.contains("total_bytes") && Kind != Meta::Kind::Renders) {
            Item["TotalBytes"] = Nes["total_bytes"];
        } else {
            bool Partial = false;
            Item["TotalBytes"] = WalkBytes(_Entry.path(), Budget, Partial);
            if (Partial) {
                Item["TotalBytesIsPartial"] = true;
            }
        }
        // Single files: the content's checksum, to compare with loaded_from.sha256.
        if (!IsDir && Nes.contains("files") && Nes["files"].is_array() && Nes["files"].size() == 1
            && Nes["files"][0].is_object() && Nes["files"][0].contains("sha256")) {
            Item["SHA256"] = Nes["files"][0]["sha256"];
        }
        Item["DoNotDelete"] = DoNotDelete;
        Item["Tags"] = Tags;
        Item["Links"] = Links;
        for (const char* Key : {"batch", "sample", "description"}) {
            if (User.contains(Key)) {
                Item[std::string(1, char(std::toupper(Key[0]))) + (Key + 1)] = User[Key];
            }
        }
        if (Kind == Meta::Kind::Recording) {
            for (auto [Key, Field] : {std::pair<const char*, const char*>{"Example", "example"}, {"Condition", "condition"}}) {
                if (User.contains(Field)) {
                    Item[Key] = User[Field];
                }
            }
            if (User.contains("stimulation") && User["stimulation"].is_object() && User["stimulation"].contains("name")) {
                Item["Stimulation"] = User["stimulation"]["name"];
            }
        }
        if (Kind == Meta::Kind::Analysis) {
            for (auto [Key, Field] : {std::pair<const char*, const char*>{"Example", "example"}, {"Results", "results"}}) {
                if (User.contains(Field)) {
                    Item[Key] = User[Field];
                }
            }
        }
        if (Kind == Meta::Kind::NetmorphOutput && Netmorph_ != nullptr) {
            Item["InProgress"] = Netmorph_->OutputInProgress(ID);
        }
        Items.push_back(Item);
        return true;
    }, WalkError);
    if (WalkError) {
        Logger_->Log(Route + ": cannot read the output root: " + WalkError.message(), 7);
    }

    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Items"] = Items;
    Response["Truncated"] = Truncated;
    return Response.dump();
}


/**
 * Request: {"Kind": ..., "ID": ..., "Owner": ""} (Owner optional, see ResolveOwner)
 * Reply:   {"StatusCode": 0, "Owner": ..., "HasMetadata": true, "Metadata": {...}}
 */
std::string StorageRPCInterface::GetMetadata(std::string _JSONRequest) {
    const std::string Route = "Storage/GetMetadata";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    Meta::Kind Kind;
    std::string ID;
    std::string Why = ReadKindAndID(Handle, Kind, ID);
    if (!Why.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    std::string Owner = Meta::ResolveOwner(Kind, ID, Handle.ReqJSON(), Handle.RequestUsername(), Why);
    if (Owner.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    nlohmann::json Doc = nlohmann::json::object();
    bool HasMetadata = Meta::Read(Meta::MetadataPath(Kind, Owner, ID), Doc);

    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Owner"] = Owner;
    Response["HasMetadata"] = HasMetadata;
    Response["Metadata"] = Doc;
    return Response.dump();
}


/**
 * Request: {"Kind": ..., "ID": ..., "Owner": "", "Fields": {...}, "Remove": ["key", ...]}
 * Reply:   {"StatusCode": 0, "Metadata": {...}}
 */
std::string StorageRPCInterface::SetMetadata(std::string _JSONRequest) {
    const std::string Route = "Storage/SetMetadata";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    Meta::Kind Kind;
    std::string ID;
    std::string Why = ReadKindAndID(Handle, Kind, ID);
    if (!Why.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    const nlohmann::json& Request = Handle.ReqJSON();
    nlohmann::json Fields = Request.contains("Fields") ? Request["Fields"] : nlohmann::json::object();
    nlohmann::json Remove = Request.contains("Remove") ? Request["Remove"] : nlohmann::json::array();
    if (!Fields.is_object()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "Fields must be an object", Logger_, Route);
    }
    if (!Remove.is_array() || !std::all_of(Remove.begin(), Remove.end(), [](const nlohmann::json& K) { return K.is_string(); })) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "Remove must be a list of field names", Logger_, Route);
    }
    if (Fields.empty() && Remove.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "nothing to change: give Fields or Remove", Logger_, Route);
    }
    std::string Owner = Meta::ResolveOwner(Kind, ID, Handle.ReqJSON(), Handle.RequestUsername(), Why);
    if (Owner.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    if (!MayChange(Handle, Owner)) {
        return Error(Handle, API::BGStatusUnauthorizedInvalidNoToken,
                     "user '" + Handle.RequestUsername() + "' may not change the metadata of " + Owner + "'s " + Meta::KindName(Kind) + " '" + ID + "'",
                     Logger_, Route);
    }

    nlohmann::json Result;
    std::string CheckWhy;
    bool OK = Meta::Update(Meta::MetadataPath(Kind, Owner, ID), [&](nlohmann::json& _Doc) {
        Meta::EnsureSections(_Doc, Kind, ID, Owner);
        nlohmann::json User = _Doc["user"];
        std::string What;
        for (const auto& Key : Remove) {
            User.erase(Key.get<std::string>());
        }
        CheckWhy = Meta::CheckUserFields(Fields, User);
        if (!CheckWhy.empty()) {
            return false;
        }
        std::string Set, Removed;
        for (const auto& Item : Fields.items()) {
            User[Item.key()] = Item.value();
            Set += (Set.empty() ? "" : ", ") + Item.key();
        }
        for (const auto& Key : Remove) {
            Removed += (Removed.empty() ? "" : ", ") + Key.get<std::string>();
        }
        _Doc["user"] = User;
        if (!Set.empty()) {
            What += "user fields set: " + Set;
        }
        if (!Removed.empty()) {
            What += std::string(What.empty() ? "" : "; ") + "user fields removed: " + Removed;
        }
        Meta::AppendChange(_Doc, Handle.RequestUsername(), What);
        Result = _Doc;
        return true;
    });
    if (!CheckWhy.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, CheckWhy, Logger_, Route);
    }
    if (!OK) {
        return Error(Handle, API::BGStatusGeneralFailure, "could not write the metadata", Logger_, Route);
    }
    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Metadata"] = Result;
    return Response.dump();
}


/**
 * Request: {"Kind": ..., "ID": ..., "Owner": "", "Value": true/false, "Reason": ""}
 * Reply:   {"StatusCode": 0, "Metadata": {...}}
 */
std::string StorageRPCInterface::SetDoNotDelete(std::string _JSONRequest) {
    const std::string Route = "Storage/SetDoNotDelete";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    Meta::Kind Kind;
    std::string ID;
    std::string Why = ReadKindAndID(Handle, Kind, ID);
    if (!Why.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    const nlohmann::json& Request = Handle.ReqJSON();
    bool Value = true;
    if (Request.contains("Value")) {
        if (!Request["Value"].is_boolean()) {
            return Error(Handle, API::BGStatusInvalidParametersPassed, "Value must be true or false", Logger_, Route);
        }
        Value = Request["Value"].get<bool>();
    }
    std::string Reason;
    if (Request.contains("Reason")) {
        if (!Request["Reason"].is_string() || Request["Reason"].get<std::string>().size() > 1000) {
            return Error(Handle, API::BGStatusInvalidParametersPassed, "Reason must be text of at most 1000 characters", Logger_, Route);
        }
        Reason = Request["Reason"].get<std::string>();
    }
    std::string Owner = Meta::ResolveOwner(Kind, ID, Handle.ReqJSON(), Handle.RequestUsername(), Why);
    if (Owner.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    if (!MayChange(Handle, Owner)) {
        return Error(Handle, API::BGStatusUnauthorizedInvalidNoToken,
                     "user '" + Handle.RequestUsername() + "' may not mark " + Owner + "'s " + Meta::KindName(Kind) + " '" + ID + "'",
                     Logger_, Route);
    }

    nlohmann::json Result;
    bool OK = Meta::Update(Meta::MetadataPath(Kind, Owner, ID), [&](nlohmann::json& _Doc) {
        Meta::EnsureSections(_Doc, Kind, ID, Owner);
        nlohmann::json Mark;
        Mark["value"] = Value;
        Mark["set_by"] = Handle.RequestUsername();
        Mark["set"] = Meta::NowUTC();
        if (!Reason.empty()) {
            Mark["reason"] = Reason;
        }
        _Doc["do_not_delete"] = Mark;
        Meta::AppendChange(_Doc, Handle.RequestUsername(),
                           std::string(Value ? "do_not_delete set" : "do_not_delete cleared") + (Reason.empty() ? "" : ": " + Reason));
        Result = _Doc;
        return true;
    });
    if (!OK) {
        return Error(Handle, API::BGStatusGeneralFailure, "could not write the metadata", Logger_, Route);
    }
    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Metadata"] = Result;
    return Response.dump();
}


/**
 * Request: {"ID": "<dataset UUID>", "Owner": ""}
 * Reply:   {"StatusCode": 0, "NeuroglancerURL": "...", "Owner": ..., "Segmentation": true}
 */
std::string StorageRPCInterface::GetNeuroglancerURL(std::string _JSONRequest) {
    const std::string Route = "Storage/GetNeuroglancerURL";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    const nlohmann::json& Request = Handle.ReqJSON();
    if (!Request.contains("ID") || !Request["ID"].is_string() || !Meta::ValidID(Request["ID"].get<std::string>())) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "ID (a Neuroglancer dataset ID) is missing or not valid", Logger_, Route);
    }
    std::string ID = Request["ID"].get<std::string>();
    std::string Why;
    std::string Owner = Meta::ResolveOwner(Meta::Kind::NeuroglancerDataset, ID, Request, Handle.RequestUsername(), Why);
    if (Owner.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    fs::path Dataset(Meta::ItemPath(Meta::Kind::NeuroglancerDataset, Owner, ID));
    std::error_code E;
    if (!fs::is_directory(fs::symlink_status(Dataset / "Data", E))) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "Neuroglancer dataset '" + ID + "' has no Data folder", Logger_, Route);
    }
    // NES makes the Segmentation folder (info, provenance) for every dataset,
    // so it only counts when the conversion was asked for a segmentation: as
    // the metadata records, or, for datasets made before metadata, when the
    // folder holds segment chunks.
    bool Segmentation = false;
    nlohmann::json Doc;
    if (Meta::Read(Meta::MetadataPath(Meta::Kind::NeuroglancerDataset, Owner, ID), Doc)
        && Doc.contains("nes") && Doc["nes"].is_object() && Doc["nes"].contains("segmentation")
        && Doc["nes"]["segmentation"].is_boolean()) {
        Segmentation = Doc["nes"]["segmentation"].get<bool>();
    } else if (fs::is_directory(fs::symlink_status(Dataset / "Segmentation", E))) {
        fs::recursive_directory_iterator It(Dataset / "Segmentation", fs::directory_options::skip_permission_denied, E), End;
        for (; !E && It != End; It.increment(E)) {
            std::error_code EntryError;
            if (It->is_symlink(EntryError)) {
                It.disable_recursion_pending();
                continue;
            }
            std::string Name = It->path().filename().string();
            if (It->is_regular_file(EntryError) && Name != "info" && Name != "provenance") {
                Segmentation = true;
                break;
            }
        }
    }

    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Owner"] = Owner;
    Response["Segmentation"] = Segmentation;
    Response["NeuroglancerURL"] = Simulator::VSDA::GenerateNeuroglancerURL(ID, Segmentation);
    return Response.dump();
}

/**
 * Stores a recording of this simulation: an HDF5 file made by PythonClient, sent in pieces.
 * Every piece carries the whole request, so NES keeps nothing between them.
 *
 * Request: {"SimulationID": ..., "RecordingID": "<UUID made by the client>", "Offset": 0, "Data": "<base64>",
 *           "FileBytes": ..., "SHA256": "<of the whole file>", "ClientContext": {...}, "Metadata": {...}}
 * Reply:   {"StatusCode": 0, "RecordingID": ..., "Owner": ..., "Complete": true after the last piece}
 *
 * The request is never logged or stored for replay: it can be large, and loading a save
 * must not store the recording again.
 */
std::string StorageRPCInterface::SaveRecording(std::string _JSONRequest) {
    const std::string Route = "Simulation/SaveRecording";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_);
    if (Handle.HasError()) {
        return Error(Handle, Handle.GetStatus(), "the simulation does not exist, is busy, or is someone else's", Logger_, Route);
    }
    const nlohmann::json& Request = Handle.ReqJSON();
    for (const char* Key : {"RecordingID", "Data", "SHA256"}) {
        if (!Request.contains(Key) || !Request[Key].is_string()) {
            return Error(Handle, API::BGStatusInvalidParametersPassed, std::string(Key) + " must be a string", Logger_, Route);
        }
    }
    for (const char* Key : {"Offset", "FileBytes"}) {
        if (!Request.contains(Key) || !Request[Key].is_number_integer()) {
            return Error(Handle, API::BGStatusInvalidParametersPassed, std::string(Key) + " must be a whole number", Logger_, Route);
        }
    }
    nlohmann::json ClientContext, UserFields;
    bool Unused = false;
    std::string Why;
    if (!Meta::ParseCreateRequest(Request, ClientContext, UserFields, Unused, Why, false)) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }

    Simulator::Simulation* Sim = Handle.Sim();
    if (Sim->TRecorded_ms.empty()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "this simulation has not recorded anything", Logger_, Route);
    }

    Util::Recordings::Piece Piece;
    Piece.Owner = Util::Storage::SanitizeUsername(Sim->OwnerUsername);
    Piece.ID = Request["RecordingID"].get<std::string>();
    Piece.Offset = Request["Offset"].get<int64_t>();
    Piece.FileBytes = Request["FileBytes"].get<int64_t>();
    Piece.SHA256 = Request["SHA256"].get<std::string>();
    try {
        Piece.Data = base64_decode(Request["Data"].get_ref<const std::string&>());
    } catch (const std::exception&) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "Data is not base64", Logger_, Route);
    }

    nlohmann::json Doc = Meta::NewDocument(Meta::Kind::Recording, Piece.ID, Piece.Owner, Handle.RequestUsername());
    nlohmann::json& Nes = Doc["nes"];
    Nes["neuron_class"] = (Sim->SimNeuronClass == Simulator::LIFCNEURONS) ? "LIFC" : "SC";
    Nes["neurons"] = Sim->Neurons.size();
    Nes["time_steps"] = Sim->TRecorded_ms.size();
    Nes["t_start_ms"] = Sim->TRecorded_ms.front();
    Nes["t_end_ms"] = Sim->TRecorded_ms.back();
    Nes["dt_ms"] = Sim->Dt_ms;
    Doc["client"] = ClientContext;
    Doc["user"] = UserFields;
    Doc["links"] = Sim->Links();

    Util::Recordings::PutResult Result = Util::Recordings::Put(Piece, Doc, Why);
    if (Result == Util::Recordings::PutResult::Refused) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    if (Result == Util::Recordings::PutResult::Failed) {
        return Error(Handle, API::BGStatusGeneralFailure, Why, Logger_, Route);
    }
    bool Complete = Result == Util::Recordings::PutResult::Complete;
    if (Complete) {
        Logger_->Log("Stored recording " + Piece.ID + " of " + Piece.Owner, 3);
    }
    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["RecordingID"] = Piece.ID;
    Response["Owner"] = Piece.Owner;
    Response["Complete"] = Complete;
    return Response.dump();
}


/**
 * Request: {"ID": <recording>, "Owner": "", "Offset": 0, "Length": 16777216} (all but ID optional)
 * Reply:   {"StatusCode": 0, "Owner": ..., "FileData": "<base64>", "Offset": ..., "Length": ..., "FileBytes": ..., "EOF": true}
 */
std::string StorageRPCInterface::GetRecordingFile(std::string _JSONRequest) {
    const std::string Route = "Storage/GetRecordingFile";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    const nlohmann::json& Request = Handle.ReqJSON();
    if (!Request.contains("ID") || !Request["ID"].is_string() || !Meta::ValidID(Request["ID"].get<std::string>())) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "ID is missing or not a valid item name", Logger_, Route);
    }
    int64_t Offset = 0, Length = 16*1024*1024;
    for (auto [Key, Target] : {std::pair<const char*, int64_t*>{"Offset", &Offset}, {"Length", &Length}}) {
        if (Request.contains(Key)) {
            if (!Request[Key].is_number_integer()) {
                return Error(Handle, API::BGStatusInvalidParametersPassed, std::string(Key) + " must be a whole number", Logger_, Route);
            }
            *Target = Request[Key].get<int64_t>();
        }
    }
    const std::string ID = Request["ID"].get<std::string>();
    std::string Why, Data;
    std::string Owner = Meta::ResolveOwner(Meta::Kind::Recording, ID, Request, Handle.RequestUsername(), Why);
    int64_t FileBytes = 0;
    if (Owner.empty() || !Util::Recordings::Get(Owner, ID, Offset, Length, Data, FileBytes, Why)) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Owner"] = Owner;
    Response["FileData"] = base64_encode(reinterpret_cast<const unsigned char*>(Data.data()), Data.size());
    Response["Offset"] = Offset;
    Response["Length"] = Data.size();
    Response["FileBytes"] = FileBytes;
    Response["EOF"] = (Offset + int64_t(Data.size()) >= FileBytes);
    return Response.dump();
}

/**
 * Stores an analysis of stored recordings (Util/AnalysisStorage.h) under the user who sends it.
 *
 * Request: {"AnalysisID": "<UUID made by the client>", "Files": {"scores.json": "<base64>", "report.html": "<base64>"},
 *           "ClientContext": {...}, "Metadata": {...}}
 * Reply:   {"StatusCode": 0, "AnalysisID": ..., "Owner": ...}
 */
std::string StorageRPCInterface::SaveAnalysis(std::string _JSONRequest) {
    const std::string Route = "Storage/SaveAnalysis";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    const nlohmann::json& Request = Handle.ReqJSON();
    if (!Request.contains("AnalysisID") || !Request["AnalysisID"].is_string() || !Request.contains("Files") || !Request["Files"].is_object()) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "AnalysisID must be a string, and Files an object", Logger_, Route);
    }
    nlohmann::json ClientContext, UserFields;
    bool Unused = false;
    std::string Why;
    if (!Meta::ParseCreateRequest(Request, ClientContext, UserFields, Unused, Why, false)) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    std::map<std::string, std::string> Files;
    try {
        for (const auto& [Name, Data] : Request["Files"].items()) {
            Files[Name] = base64_decode(Data.get_ref<const std::string&>());
        }
    } catch (const std::exception&) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, "the content of Files is not base64", Logger_, Route);
    }
    const std::string ID = Request["AnalysisID"].get<std::string>();
    const std::string Owner = Util::Storage::SanitizeUsername(Handle.RequestUsername());
    nlohmann::json Doc = Meta::NewDocument(Meta::Kind::Analysis, ID, Owner, Handle.RequestUsername());
    Doc["client"] = ClientContext;
    Doc["user"] = UserFields;
    Util::Analyses::PutResult Result = Util::Analyses::Put(Owner, ID, Files, Doc, Why);
    if (Result != Util::Analyses::PutResult::Complete) {
        return Error(Handle, Result == Util::Analyses::PutResult::Refused ? API::BGStatusInvalidParametersPassed : API::BGStatusGeneralFailure,
                     Why, Logger_, Route);
    }
    Logger_->Log("Stored analysis " + ID + " of " + Owner, 3);
    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["AnalysisID"] = ID;
    Response["Owner"] = Owner;
    return Response.dump();
}


/**
 * Request: {"ID": <analysis>, "Name": "scores.json" or "report.html", "Owner": ""} (Owner optional)
 * Reply:   {"StatusCode": 0, "Owner": ..., "Name": ..., "FileData": "<base64>"}
 */
std::string StorageRPCInterface::GetAnalysisFile(std::string _JSONRequest) {
    const std::string Route = "Storage/GetAnalysisFile";
    API::HandlerData Handle(_JSONRequest, Logger_, Route, Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    const nlohmann::json& Request = Handle.ReqJSON();
    for (const char* Key : {"ID", "Name"}) {
        if (!Request.contains(Key) || !Request[Key].is_string() || !Meta::ValidID(Request[Key].get<std::string>())) {
            return Error(Handle, API::BGStatusInvalidParametersPassed, std::string(Key) + " is missing or not valid", Logger_, Route);
        }
    }
    const std::string ID = Request["ID"].get<std::string>(), Name = Request["Name"].get<std::string>();
    std::string Why, Data;
    const std::string Owner = Meta::ResolveOwner(Meta::Kind::Analysis, ID, Request, Handle.RequestUsername(), Why);
    if (Owner.empty() || !Util::Analyses::Get(Owner, ID, Name, Data, Why)) {
        return Error(Handle, API::BGStatusInvalidParametersPassed, Why, Logger_, Route);
    }
    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Owner"] = Owner;
    Response["Name"] = Name;
    Response["FileData"] = base64_encode(reinterpret_cast<const unsigned char*>(Data.data()), Data.size());
    return Response.dump();
}

}; // namespace Management
}; // namespace NES
}; // namespace BG
