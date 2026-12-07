//=================================//
// This file is part of BrainGenix //
//=================================//


// Standard Libraries (BG convention: use <> instead of "")
#include <thread>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <cstdint>

// Third-Party Libraries (BG convention: use <> instead of "")

// Internal Libraries (BG convention: use <> instead of "")

#include <RPC/RPCManager.h>

#include <RPC/RPCHandlerHelper.h>
#include <RPC/APIStatusCode.h>


namespace BG {
namespace NES {
namespace API {


RPCManager::RPCManager(Config::Config* _Config, BG::Common::Logger::LoggingSystem* _Logger) {

    Logger_ = _Logger;

    // Initialize Server
    std::string ServerHost = _Config->Host;
    int ServerPort = _Config->PortNumber;

    // Create a unique pointer to the RPC server and initialize it with the provided port number
    RPCServer_ = std::make_unique<rpc::server>(ServerPort);

    APIClient_ = std::make_unique<SafeClient>(_Logger);

    // Register Basic Routes
    // Add predefined routes to the RPC server
    AddRoute("GetAPIVersion", _Logger, &GetAPIVersion);
    AddRoute("Echo", _Logger, &Echo);
    AddRoute("NES", Logger_, [this](std::string RequestJSON){ return NESRequest(RequestJSON);});
    AddRoute("SetCallback", Logger_, [this](std::string RequestJSON){ return SetupCallback(RequestJSON);});
    AddRoute("GetAPIChecksum", _Logger, [this](){ return ComputeChecksum(); });
    AddRoute("GetAPIManifest", _Logger, [this](){ return GetManifestJSON(); });
    

    // The server is started by Start(), once every interface has registered its
    // routes: worker threads read the route tables, which must not change while
    // requests are being handled.
}

void RPCManager::Start() {
    if (Started_) {
        return;
    }
    Started_ = true;

    int ThreadCount = std::thread::hardware_concurrency();

    // Reduced threaidng mode for debugging
    #ifdef REDUCED_THREADING_DEBUG
        ThreadCount = 1;
    #endif

    // Without this, rpclib rethrows any exception from a handler on its worker
    // thread, which terminates NES. With it, the caller gets an RPC error reply.
    RPCServer_->suppress_exceptions(true);

    Logger_->Log("Starting RPC Server With '" + std::to_string(ThreadCount) + "' Threads", 5);
    
    // Start the RPC server asynchronously with the specified thread count
    RPCServer_->async_run(ThreadCount);
}

RPCManager::~RPCManager() {
    // Destructor
    // No explicit cleanup needed as smart pointers manage the RPC server's memory
}


long RPCManager::GetBgRequestID() {
    long BgId = BgRequestID;
    BgRequestID++;
    return BgId;
}

void RPCManager::RegisterBgAPIProcess(long _BGRequestID, nlohmann::json* _BgStatusResult) {
    BgStatusResultMap[_BGRequestID] = _BgStatusResult;
}

bool RPCManager::UnRegisterBgAPIProcess(long _BGRequestID) {
    if (BgStatusResultMap.find(_BGRequestID) == BgStatusResultMap.end()) {
        return false;
    }

    BgStatusResultMap.erase(_BGRequestID);
    return true;
}

// void RPCManager::AddRequestHandler(std::string _RouteName, RouteAndHandler _Handler) {
    // RequestHandlers_.insert(std::pair<std::string, std::function<std::string>&>(_RouteName, _Handler));
// }

void RPCManager::AddRoute(std::string _RouteHandle, std::function<std::string(std::string _JSONRequest)> _Function) {
    Logger_->Log("Registering Callback For Route '" + _RouteHandle + "'", 4);
    RequestHandlers_.insert(std::pair<std::string, std::function<std::string(std::string _JSONRequest)>>(_RouteHandle, _Function));
    RouteNames_.push_back(_RouteHandle);
}


static std::string FNV1a64(const std::string& data) {
    uint64_t hash = 14695981039346656037ULL;
    const uint64_t prime = 1099511628211ULL;
    for (unsigned char c : data) { hash ^= c; hash *= prime; }
    std::ostringstream oss;
    oss << std::hex << std::setw(16) << std::setfill('0') << hash;
    return oss.str();
}

std::string RPCManager::ComputeChecksum() {
    std::vector<std::string> sorted = RouteNames_;
    std::sort(sorted.begin(), sorted.end());
    std::string joined;
    for (const auto& r : sorted) joined += r + "\n";
    return FNV1a64(joined);
}

std::string RPCManager::GetManifestJSON() {
    std::vector<std::string> sorted = RouteNames_;
    std::sort(sorted.begin(), sorted.end());
    nlohmann::json manifest = sorted;
    return manifest.dump();
}

bool BadReqID(int ReqID) {
    // *** TODO: Add some rules here for ReqIDs that should be refused.
    //           For example, keep track of the largest ReqID received
    //           and reject if ReqID is smaller than that. This is
    //           useful if ReqIDs are made using clock time or something.
    return false;
}



/**
 * This expects requests of the following format:
 * [
 *   {
 *     "ReqID": <request-id>,
 *     "AddBSNeuron": {
 *       "SimulationID": <SimID>, // Logically, this could belong outside AddBSNeuron, but we wish to reuse backward compatible functions. 
 *       "Name": <name>,
 *       "SomaID": <soma-id>,
 *       "AxonID": <axon-id>,
 *       <etc... all parameters>
 *     }
 *   },
 *   <more requests>
 * ]
 */
std::string RPCManager::NESRequest(std::string _JSONRequest, int _SimulationIDOverride, const std::string& _UsernameOverride) { // Generic JSON-based NES requests.

    // Parse Request
    //Logger_->Log(_JSONRequest, 3);
    API::HandlerData Handle(_JSONRequest, Logger_, "NES", nullptr, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    if (!Handle.ReqJSON().is_array()) {
        Logger_->Log("Bad format. Must be array of requests.", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);       
    }

    // Build Response
    nlohmann::json ResponseJSON = nlohmann::json::array(); // Create empty array for the list of responses.

    // For each request in the JSON list:
    for (const auto& req : Handle.ReqJSON()) {

        int ReqID = -1;
        //int SimulationID = -1;
        std::string ReqFunc;
        nlohmann::json ReqParams;
        nlohmann::json ReqResponseJSON;
        //std::string Response;

        // Each request is handled inside a try block: an exception (malformed
        // request, failure in a handler) fails that request, not the server,
        // and the other requests in the array are still handled.
        try {

        if (!req.is_object()) {
            Logger_->Log("Bad format. Each request must be an object.", 7);
            ReqResponseJSON["ReqID"] = ReqID;
            ReqResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusInvalidParametersPassed);
            ResponseJSON.push_back(ReqResponseJSON);
            continue;
        }

        // Get the mandatory components of a request:
        for (const auto& [req_key, req_value]: req.items()) {
            if (req_key == "ReqID") {
                ReqID = req_value.is_number_integer() ? req_value.template get<int>() : -1;
            //} else if (req_key == "SimID") {
            //    SimulationID = req_value.template get<int>();
            } else {
                ReqFunc = req_key;
                ReqParams = req_value;
            }
        }
        // if (BadReqID(ReqID)) { // e.g. < highest request ID already handled
        //     ReqResponseJSON["ReqID"] = ReqID;
        //     ReqResponseJSON["StatusCode"] = 1; // bad request id
        // } else {

        // Typically would call a specific handler from here, but let's just keep parsing.
        auto it = RequestHandlers_.find(ReqFunc);
        if (it == RequestHandlers_.end()) {
            Logger_->Log("Error, No Handler Exists For Call " + ReqFunc, 7);
            ReqResponseJSON["ReqID"] = ReqID;
            ReqResponseJSON["StatusCode"] = 1; // unknown request *** TODO: use the right code
            //Response = ReqResponseJSON.dump();
        } else {
            if (!it->second) {
                ReqResponseJSON["ReqID"] = ReqID;
                Logger_->Log("Error, Handler Is Null For Call " + ReqFunc + ", Continuing Anyway", 7);
                // ReqResponseJSON["StatusCode"] = 1; // not a valid NES request *** TODO: use the right code
            } else {
                // Logger_->Log("DEBUG -> Got Request For '" + ReqFunc + "'", 0);
                if (_SimulationIDOverride != -1) {
                    ReqParams["SimulationID"] = _SimulationIDOverride;
                    if (!_UsernameOverride.empty()) {
                        ReqParams["RequestUsername"] = _UsernameOverride;
                        ReqParams.erase("RequestUserRole");
                    }
                }
                std::string Response = it->second(ReqParams.dump()); // Calls the handler.
                // *** TODO: Either:
                //     a) Convert handlers to return nlohmann::json objects so that we
                //        can easily add ReqResponseJSON["ReqID"] = ReqID here, or,
                //     b) Convert Response back to a ReqResponseJSON here in order to
                //        add that... (This is more work, lower performance...)
                //     Right now, we do b) (sadly...)
                ReqResponseJSON = nlohmann::json::parse(Response);
                ReqResponseJSON["ReqID"] = ReqID;
            }
        }

        } catch (const std::exception& e) {
            Logger_->Log("Error handling request " + ReqFunc + ": " + e.what(), 8);
            ReqResponseJSON = nlohmann::json::object();
            ReqResponseJSON["ReqID"] = ReqID;
            ReqResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusGeneralFailure);
        } catch (...) {
            Logger_->Log("Error handling request " + ReqFunc + ": unknown exception", 8);
            ReqResponseJSON = nlohmann::json::object();
            ReqResponseJSON["ReqID"] = ReqID;
            ReqResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusGeneralFailure);
        }

        // }
        ResponseJSON.push_back(ReqResponseJSON);

    }

    std::string Response = ResponseJSON.dump();
    // if (Response.length() < 1024) { 
    //     Logger_->Log("DEBUG --> Responding: " + Response, 0); // For DEBUG
    // } else {
    //     Logger_->Log("DEBUG --> Response Omitted Due To Length", 0); // For DEBUG
    // }
    // if (!IsLoadingSim()) {
    //     std::cout << "DEBUG ---> Responding: " << ResponseJSON.dump() << '\n'; std::cout.flush();
    // }

    return Handle.ResponseAndStoreRequest(ResponseJSON, false); // See comments at ResponseAndStoreRequest().
}


std::string RPCManager::SetupCallback(std::string _JSONRequest) {

    nlohmann::json Params = nlohmann::json::parse(_JSONRequest, nullptr, false);
    if (Params.is_discarded() || !Params.is_object()
        || !Params.contains("CallbackHost") || !Params["CallbackHost"].is_string()
        || !Params.contains("CallbackPort") || !Params["CallbackPort"].is_number_integer()) {
        Logger_->Log("SetCallback: request needs string CallbackHost and integer CallbackPort", 7);
        return "{\"StatusCode\": " + std::to_string(int(API::BGStatusCode::BGStatusInvalidParametersPassed)) + "}";
    }
    std::string Host = Params["CallbackHost"].get<std::string>();
    int Port = Params["CallbackPort"].get<int>();

    APIClient_->SetHostPort(Host, Port);
    APIClient_->SetTimeout(2500);
    APIClient_->Reconnect();

    Logger_->Log("System Callback To API Service Registered To '" + Host + ":" + std::to_string(Port) + "'", 5);

    return "{\"StatusCode\": 0}";
}

bool RPCManager::MakeAPIQuery(std::string _Path, std::string _QueryJSONString, std::string* _Result) {
    
    // Ensure client is valid
    if (!APIClient_) {
        return false;
    }

    // Make Query
    APIClient_->MakeJSONQuery(_Path, _QueryJSONString, _Result);
    return true;

}

}; // Close Namespace API
}; // Close Namespace NES
}; // Close Namespace BG