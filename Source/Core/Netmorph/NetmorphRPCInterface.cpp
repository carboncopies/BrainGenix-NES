#include <iostream>
#include <fstream>
#include <thread>
#include <mutex>
#include <chrono>
#include <filesystem>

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

}; // Close Namespace Simulator
}; // Close Namespace NES
}; // Close Namespace BG
