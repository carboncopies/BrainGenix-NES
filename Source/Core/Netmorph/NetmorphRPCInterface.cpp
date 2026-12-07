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

// Third-Party Libraries (BG convention: use <> instead of "")
#include <Netmorph/NetmorphRPCInterface.h>
#include <RPC/APIStatusCode.h>
#include <cpp-base64/base64.h>
#include <uuid.h>

#include <Netmorph/NetmorphManagerThread.h>
#include <Util/StoragePaths.h>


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
    Params->Progress_percent = 0;
    Params->State = Netmorph_REQUESTED;

    // Start Worker Thread
    Handle.Sim()->NetmorphParams->Sim = Handle.Sim();
    Logger_->Log("Starting Netmorph Worker Thread", 4);
    Handle.Sim()->NetmorphWorkerThread = std::thread(ExecuteNetmorphOperation, Logger_, Handle.Sim()->NetmorphParams.get());

    // Build Response
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
    ResponseJSON["NetmorphOutputDirectory"] = Handle.Sim()->NetmorphParams->OutputDirectory;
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

    nlohmann::json Outputs = nlohmann::json::array();
    std::error_code Err;
    std::filesystem::path Root(NetmorphOutputRoot(Handle.RequestUsername()));
    if (std::filesystem::is_directory(Root, Err)) {
        for (const auto& Dir : std::filesystem::directory_iterator(Root, Err)) {
            if (!Dir.is_directory(Err) || !ValidOutputID(Dir.path().filename().string())) {
                continue;
            }
            int64_t Bytes = 0, NumFiles = 0, Newest = 0;
            for (const auto& File : std::filesystem::directory_iterator(Dir.path(), Err)) {
                if (!File.is_regular_file(Err)) {
                    continue;
                }
                Bytes += int64_t(File.file_size(Err));
                NumFiles++;
                Newest = std::max(Newest, ModifiedUnixSeconds(File.path().string()));
            }
            nlohmann::json Entry;
            Entry["OutputID"] = Dir.path().filename().string();
            Entry["ModifiedUnix"] = Newest;
            Entry["Bytes"] = Bytes;
            Entry["NumFiles"] = NumFiles;
            Outputs.push_back(Entry);
        }
    }
    std::sort(Outputs.begin(), Outputs.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
        return a["ModifiedUnix"].get<int64_t>() < b["ModifiedUnix"].get<int64_t>();
    });

    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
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

    std::error_code Err;
    std::filesystem::path Dir = std::filesystem::path(NetmorphOutputRoot(Handle.RequestUsername())) / OutputID;
    if (!std::filesystem::is_directory(Dir, Err)) {
        Logger_->Log("Netmorph/ListOutputFiles: no output directory "+Dir.string(), 6);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }

    nlohmann::json Files = nlohmann::json::array();
    for (const auto& File : std::filesystem::directory_iterator(Dir, Err)) {
        if (!File.is_regular_file(Err)) {
            continue;
        }
        nlohmann::json Entry;
        Entry["Name"] = File.path().filename().string();
        Entry["Bytes"] = int64_t(File.file_size(Err));
        Entry["ModifiedUnix"] = ModifiedUnixSeconds(File.path().string());
        Files.push_back(Entry);
    }
    std::sort(Files.begin(), Files.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
        return a["Name"].get<std::string>() < b["Name"].get<std::string>();
    });

    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
    ResponseJSON["Files"] = Files;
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

    std::error_code Err;
    std::filesystem::path FilePath = std::filesystem::path(NetmorphOutputRoot(Handle.RequestUsername())) / OutputID / FileName;
    // Output directories are world-writable, so refuse symlinks that could point elsewhere.
    if (std::filesystem::is_symlink(FilePath, Err) || std::filesystem::is_symlink(FilePath.parent_path(), Err)
        || !std::filesystem::is_regular_file(FilePath, Err)) {
        Logger_->Log("Netmorph/GetOutputFile: no regular file "+FilePath.string(), 6);
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    int64_t FileBytes = int64_t(std::filesystem::file_size(FilePath, Err));
    if (Err || Offset > FileBytes) {
        return Handle.ErrResponse(API::BGStatusInvalidParametersPassed);
    }
    Length = std::min(Length, FileBytes - Offset);

    std::ifstream File(FilePath, std::ios::binary);
    std::string Data(size_t(Length), '\0');
    File.seekg(Offset);
    File.read(Data.data(), Length);
    if (File.gcount() != Length) {
        Logger_->Log("Netmorph/GetOutputFile: short read from "+FilePath.string(), 8);
        return Handle.ErrResponse(API::BGStatusGeneralFailure);
    }

    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = Handle.GetStatus();
    ResponseJSON["FileData"] = base64_encode(reinterpret_cast<const unsigned char*>(Data.data()), Data.size());
    ResponseJSON["Offset"] = Offset;
    ResponseJSON["Length"] = Length;
    ResponseJSON["FileBytes"] = FileBytes;
    ResponseJSON["EOF"] = (Offset + Length >= FileBytes);
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

}; // Close Namespace Simulator
}; // Close Namespace NES
}; // Close Namespace BG
