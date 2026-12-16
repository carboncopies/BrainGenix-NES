#include <iostream>
#include <fstream>
#include <thread>
#include <mutex>
#include <chrono>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <Netmorph/NetmorphRPCInterface.h>
#include <RPC/APIStatusCode.h>
#include <cpp-base64/base64.h>
#include <uuid.h>

#include <Netmorph/NetmorphManagerThread.h>
#include <Util/StoragePaths.h>
#include <Util/Blender.h>
#include <Util/Metadata.h>
#include <Util/SHA256.h>


namespace BG {
namespace NES {
namespace Simulator {


namespace {

// Netmorph output IDs are the UUID directory names made by Netmorph/StartSimulation.
bool ValidOutputID(const std::string& _ID) {
    if (_ID.empty() || _ID.size() > 64) {
        return false;
    }
    return std::all_of(_ID.begin(), _ID.end(), [](unsigned char c) { return std::isalnum(c) || c == '-'; });
}

// Netmorph writes its output files flat into the output directory, so a valid
// file name has no path separators, no "..", and doesn't start with '.'.
bool ValidOutputFileName(const std::string& _Name) {
    if (_Name.empty() || _Name.size() > 255 || _Name[0] == '.') {
        return false;
    }
    if (_Name.find("..") != std::string::npos) {
        return false;
    }
    return std::none_of(_Name.begin(), _Name.end(), [](unsigned char c) { return c == '/' || c == '\\' || c < 32; });
}

std::string NetmorphOutputRoot(const std::string& _Username) {
    return Util::Storage::Resolve(_Username, "NetmorphOutput");
}

int64_t ModifiedUnixSeconds(const std::string& _Path) {
    struct stat Info;
    if (stat(_Path.c_str(), &Info) != 0) {
        return 0;
    }
    return int64_t(Info.st_mtime);
}

// Find an optional integer parameter of up to 64 bits (GetParInt is 32-bit).
bool GetOptionalInt64(const nlohmann::json& _JSON, const std::string& _Name, int64_t& _Value) {
    if (!_JSON.contains(_Name)) {
        return true;
    }
    if (!_JSON[_Name].is_number_integer()) {
        return false;
    }
    _Value = _JSON[_Name].get<int64_t>();
    return true;
}

// Regular files directly in _Dir (no symlinks), without throwing if entries
// disappear while listing (another process may delete output meanwhile).
struct OutputFileInfo {
    std::string Name;
    int64_t Bytes = 0;
    int64_t ModifiedUnix = 0;
};
std::vector<OutputFileInfo> ListRegularFiles(const std::filesystem::path& _Dir) {
    std::vector<OutputFileInfo> Files;
    std::error_code Err;
    std::filesystem::directory_iterator It(_Dir, Err), End;
    for (; !Err && It != End; It.increment(Err)) {
        std::error_code EntryErr;
        if (It->is_symlink(EntryErr) || !It->is_regular_file(EntryErr)) {
            continue;
        }
        std::uintmax_t Size = It->file_size(EntryErr);
        if (EntryErr) {
            continue; // Removed meanwhile
        }
        Files.push_back({It->path().filename().string(), int64_t(Size), ModifiedUnixSeconds(It->path().string())});
    }
    return Files;
}

// True if _Path is a real directory, not a symlink to one.
bool IsRealDirectory(const std::filesystem::path& _Path) {
    std::error_code Err;
    std::filesystem::file_status Status = std::filesystem::symlink_status(_Path, Err);
    return !Err && std::filesystem::is_directory(Status);
}

// Opens _Root/_OutputID/_FileName for reading without following a symlink at
// either of the last two steps, so a link swapped in after validation can't
// redirect the read (output directories are world-writable). Returns -1 on failure.
int OpenOutputFile(const std::string& _Root, const std::string& _OutputID, const std::string& _FileName) {
    int RootFD = open(_Root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (RootFD < 0) {
        return -1;
    }
    int DirFD = openat(RootFD, _OutputID.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(RootFD);
    if (DirFD < 0) {
        return -1;
    }
    int FileFD = openat(DirFD, _FileName.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    close(DirFD);
    return FileFD;
}

// The user whose NetmorphOutput directory holds _OutputID, or "" if none does.
// Output IDs are UUIDs, so at most one user has it; data is readable by all
// users, so any user's directory is searched (the caller's own first).
// Symlinked user or output directories are skipped.
std::string FindOutputOwner(const std::string& _OutputID, const std::string& _Preferred) {
    auto Holds = [&](const std::string& _User) {
        std::filesystem::path UserDir(Util::Storage::UserRoot(_User));
        return IsRealDirectory(UserDir) && IsRealDirectory(UserDir / "NetmorphOutput")
            && IsRealDirectory(UserDir / "NetmorphOutput" / _OutputID);
    };
    std::string Preferred = Util::Storage::SanitizeUsername(_Preferred);
    if (Holds(Preferred)) {
        return Preferred;
    }
    std::error_code Err;
    std::filesystem::directory_iterator It(Util::Storage::GetOutputBasePath(), Err), End;
    for (; !Err && It != End; It.increment(Err)) {
        std::string User = It->path().filename().string();
        if (User != Preferred && User == Util::Storage::SanitizeUsername(User) && Holds(User)) {
            return User;
        }
    }
    return "";
}

constexpr int64_t kDefaultChunkBytes = 16*1024*1024;
constexpr int64_t kMaxChunkBytes = 64*1024*1024;

} // namespace


NetmorphRPCInterface::NetmorphRPCInterface(BG::Common::Logger::LoggingSystem* _Logger, ConcurrentUniquePtrRegistry<Simulation>* _Simulations, API::RPCManager* _RPCManager) {
    assert(_Logger != nullptr);
    assert(_RPCManager != nullptr);

    Logger_ = _Logger;
    Simulations_ = _Simulations;

    // Register Callbacks
    _RPCManager->AddRoute("Netmorph/SetModelfile",     std::bind(&NetmorphRPCInterface::NetmorphSetModelfile, this, std::placeholders::_1));
    _RPCManager->AddRoute("Netmorph/StartSimulation",  std::bind(&NetmorphRPCInterface::NetmorphStartSimulation, this, std::placeholders::_1));
    _RPCManager->AddRoute("Netmorph/GetStatus",        std::bind(&NetmorphRPCInterface::NetmorphGetStatus, this, std::placeholders::_1));
    _RPCManager->AddRoute("Netmorph/GetFile",          std::bind(&NetmorphRPCInterface::NetmorphGetFile, this, std::placeholders::_1));
    _RPCManager->AddRoute("Netmorph/ListOutputs",      std::bind(&NetmorphRPCInterface::NetmorphListOutputs, this, std::placeholders::_1));
    _RPCManager->AddRoute("Netmorph/ListOutputFiles",  std::bind(&NetmorphRPCInterface::NetmorphListOutputFiles, this, std::placeholders::_1));
    _RPCManager->AddRoute("Netmorph/GetOutputFile",    std::bind(&NetmorphRPCInterface::NetmorphGetOutputFile, this, std::placeholders::_1));

}

void NetmorphRPCInterface::TrackActiveOutput(const std::string& _OutputID, const std::shared_ptr<Simulation>& _Sim) {
    std::lock_guard<std::mutex> Lock(ActiveOutputsMtx_);
    ActiveOutputs_[_OutputID] = _Sim;
}

// A run is in progress while its Simulation exists and its Netmorph state is
// REQUESTED or WORKING. A Simulation runs one Netmorph run at a time, so once a
// later run starts the earlier one has finished; StartSimulation drops the
// earlier entry. Deleting a Simulation joins its Netmorph thread first, so an
// expired entry means the run has ended.
bool NetmorphRPCInterface::OutputInProgress(const std::string& _OutputID) {
    std::lock_guard<std::mutex> Lock(ActiveOutputsMtx_);
    auto It = ActiveOutputs_.find(_OutputID);
    if (It == ActiveOutputs_.end()) {
        return false;
    }
    std::shared_ptr<Simulation> Sim = It->second.lock();
    if (Sim) {
        NetmorphState State = Sim->NetmorphParams->State;
        if (State == Netmorph_REQUESTED || State == Netmorph_WORKING) {
            return true;
        }
    }
    ActiveOutputs_.erase(It);
    return false;
}

NetmorphRPCInterface::~NetmorphRPCInterface() {

}



/**
 * Expects _JSONRequest:
 * {
 *   "SimulationID": <SimID>,
 *   "ModelFile": <string of model file>
 * }
 * NOTE: This API call is not currently supported by PythonClient
 *       and it is not really necessary, because the ModelContent
 *       can be provided as part of the Netmorph/StartSimulation call.
 */
std::string NetmorphRPCInterface::NetmorphSetModelfile(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Netmorph/SetModelfile", Simulations_, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    std::string ModelFileString, NeuronClass;
    if (!Handle.GetParString("ModelContent", ModelFileString)) {
        return Handle.ErrResponse();
    }

    // A running Netmorph thread reads ModelContent; don't change it under it.
    NetmorphState State = Handle.Sim()->NetmorphParams->State;
    if (State == Netmorph_REQUESTED || State == Netmorph_WORKING) {
        Logger_->Log("Netmorph/SetModelfile refused: a Netmorph run is in progress on this simulation", 7);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusSimulationBusy);
    }

    // Now Populate Modelfile
    Handle.Sim()->NetmorphParams->ModelContent = ModelFileString;

    // Return Result ID
    return Handle.ResponseWithID("NetmorphStatus", 0); // ok
}

/**
 * Expects _JSONRequest:
 * {
 *   "SimulationID": <SimID>
 * }
 */
std::string NetmorphRPCInterface::NetmorphStartSimulation(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Netmorph/StartSimulation", Simulations_, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    std::string ModelContent, NeuronClass;
    if ((!Handle.GetParString("ModelContent", ModelContent))
        || (!Handle.GetParString("NeuronClass", NeuronClass))) {
        return Handle.ErrResponse();
    }

    // Optional metadata (Docs/Metadata.md): checked before anything is created.
    nlohmann::json ClientContext, UserFields;
    bool CellTypesFromRegions = false;
    std::string MetadataWhy;
    if (!Util::Metadata::ParseCreateRequest(Handle.ReqJSON(), ClientContext, UserFields, CellTypesFromRegions, MetadataWhy)) {
        Logger_->Log("Netmorph/StartSimulation refused: " + MetadataWhy, 7);
        nlohmann::json ResponseJSON;
        ResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusInvalidParametersPassed);
        ResponseJSON["Error"] = MetadataWhy;
        return Handle.ResponseAndStoreRequest(ResponseJSON, false);
    }

    // .blend output needs this server's own Blender; refuse early, with the
    // setup steps, if there is none. (The model's blender_exec_path is never used.)
    std::string BlenderWhy;
    std::string BlenderPath = Util::Blender::Find(BlenderWhy);
    if (BlenderPath.empty() && Util::Blender::ModelRequestsBlend(ModelContent)) {
        Logger_->Log("Netmorph/StartSimulation refused: " + BlenderWhy, 7);
        nlohmann::json ResponseJSON;
        ResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusInvalidParametersPassed);
        ResponseJSON["Error"] = "Refused: " + BlenderWhy;
        return Handle.ResponseAndStoreRequest(ResponseJSON, false);
    }

    // Only one Netmorph run per simulation at a time. A run in progress holds
    // references to ModelContent and OutputDirectory, and overwriting the
    // joinable worker thread below would terminate NES, so refuse before
    // changing anything. (Requests on one simulation are serialized by
    // HandlerData, so this check-then-set does not race another request.)
    NetmorphParameters* Params = Handle.Sim()->NetmorphParams.get();
    NetmorphState PrevState = Params->State;
    if (PrevState == Netmorph_REQUESTED || PrevState == Netmorph_WORKING) {
        Logger_->Log("Netmorph/StartSimulation refused: a Netmorph run is already in progress on this simulation", 7);
        nlohmann::json ResponseJSON;
        ResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusSimulationBusy);
        ResponseJSON["NetmorphStatus"] = 3; // Already running (the code the old version reported)
        return Handle.ResponseAndStoreRequest(ResponseJSON);
    }
    // A previous run has finished (State DONE); collect its thread before starting another.
    if (Handle.Sim()->NetmorphWorkerThread.joinable()) {
        Handle.Sim()->NetmorphWorkerThread.join();
    }

    Params->ModelContent = std::move(ModelContent);
    if (NeuronClass == "LIFC") {
        Handle.Sim()->SimNeuronClass = LIFCNEURONS;
    } else {
        Handle.Sim()->SimNeuronClass = SCNEURONS;
    }

    int Status = 0;

    // Create a unique output directory for this Netmorph run under the owner's shared root.
    uuids::uuid const ThisID = uuids::uuid_system_generator{}();
    std::string UUID = uuids::to_string(ThisID);
    std::error_code err;
    std::string NetmorphOutputPath = Util::Storage::CreateDirectories(
        Handle.Sim()->OwnerUsername, "NetmorphOutput/" + UUID + "/", err);
    if (NetmorphOutputPath.empty()) {
        Logger_->Log("Netmorph/StartSimulation: unable to create output directory: " + err.message(), 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }
    Params->OutputDirectory = NetmorphOutputPath;
    Params->BlenderExecPath = BlenderPath;
    Params->Progress_percent = 0;
    {
        std::lock_guard<std::mutex> Lock(ActiveOutputsMtx_);
        for (auto It = ActiveOutputs_.begin(); It != ActiveOutputs_.end(); ) {
            std::shared_ptr<Simulation> Other = It->second.lock();
            if (!Other || Other.get() == Handle.Sim()) {
                It = ActiveOutputs_.erase(It);
            } else {
                ++It;
            }
        }
    }
    // The output's metadata and the model it was grown from.
    Simulation* Sim = Handle.Sim();
    std::string Owner = Util::Storage::SanitizeUsername(Sim->OwnerUsername);
    {
        nlohmann::json Doc = Util::Metadata::NewDocument(Util::Metadata::Kind::NetmorphOutput, UUID, Owner, Handle.RequestUsername());
        nlohmann::json& Nes = Doc["nes"];
        Nes["outcome"] = "Running";
        Nes["neuron_class"] = (Sim->SimNeuronClass == LIFCNEURONS) ? "LIFC" : "SC";
        Nes["model_sha256"] = Util::SHA256Hex(Params->ModelContent);
        int64_t Seed = 0;
        if (Util::Metadata::ModelRandomSeed(Params->ModelContent, Seed)) {
            Nes["random_seed"] = Seed;
        }
        Doc["client"] = ClientContext;
        Doc["user"] = UserFields;
        nlohmann::json Links = Sim->Links();
        Links.erase("netmorph_output"); // that would be an earlier run's
        Doc["links"] = Links;

        std::ofstream ModelFile(NetmorphOutputPath + "/model.netmorph", std::ios::trunc);
        ModelFile << Params->ModelContent;
        ModelFile.close();

        std::string MetadataPath = (std::filesystem::path(NetmorphOutputPath) / "metadata.json").string();
        if (Util::Metadata::Update(MetadataPath, [&](nlohmann::json& _D) { _D = Doc; return true; })) {
            Params->MetadataPath = MetadataPath;
        } else {
            Logger_->Log("Netmorph/StartSimulation: could not write " + MetadataPath, 7);
            Params->MetadataPath.clear();
        }
        Params->StartedAt = std::chrono::steady_clock::now();
        Params->CellTypesFromRegions = CellTypesFromRegions;
        Params->RegionNeuronCounts.clear();

        std::lock_guard<std::mutex> Lock(Sim->MetadataMtx);
        Sim->NetmorphOutputID = UUID;
        if (UserFields.contains("cell_types")) {
            Sim->CellTypes = UserFields["cell_types"];
        }
    }

    Params->State = Netmorph_REQUESTED;
    TrackActiveOutput(UUID, Handle.SimRef());

    // Start Worker Thread
    Handle.Sim()->NetmorphParams->Sim = Handle.Sim();
    Logger_->Log("Starting Netmorph Worker Thread", 4);
    Handle.Sim()->NetmorphWorkerThread = std::thread(ExecuteNetmorphOperation, Logger_, Handle.Sim()->NetmorphParams.get());

    // Build Response
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
    ResponseJSON["NetmorphOutputDirectory"] = Handle.Sim()->NetmorphParams->OutputDirectory;
    ResponseJSON["NetmorphOutputID"] = UUID;
    ResponseJSON["SimulationUUID"] = Handle.Sim()->UUID;
    ResponseJSON["NetmorphStatus"] = Status;
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}



/**
 * Expects _JSONRequest:
 * {
 *   "SimulationID": <SimID>
 * }
 */
std::string NetmorphRPCInterface::NetmorphGetStatus(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Netmorph/GetStatus", Simulations_, true);

    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Return Result ID
    std::string Status = "None";
    if (Handle.Sim()->NetmorphParams->State == Netmorph_REQUESTED) {
        Status = "Requested";
    } else if (Handle.Sim()->NetmorphParams->State == Netmorph_WORKING) {
        Status = "Working";
    } else if (Handle.Sim()->NetmorphParams->State == Netmorph_DONE) {
        if (Handle.Sim()->NetmorphParams->Result.Status) {
            Status = "Done";
        } else {
            Status = "Failed";
        }
    }

    // Build Response
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = 0;
    ResponseJSON["Progress_percent"] = Handle.Sim()->NetmorphParams->Progress_percent;
    ResponseJSON["NetmorphStatus"] = Status;
    if (Status == "Failed") {
        std::string errstr;
        auto baseptr = Handle.Sim()->NetmorphParams->Result.base.get();
        if (baseptr) {
            if (baseptr->global) {
                if (baseptr->global->embedlog) {
                    errstr = baseptr->global->embedlog->error_str;
                }
            }
        }
        ResponseJSON["Error"] = errstr;
    }
    return ResponseJSON.dump();

}

/**
 * Expects _JSONRequest:
 * {
 *   "SimulationID": <SimID>,
 *   "FileID": <FileID>
 * }
 * 
 * Returns:
 * {
 *   "StatusCode": <StatusCode>,
 *   "FileData": <base64-encoded-data>
 * }
 */
std::string NetmorphRPCInterface::NetmorphGetFile(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Netmorph/GetFile", Simulations_, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    std::string FileID;
    Handle.GetParString("FileID", FileID);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    if (!ValidOutputFileName(FileID)) {
        Logger_->Log("Netmorph/GetFile: rejected file name '"+FileID+"'", 8);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }

    // Result is complete only once the run is DONE, and Result.net is null if it failed.
    if (Handle.Sim()->NetmorphParams->State != Netmorph_DONE || !Handle.Sim()->NetmorphParams->Result.net) {
        Logger_->Log("Netmorph/GetFile: no finished Netmorph run on this simulation", 6);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    std::string NetmorphOutputDirectory(Handle.Sim()->NetmorphParams->Result.net->get_outputdirectory().chars());
    std::string FilePath(NetmorphOutputDirectory+FileID);

    // Open the file, see if it is valid.
    std::ifstream NetmorphFile(FilePath.c_str(), std::ios::binary);
    if (!NetmorphFile.good()) {
        Logger_->Log("Invalid file "+FilePath, 6);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }

    std::stringstream RawData;
    RawData << NetmorphFile.rdbuf();
    NetmorphFile.close();

    // Base64 encode the data.
    std::string Base64Data = base64_encode(reinterpret_cast<const unsigned char*>(RawData.str().c_str()), RawData.str().size());

    return Handle.StringResponse("FileData", Base64Data); // ok, with data

}

/**
 * Lists the caller's stored Netmorph output directories.
 * Expects _JSONRequest:
 * {}
 * Responds:
 * {
 *   "StatusCode": <StatusCode>,
 *   "Outputs": [ {"OutputID": <uuid>, "ModifiedUnix": <newest file mtime, s>, "Bytes": <total>, "NumFiles": <n>}, ... ]
 * }
 * Sorted by ModifiedUnix, oldest first.
 */
std::string NetmorphRPCInterface::NetmorphListOutputs(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Netmorph/ListOutputs", Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Lists the caller's own outputs unless another user is named (data is readable by all).
    std::string Owner = Util::Storage::SanitizeUsername(Handle.RequestUsername());
    if (Handle.ReqJSON().contains("Owner")) {
        if (!Handle.ReqJSON()["Owner"].is_string()) {
            return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
        }
        Owner = Util::Storage::SanitizeUsername(Handle.ReqJSON()["Owner"].get<std::string>());
    }
    nlohmann::json Outputs = nlohmann::json::array();
    std::filesystem::path Root(NetmorphOutputRoot(Owner));
    if (!IsRealDirectory(Util::Storage::UserRoot(Owner)) || !IsRealDirectory(Root)) {
        Root.clear(); // nothing listed (no such user, or not a real directory)
    }
    std::error_code Err;
    std::filesystem::directory_iterator It, End;
    if (!Root.empty()) {
        It = std::filesystem::directory_iterator(Root, Err);
    }
    for (; !Err && It != End; It.increment(Err)) {
        std::string OutputID = It->path().filename().string();
        if (!ValidOutputID(OutputID) || !IsRealDirectory(It->path())) {
            continue;
        }
        int64_t Bytes = 0, Newest = 0;
        std::vector<OutputFileInfo> Files = ListRegularFiles(It->path());
        for (const OutputFileInfo& File : Files) {
            Bytes += File.Bytes;
            Newest = std::max(Newest, File.ModifiedUnix);
        }
        nlohmann::json Entry;
        Entry["OutputID"] = OutputID;
        Entry["ModifiedUnix"] = Newest;
        Entry["Bytes"] = Bytes;
        Entry["NumFiles"] = int64_t(Files.size());
        Entry["InProgress"] = OutputInProgress(OutputID);
        Outputs.push_back(Entry);
    }
    std::sort(Outputs.begin(), Outputs.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
        return a["ModifiedUnix"].get<int64_t>() < b["ModifiedUnix"].get<int64_t>();
    });

    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
    ResponseJSON["Owner"] = Owner;
    ResponseJSON["Outputs"] = Outputs;
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

/**
 * Lists the files in one of the caller's stored Netmorph output directories.
 * Expects _JSONRequest:
 * {
 *   "OutputID": <uuid>
 * }
 * Responds:
 * {
 *   "StatusCode": <StatusCode>,
 *   "Files": [ {"Name": <file name>, "Bytes": <size>, "ModifiedUnix": <mtime, s>}, ... ]
 * }
 */
std::string NetmorphRPCInterface::NetmorphListOutputFiles(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Netmorph/ListOutputFiles", Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    std::string OutputID;
    if (!Handle.GetParString("OutputID", OutputID)) {
        return Handle.ErrResponse();
    }
    if (!ValidOutputID(OutputID)) {
        Logger_->Log("Netmorph/ListOutputFiles: rejected output ID '"+OutputID+"'", 8);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }

    std::string Owner = FindOutputOwner(OutputID, Handle.RequestUsername());
    if (Owner.empty()) {
        Logger_->Log("Netmorph/ListOutputFiles: no output directory with ID "+OutputID, 6);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    std::filesystem::path Dir = std::filesystem::path(NetmorphOutputRoot(Owner)) / OutputID;

    nlohmann::json Files = nlohmann::json::array();
    for (const OutputFileInfo& File : ListRegularFiles(Dir)) {
        nlohmann::json Entry;
        Entry["Name"] = File.Name;
        Entry["Bytes"] = File.Bytes;
        Entry["ModifiedUnix"] = File.ModifiedUnix;
        Files.push_back(Entry);
    }
    std::sort(Files.begin(), Files.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
        return a["Name"].get<std::string>() < b["Name"].get<std::string>();
    });

    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
    ResponseJSON["Owner"] = Owner;
    ResponseJSON["Files"] = Files;
    ResponseJSON["InProgress"] = OutputInProgress(OutputID);
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

/**
 * Returns a chunk of a file in one of the caller's stored Netmorph output
 * directories. Fetch large files in several calls by advancing Offset.
 * Expects _JSONRequest:
 * {
 *   "OutputID": <uuid>,
 *   "FileName": <file name, as listed by Netmorph/ListOutputFiles>,
 *   "Offset": <first byte, optional, default 0>,
 *   "Length": <bytes, optional, default 16 MiB, at most 64 MiB>
 * }
 * Responds:
 * {
 *   "StatusCode": <StatusCode>,
 *   "FileData": <base64-encoded bytes>,
 *   "Offset": <first byte returned>,
 *   "Length": <number of bytes returned>,
 *   "FileBytes": <total size of the file>,
 *   "EOF": <true if the chunk reaches the end of the file>
 * }
 */
std::string NetmorphRPCInterface::NetmorphGetOutputFile(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Netmorph/GetOutputFile", Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    std::string OutputID, FileName;
    if (!Handle.GetParString("OutputID", OutputID) || !Handle.GetParString("FileName", FileName)) {
        return Handle.ErrResponse();
    }
    int64_t Offset = 0, Length = kDefaultChunkBytes;
    if (!GetOptionalInt64(Handle.ReqJSON(), "Offset", Offset) || !GetOptionalInt64(Handle.ReqJSON(), "Length", Length)
        || Offset < 0 || Length <= 0) {
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    Length = std::min(Length, kMaxChunkBytes);
    if (!ValidOutputID(OutputID) || !ValidOutputFileName(FileName)) {
        Logger_->Log("Netmorph/GetOutputFile: rejected output ID '"+OutputID+"' or file name '"+FileName+"'", 8);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }

    // Output directories are world-writable, so open without following symlinks
    // and check the opened file itself, rather than checking the path first.
    std::string Owner = FindOutputOwner(OutputID, Handle.RequestUsername());
    if (Owner.empty()) {
        Logger_->Log("Netmorph/GetOutputFile: no output directory with ID "+OutputID, 6);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    std::string Root = NetmorphOutputRoot(Owner);
    std::string FilePath = Root + "/" + OutputID + "/" + FileName;
    int FD = OpenOutputFile(Root, OutputID, FileName);
    struct stat Info;
    if (FD < 0 || fstat(FD, &Info) != 0 || !S_ISREG(Info.st_mode)) {
        if (FD >= 0) {
            close(FD);
        }
        Logger_->Log("Netmorph/GetOutputFile: no regular file "+FilePath, 6);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    int64_t FileBytes = int64_t(Info.st_size);
    if (Offset > FileBytes) {
        close(FD);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    Length = std::min(Length, FileBytes - Offset);

    std::string Data(size_t(Length), '\0');
    int64_t Got = 0;
    while (Got < Length) {
        ssize_t N = pread(FD, Data.data() + Got, size_t(Length - Got), off_t(Offset + Got));
        if (N < 0 && errno == EINTR) {
            continue;
        }
        if (N <= 0) {
            break;
        }
        Got += N;
    }
    close(FD);
    if (Got != Length) {
        Logger_->Log("Netmorph/GetOutputFile: short read from "+FilePath, 8);
        return Handle.ErrResponse(API::BGStatusGeneralFailure);
    }

    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
    ResponseJSON["Owner"] = Owner;
    ResponseJSON["FileData"] = base64_encode(reinterpret_cast<const unsigned char*>(Data.data()), Data.size());
    ResponseJSON["Offset"] = Offset;
    ResponseJSON["Length"] = Length;
    ResponseJSON["FileBytes"] = FileBytes;
    ResponseJSON["EOF"] = (Offset + Length >= FileBytes);
    ResponseJSON["InProgress"] = OutputInProgress(OutputID);
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

}; // Close Namespace Simulator
}; // Close Namespace NES
}; // Close Namespace BG
