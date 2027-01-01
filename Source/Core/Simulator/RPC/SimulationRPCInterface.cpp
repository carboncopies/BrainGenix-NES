#include <Simulator/RPC/SimulationRPCInterface.h>
#include <Simulator/BallAndStick/BSNeuron.h>
#include <RPC/APIStatusCode.h>
#include <Simulator/Geometries/VecTools.h>
#include <Simulator/Structs/RecordingElectrode.h>
#include <Simulator/Structs/CalciumImaging.h>
#include <Util/StoragePaths.h>
#include <Util/Metadata.h>
#include <Util/SHA256.h>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <cpp-base64/base64.h>

#include <filesystem>
#include <iostream>
#include <fstream>
#include <thread>
#include <mutex>
#include <chrono>

#ifdef __linux__
#include <malloc.h>
#include <sys/sysinfo.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_host.h>
#endif

namespace BG {
namespace NES {
namespace Simulator {

namespace {

// A refused request: the reason goes to the client and the log, and the request
// is not stored, so a save of the simulation doesn't repeat it.
std::string Refuse(API::HandlerData& _Handle, BG::Common::Logger::LoggingSystem* _Logger, const std::string& _Route, const std::string& _Why) {
    _Logger->Log(_Route + " refused: " + _Why, 7);
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusInvalidParametersPassed);
    ResponseJSON["Error"] = _Why;
    return _Handle.ResponseAndStoreRequest(ResponseJSON, false);
}

// A stored item's name, or a request that says whose it is. Anything else is a
// path within the storage, looked up as before.
bool NamesItem(const std::string& _Name, const nlohmann::json& _Request) {
    return Util::Metadata::ValidID(_Name) || (_Request.is_object() && _Request.contains("Owner"));
}

} // namespace

/**
 * Note: See bottom of file for a template that can be used to create
 * "managed task" API handlers when completing the API request could
 * take longer than the NES-API communication timeout (typically 5s).
 */




SimulationRPCInterface::SimulationRPCInterface(BG::Common::Logger::LoggingSystem* _Logger, Config::Config* _Config, VSDA::RenderPool* _RenderPool, VisualizerPool* _VisualizerPool, API::RPCManager* _RPCManager) {
    assert(_Logger != nullptr);
    assert(_Config != nullptr);
    assert(_RPCManager != nullptr);
    assert(_RenderPool != nullptr);
    assert(_VisualizerPool != nullptr);


    Config_ = _Config;
    Logger_ = _Logger;
    RenderPool_ = _RenderPool;
    VisualizerPool_ = _VisualizerPool;
    RPCManager_ = _RPCManager;



    // Register Callback For CreateSim
    // _RPCManager->AddRoute(NES_Request_handlers.at("ManTaskStatus").Route, Logger_, [this](std::string RequestJSON){ return ManTaskStatus(RequestJSON);});

    _RPCManager->AddRoute("Simulation/Create",                    std::bind(&SimulationRPCInterface::SimulationCreate, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/Reset",                     std::bind(&SimulationRPCInterface::SimulationReset, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/DeleteResidentByID",        std::bind(&SimulationRPCInterface::DeleteResidentByID, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetResourceStatus",         std::bind(&SimulationRPCInterface::GetResourceStatus, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/ResourceChecksIncludeHeap", std::bind(&SimulationRPCInterface::SetResourceChecksIncludeHeap, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/SetRandomSeed",             std::bind(&SimulationRPCInterface::SimulationSetSeed, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/LIFCAbstractedFunctional",  std::bind(&SimulationRPCInterface::LIFCAbstractedFunctional, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/LIFCPreciseSpikeTimes",     std::bind(&SimulationRPCInterface::LIFCPreciseSpikeTimes, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/SetSTDP",                   std::bind(&SimulationRPCInterface::SetSTDP, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/RunFor",                    std::bind(&SimulationRPCInterface::SimulationRunFor, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/RecordAll",                 std::bind(&SimulationRPCInterface::SimulationRecordAll, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/SetPrePostStrength",        std::bind(&SimulationRPCInterface::SetPrePostStrength, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/SetAllStrength",            std::bind(&SimulationRPCInterface::SetAllStrength, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/BatchSetPrePostStrength",   std::bind(&SimulationRPCInterface::BatchSetPrePostStrength, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/GetSpikeTimes",             std::bind(&SimulationRPCInterface::SimulationGetSpikeTimes, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetRecording",              std::bind(&SimulationRPCInterface::SimulationGetRecording, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetStatus",                 std::bind(&SimulationRPCInterface::SimulationGetStatus, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetGeoCenter",              std::bind(&SimulationRPCInterface::SimulationGetGeoCenter, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetBoundingBox",            std::bind(&SimulationRPCInterface::SimulationGetBoundingBox, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/AttachRecordingElectrodes", std::bind(&SimulationRPCInterface::AttachRecordingElectrodes, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/SetRecordInstruments",      std::bind(&SimulationRPCInterface::SetRecordInstruments, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetInstrumentRecordings",   std::bind(&SimulationRPCInterface::GetInstrumentRecordings, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/Save",                      std::bind(&SimulationRPCInterface::SimulationSave, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetSave",                   std::bind(&SimulationRPCInterface::SimulationGetSave, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/Load",                      std::bind(&SimulationRPCInterface::SimulationLoad, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/SaveModel",                 std::bind(&SimulationRPCInterface::SimulationSaveModel, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/LoadModel",                 std::bind(&SimulationRPCInterface::SimulationLoadModel, this, std::placeholders::_1));

    _RPCManager->AddRoute("Simulation/GetSomaPositions",          std::bind(&SimulationRPCInterface::GetSomaPositions, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetConnectome",             std::bind(&SimulationRPCInterface::GetConnectome, this, std::placeholders::_1));
    _RPCManager->AddRoute("Simulation/GetAbstractConnectome",     std::bind(&SimulationRPCInterface::GetAbstractConnectome, this, std::placeholders::_1));

    _RPCManager->AddRoute("ManTaskStatus",                        std::bind(&SimulationRPCInterface::ManTaskStatus, this, std::placeholders::_1));

    // *** WHY IS THE FOLLOWING COMMENTED OUT?
    // _RPCManager->AddRoute("CalciumImagingAttach", std::bind(&SimulationRPCInterface::CalciumImagingAttach, this, std::placeholders::_1));
    // _RPCManager->AddRoute("CalciumImagingShowVoxels", std::bind(&SimulationRPCInterface::CalciumImagingShowVoxels, this, std::placeholders::_1));
    // _RPCManager->AddRoute("CalciumImagingRecordAposteriori", std::bind(&SimulationRPCInterface::CalciumImagingRecordAposteriori, this, std::placeholders::_1));

    // Start SE Thread
    StopThreads_ = false;

}

SimulationRPCInterface::~SimulationRPCInterface() {

    Logger_->Log("Signaling To Worker Threads To Stop", 1);
    StopThreads_ = true;

    Logger_->Log("Joining Simulation Worker Threads", 2);
    for (unsigned int i = 0; i < SimulationThreads_.size(); i++) {
        //SimulationThreads_[i].join();
        std::thread* SimThread = SimulationThreads_.read(i);
        if (SimThread && SimThread->joinable()) { // null once the Simulation was deleted
            SimThread->join();
        }
    }

    // Managed task threads must be joined before their std::thread objects are destroyed.
    std::lock_guard<std::mutex> lock(ManTaskMtx);
    for (auto& [TaskID, TaskData] : ManagerTasks) {
        if (TaskData && TaskData->Task && TaskData->Task->joinable()) {
            TaskData->Task->join();
        }
    }
}

bool LoadFileIntoString(const std::string& FilePath, std::string& FileContents) {

    std::ifstream LoadFile(FilePath);
    if (!LoadFile.is_open()) return false;

    // Reserve all the necessary space in the string up-front.
    LoadFile.seekg(0, std::ios::end);   
    FileContents.reserve(LoadFile.tellg());
    LoadFile.seekg(0, std::ios::beg);

    FileContents.assign((std::istreambuf_iterator<char>(LoadFile)), std::istreambuf_iterator<char>());
    return true;    
}

// A API::ManagerTaskData struct must have been prepared. The thread is launched here.
int SimulationRPCInterface::AddManagerTask(std::unique_ptr<API::ManagerTaskData>& TaskData, TaskFunctionPtr TaskThread) {
    std::lock_guard<std::mutex> lock(ManTaskMtx);

    ExpireManagerTasks();

    if (TaskData->InputSim) {
        // Keep the Simulation alive until the task ends, even if it is deleted meanwhile.
        TaskData->InputSimRef = Simulations_.get(TaskData->InputSim->ID);
        if (!TaskData->InputSimRef) {
            Logger_->Log("Managed task refused: its Simulation was deleted", 8);
            return -1;
        }
        TaskData->InputSim->IncRunningManagedTasksCounter();
    }

    // Get Task ID
    int TaskID = NextManTaskID;
    NextManTaskID++;
    TaskData->ID = TaskID;

    // An exception escaping a thread function terminates the whole server, so
    // every task runs inside a catch-all that marks the task failed instead.
    API::ManagerTaskData* Data = TaskData.get();
    BG::Common::Logger::LoggingSystem* Logger = Logger_;
    TaskData->Task = std::make_unique<std::thread>([this, TaskThread, Data, Logger]() {
        try {
            TaskThread(this, Data);
        } catch (const std::exception& e) {
            Logger->Log("Managed task " + std::to_string(Data->ID) + " failed with exception: " + e.what(), 8);
            Data->SetStatus(API::ManagerTaskStatus::GeneralFailure);
        } catch (...) {
            Logger->Log("Managed task " + std::to_string(Data->ID) + " failed with an unknown exception", 8);
            Data->SetStatus(API::ManagerTaskStatus::GeneralFailure);
        }
        if (Data->InputSim) Data->InputSim->DecRunningManagedTasksCounter();
        Data->InputSimRef.reset();
        Data->ThreadDone = true; // Must stay the last step: after this the task may be expired and freed.
    });

    // Place task data into ManagerTasks
    ManagerTasks[TaskID] = std::shared_ptr<API::ManagerTaskData>(TaskData.release());

    return TaskID;
}

// Drops finished tasks whose results were delivered a while ago, or that were
// never asked for. Call with ManTaskMtx held.
void SimulationRPCInterface::ExpireManagerTasks() {
    auto Now = std::chrono::steady_clock::now();
    for (auto it = ManagerTasks.begin(); it != ManagerTasks.end(); ) {
        API::ManagerTaskData* TaskData = it->second.get();
        if (TaskData && TaskData->Expired(Now, ManTaskKeepAfterDelivery_, ManTaskKeepUnclaimed_)) {
            if (TaskData->Task && TaskData->Task->joinable()) {
                TaskData->Task->join(); // Already done (ThreadDone), so this returns at once.
            }
            it = ManagerTasks.erase(it);
        } else {
            ++it;
        }
    }
}

/**
 * Expects _JSONRequest:
 * {
 *   "TaskID": <Manager-Task-ID>
 * }
 * 
 * Responds:
 * {
 *   "StatusCode": <status-code>,
 *   "TaskStatus": <task-status-code>
 * }
 */
std::string SimulationRPCInterface::ManTaskStatus(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "ManTaskStatus", &Simulations_, true, true); // Not Sim specific.
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

// *** NOTE: By passing JSON objects/components as strings and then having to
//           parse them into JSON objects again, the handlers above are doing
//           a bunch of unnecessary extra work - you can just pass references
//           to components of a JSON object as a JSON object.
//           E.g. call AddBSNeuron(ReqParams) where ReqParams is as obtained
//           in NESRequest() below.
    // Set Params
    int ManTaskID = -1;
    if (!Handle.GetParInt("TaskID", ManTaskID)) {
        return Handle.ErrResponse();
    }

    // Get Manager Task Data
    std::shared_ptr<API::ManagerTaskData> TaskData;
    {
        std::lock_guard<std::mutex> lock(ManTaskMtx);
        ExpireManagerTasks();
        auto it = ManagerTasks.find(ManTaskID);
        if (it == ManagerTasks.end()) {
            return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
        }
        TaskData = it->second;
    }
    if (!TaskData) {
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }

    // The task thread may be publishing its result right now; StatusResponse
    // reads it under the task's own lock (and without holding ManTaskMtx, so a
    // large result being serialized doesn't hold up other tasks).
    return TaskData->StatusResponse(int(Handle.GetStatus()));
}

/**
 * Expects "Name" and "Seed" parameters.
 */
std::string SimulationRPCInterface::SimulationCreate(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/Create", &Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Parse Request
    std::string SimulationName;
    if (!Handle.GetParString("Name", SimulationName)) {
        return Handle.ErrResponse();
    }
    Logger_->Log("New Sim Has Name " + SimulationName, 3);


    // Build New Simulation Object, fully set up before it is published in Simulations_.
    auto NewSim = std::make_unique<Simulation>(Logger_);
    Simulation* Sim = NewSim.get();
    Sim->Name = SimulationName;
    Sim->OwnerUsername = Handle.RequestUsername();
    Util::Storage::EnsureUserRoot(Sim->OwnerUsername);
    Sim->SetRandomSeed(0);
    Sim->CurrentTask = SIMULATION_NONE;

    // The engine thread's index in SimulationThreads_ must equal the Simulation's
    // ID (DeleteResidentByID joins SimulationThreads_[ID]). Concurrent creates could
    // interleave the two appends, so both happen under one lock.
    {
        std::lock_guard<std::mutex> lock(SimCreateMtx_);
        size_t idx = Simulations_.size();
        Sim->ID = idx;
        Simulations_.append(std::move(NewSim));
        size_t ThreadIdx = SimulationThreads_.append(std::make_unique<std::thread>(&SimulationEngineThread, Logger_, Sim, RenderPool_, VisualizerPool_, &StopThreads_));
        assert(ThreadIdx == idx);
        (void)ThreadIdx;
    }

    // Return the simulation's ID, and its permanent SimulationUUID (the ID its
    // stored items record in their metadata links; see Docs/Metadata.md).
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = int(Handle.GetStatus());
    ResponseJSON["SimulationID"] = Sim->ID;
    ResponseJSON["SimulationUUID"] = Sim->UUID;
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

std::string SimulationRPCInterface::SimulationReset(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/Reset", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    Handle.Sim()->CurrentTask = SIMULATION_RESET; // request a reset be done
    Handle.Sim()->WorkRequested = true;

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

void SimulationRPCInterface::DeleteResidentByIDTask(API::ManagerTaskData & TaskData) {
    // 1. Check if this is a valid Simulation to delete.
    int SimID = TaskData.InputInt;
    if ((SimID < 0) || (SimID>=Simulations_.size())) {
        Logger_->Log("Sim "+std::to_string(SimID)+" to delete is out of range", 8);
        TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
        return;
    }
    // Hold a reference so the object stays valid throughout, whatever else happens.
    std::shared_ptr<Simulation> SimRef = Simulations_.get(SimID);
    Simulation* SimToDelete = SimRef.get();
    if (!SimToDelete) {
        Logger_->Log("Sim "+std::to_string(SimID)+" to delete has already been deleted", 8);
        TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
        return;
    }

    // 2. The DeleteResidentByID handler has already set Deleting while holding the
    //    Simulation's request lock, so no request handler can start new work on it.
    //    Taking the lock once here waits for any handler that got in before that.
    { std::lock_guard<std::recursive_mutex> Barrier(SimToDelete->RequestMtx); }

    // 3. Ensure possible Netmorph thread is inactive or becomes inactivated.
    if (SimToDelete->NetmorphWorkerThread.joinable()) {
        SimToDelete->NetmorphWorkerThread.join(); // Wait for thread to complete
        SimToDelete->NetmorphWorkerThread = std::thread();
    }

    // 4. Ensure there are no pending Managed Task threads running.
    constexpr int MaxManagedTaskWait_s = 600;
    int Waited_s = 0;
    while (SimToDelete->GetRunningManagedTasksCounter() > 0 && Waited_s < MaxManagedTaskWait_s) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        Waited_s++;
    }
    if (SimToDelete->GetRunningManagedTasksCounter() > 0) {
        Logger_->Log("Sim "+std::to_string(SimID)+" to delete timeout while waiting for managed tasks to complete, not deleted", 8);
        SimToDelete->Deleting = false; // Usable again; the client may retry the delete later.
        TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
        return;
    }

    // 5. Terminate and remove the Simulation Thread.
    SimToDelete->KeepResident = false; // Stop thread for this specific simulation
    std::thread* SimThread = SimulationThreads_.read(SimToDelete->ID);
    if (SimThread && SimThread->joinable()) {
        SimThread->join(); // Wait to ensure stopped
    }
    SimulationThreads_.remove(SimToDelete->ID);

    // 6. Delete the Simulation object and all its associated data. The memory is
    //    freed when SimRef (and any reference a late request still holds) is released.
    Simulations_.remove(SimID);
    SimRef.reset();
    Logger_->Log("Removed memory resident simulation with ID "+std::to_string(SimID), 3);

    TaskData.SetStatus(API::ManagerTaskStatus::Success);
}

void DeleteResidentByIDTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->DeleteResidentByIDTask(*TaskData); // Run the rest back in the Manager for full context.
}

/**
 * Delete the simulation indicated by its ID from the memory-resident simulations.
 * This can be used to free up resources.
 * This is a managed request and completion should be tested with ManTaskStatus.
 */
std::string SimulationRPCInterface::DeleteResidentByID(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/DeleteResidentByID", &Simulations_, false, false);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> DeleteResidentByIDTaskData = std::make_unique<API::ManagerTaskData>(API::DeleteResidentByIDTask);

    // Note that this managed request needs to know the Simulation to delete.
    DeleteResidentByIDTaskData->InputInt = Handle.Sim()->ID;

    // Claim the Simulation for deletion while holding its request lock (Handle
    // holds it): HandlerData then refuses every later request on it, including a
    // second delete (e.g. a client retry), so only one delete task runs.
    Handle.Sim()->Deleting = true;

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(DeleteResidentByIDTaskData, DeleteResidentByIDTaskThread);
    if (TaskID<0) {
        Handle.Sim()->Deleting = false;
        Logger_->Log("Unable to launch DeleteResidentByID Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    Handle.ResetThisSimulation(); // Just in case deletion is super fast
    return Handle.ResponseWithID("TaskID", TaskID);
}

void SimulationRPCInterface::GetResourceStatusTask(API::ManagerTaskData & TaskData) {
    // 1. Get System-wide available memory
    size_t system_free = 0;
#ifdef __linux__
    struct sysinfo si;
    if (sysinfo(&si) == 0) {
        // freeram: totally unused memory
        // bufferram: memory used for temporary block device storage
        // Multiply by mem_unit to get actual byte count
        system_free = (size_t)(si.freeram + si.bufferram) * si.mem_unit;
    }
#elif defined(__APPLE__)
    vm_statistics64_data_t vm_stats;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    mach_port_t host = mach_host_self();
    if (host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm_stats), &count) == KERN_SUCCESS) {
        vm_size_t page_size = 0;
        host_page_size(host, &page_size);
        system_free = (size_t)(vm_stats.free_count + vm_stats.inactive_count + vm_stats.speculative_count) * page_size;
    }
    mach_port_deallocate(mach_task_self(), host);
#endif
    size_t totalRAMfree = system_free;

    // This is optional, because it can take quite long.
#ifdef __linux__
    if (ResourceChecksIncludeHeap) {
        // 2. Get Internal Heap available memory
        struct mallinfo2 mi = mallinfo2();
        
        // fordblks: Total quantity of free space in the heap
        size_t internal_free = (size_t)mi.fordblks;

        totalRAMfree += internal_free;
    }
#endif

    nlohmann::json Output;
    Output["RAMfree"] = totalRAMfree;
    TaskData.Finish(std::move(Output), API::ManagerTaskStatus::Success);
}

void GetResourceStatusTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->GetResourceStatusTask(*TaskData); // Run the rest back in the Manager for full context.
}

/**
 * Return information about available resources (e.g. RAM).
 * This is a managed request and completion should be tested with ManTaskStatus.
 */
std::string SimulationRPCInterface::GetResourceStatus(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetResourceStatus", &Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> GetResourceStatusTaskData = std::make_unique<API::ManagerTaskData>(API::GetResourceStatusTask);

    // Note that this managed request does not need any GetResourceStatusTaskData->InputData.

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(GetResourceStatusTaskData,GetResourceStatusTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch GetResourceStatus Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    return Handle.ResponseWithID("TaskID", TaskID);
}

std::string SimulationRPCInterface::SetResourceChecksIncludeHeap(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/ResourceChecksIncludeHeap", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    bool resourcechecksincludeheap;
    Handle.GetParBool("IncludeHeap", resourcechecksincludeheap);

    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    ResourceChecksIncludeHeap = resourcechecksincludeheap;

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::SimulationSetSeed(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/SetRandomSeed", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    int Seed;
    Handle.GetParInt("Seed", Seed);

    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    Handle.Sim()->SetRandomSeed(Seed);

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::LIFCAbstractedFunctional(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/LIFCAbstractedFunctional", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    bool useabstractedLIFreceptors;
    Handle.GetParBool("UseAbstractedFunctional", useabstractedLIFreceptors);

    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    Handle.Sim()->use_abstracted_LIF_receptors = useabstractedLIFreceptors;

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::LIFCPreciseSpikeTimes(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/LIFCPreciseSpikeTimes", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    bool useprecisespiketimes;
    Handle.GetParBool("UsePreciseSpikeTimes", useprecisespiketimes);

    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    Handle.Sim()->triangulate_precise_spiketimes = useprecisespiketimes;

    // Return Result ID
    return Handle.ErrResponse(); // ok
}



std::string SimulationRPCInterface::SetSTDP(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/SetSTDP", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    bool DoSTDP;
    Handle.GetParBool("DoSTDP", DoSTDP);

    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Optional: Mode = "Legacy" | "Nearest". Absent: the mode stays as it is.
    auto ModeIt = Handle.ReqJSON().find("Mode");
    if (ModeIt != Handle.ReqJSON().end()) {
        if (ModeIt->is_string() && (ModeIt->get<std::string>() == "Legacy")) {
            Handle.Sim()->STDPMode = Simulation::STDP_LEGACY;
        } else if (ModeIt->is_string() && (ModeIt->get<std::string>() == "Nearest")) {
            Handle.Sim()->STDPMode = Simulation::STDP_NEAREST;
        } else {
            Logger_->Log("Error: Invalid Mode in Simulation/SetSTDP (expected \"Legacy\" or \"Nearest\")", 7);
            return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
        }
    }

    Handle.Sim()->STDP = DoSTDP;

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

// This request starts at Simulation Task.
std::string SimulationRPCInterface::SimulationRunFor(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/RunFor", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    float RunTime = -1.0;
    float Dt = 1.0;
    if ((!Handle.GetParFloat("Runtime_ms", RunTime)) ||
        (!Handle.GetParFloat("Dt_ms", Dt))) {
        return Handle.ErrResponse();
    }
    if (RunTime <= 0.0) {
        Logger_->Log("Parameter error, Runtime_ms must be >= 0", 7);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }
    if (Dt <= 0.0) {
        Logger_->Log("Parameter error, Dt_ms must be >= 0", 7);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }
    Handle.Sim()->RunTimes_ms = RunTime;
    Handle.Sim()->Dt_ms = Dt;
    Handle.Sim()->CurrentTask = SIMULATION_RUNFOR; // request work be done
    Handle.Sim()->WorkRequested = true;

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::SimulationRecordAll(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/RecordAll", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    float MaxRecordTime = -1.0;
    if (!Handle.GetParFloat("MaxRecordTime_ms", MaxRecordTime)) {
        return Handle.ErrResponse();
    }
    Handle.Sim()->SetRecordAll(MaxRecordTime);

    // Return Result ID
    return Handle.ErrResponse(); // ok
}


namespace {

// Optional "Neurotransmitter" argument of the strength routes.
// Returns false (and sets Err) if present but invalid.
// Absent (or null, or "") -> NTs stays empty / -1 = legacy behavior.
bool ParseNTName(const nlohmann::json& J, int& NT) {
    if (J.is_null()) { NT = -1; return true; }
    if (!J.is_string()) return false;
    const std::string Name = J.get<std::string>();
    if (Name.empty()) NT = -1;
    else if (Name == "AMPA") NT = Connections::AMPA;
    else if (Name == "GABA") NT = Connections::GABA;
    else if (Name == "NMDA") NT = Connections::NMDA;
    else return false;
    return true;
}

// Single value (string) -> NTs has Count copies; list of strings -> one per entry (length must equal Count).
bool ParseOptionalNT(const nlohmann::json& Req, size_t Count, bool AllowList, std::vector<int>& NTs) {
    NTs.clear();
    auto it = Req.find("Neurotransmitter");
    if (it == Req.end()) return true;
    if (it->is_array()) {
        if ((!AllowList) || (it->size() != Count)) return false;
        for (const auto& e : *it) {
            int NT;
            if (!ParseNTName(e, NT)) return false;
            NTs.push_back(NT);
        }
        return true;
    }
    int NT;
    if (!ParseNTName(*it, NT)) return false;
    if (NT >= 0) NTs.assign(Count, NT);
    return true;
}

} // namespace

std::string SimulationRPCInterface::SetPrePostStrength(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/SetPrePostStrength", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    int PreSyn, PostSyn;
    float Conductance_nS;
    if ((!Handle.GetParInt("PreSyn", PreSyn)) ||
        (!Handle.GetParInt("PostSyn", PostSyn)) ||
        (!Handle.GetParFloat("Conductance_nS", Conductance_nS))) {
        return Handle.ErrResponse();
    }

    // Optional: Neurotransmitter = "AMPA" | "GABA" | "NMDA". Absent: legacy behavior.
    std::vector<int> NTs;
    if (!ParseOptionalNT(Handle.ReqJSON(), 1, false, NTs)) {
        Logger_->Log("Error: Invalid Neurotransmitter in Simulation/SetPrePostStrength (expected \"AMPA\", \"GABA\" or \"NMDA\")", 7);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }

    if (!Handle.Sim()->UpdatePrePostStrength(PreSyn, PostSyn, Conductance_nS, NTs.empty() ? -1 : NTs.at(0))) {
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::SetAllStrength(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/SetAllStrength", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    float Conductance_nS;
    if (!Handle.GetParFloat("Conductance_nS", Conductance_nS)) {
        return Handle.ErrResponse();
    }

    // Optional: Neurotransmitter = "AMPA" | "GABA" | "NMDA". Absent: legacy behavior.
    std::vector<int> NTs;
    if (!ParseOptionalNT(Handle.ReqJSON(), 1, false, NTs)) {
        Logger_->Log("Error: Invalid Neurotransmitter in Simulation/SetAllStrength (expected \"AMPA\", \"GABA\" or \"NMDA\")", 7);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }

    Handle.Sim()->UpdateAllStrength(Conductance_nS, NTs.empty() ? -1 : NTs.at(0));

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::BatchSetPrePostStrength(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/BatchSetPrePostStrength", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    std::vector<int> PreSyn, PostSyn;
    std::vector<float> Conductance_nS;
    if ((!Handle.GetParVecInt("PreSyn", PreSyn)) ||
        (!Handle.GetParVecInt("PostSyn", PostSyn)) ||
        (!Handle.GetParVecFloat("Conductance_nS", Conductance_nS))) {
        return Handle.ErrResponse();
    }

    // Optional: Neurotransmitter = "AMPA" | "GABA" | "NMDA" for all entries, or a list with one entry per pair.
    std::vector<int> NTs;
    if (!ParseOptionalNT(Handle.ReqJSON(), PreSyn.size(), true, NTs)) {
        Logger_->Log("Error: Invalid Neurotransmitter in Simulation/BatchSetPrePostStrength (expected \"AMPA\", \"GABA\" or \"NMDA\", or a list with one entry per pair)", 7);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }

    if (!Handle.Sim()->UpdateBatchPrePostStrength(PreSyn, PostSyn, Conductance_nS, NTs)) {
        return Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::SimulationGetSpikeTimes(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetSpikeTimes", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Return JSON
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = 0; // ok
    ResponseJSON["SpikeTimes"] = Handle.Sim()->GetSpikeTimesJSON();
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

// The function that handles the request.
void SimulationRPCInterface::SimulationGetRecordingTask(API::ManagerTaskData & TaskData) {

    nlohmann::json Output;
    try {
        Output["Recording"] = TaskData.InputSim->GetRecordingJSON(TaskData.InputFlags[0]); //TaskData.InputSim->RecordingBlob;
    } catch (const std::exception& E) {
        Logger_->Log(std::string("Simulation/GetRecording failed: ") + E.what(), 8);
        TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
        return;
    }

    TaskData.Finish(std::move(Output), API::ManagerTaskStatus::Success); // Signal task done
}

// The threadable function that calls the task handler above.
void SimulationGetRecordingTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->SimulationGetRecordingTask(*TaskData); // Run the rest back in the Manager for full context.
}

/**
 * Collecting and converting a large recording to JSON can take longer than
 * the NES request timeout, so this is a managed request and completion should
 * be tested with ManTaskStatus. The recording is then found in the "Recording"
 * field of the ManTaskStatus response.
 *
 * With the optional parameter Packed = true the arrays of numbers come in a
 * compact, exact form (see Util/PackedArray.h and Docs/API.md).
 */
std::string SimulationRPCInterface::SimulationGetRecording(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetRecording", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    bool Packed = false;
    nlohmann::json::iterator PackedPar;
    if (Handle.FindPar("Packed", PackedPar, true) && !Handle.GetParBool("Packed", Packed)) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> SimulationGetRecordingTaskData = std::make_unique<API::ManagerTaskData>(API::SimulationGetRecordingTask);

    SimulationGetRecordingTaskData->InputSim = Handle.Sim();
    SimulationGetRecordingTaskData->InputFlags[0] = Packed;

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(SimulationGetRecordingTaskData, SimulationGetRecordingTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch SimulationGetRecording Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    return Handle.ResponseWithID("TaskID", TaskID);
}

std::string SimulationRPCInterface::SimulationGetStatus(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetStatus", &Simulations_, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Return JSON
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = 0; // ok
    ResponseJSON["IsSimulating"] = (bool)(Handle.Sim()->IsProcessing || Handle.Sim()->WorkRequested || Handle.Sim()->IsRendering);
    ResponseJSON["RealWorldTimeRemaining_ms"] = 0.0;
    ResponseJSON["RealWorldTimeElapsed_ms"] = 0.0;
    ResponseJSON["InSimulationTime_ms"] = Handle.Sim()->T_ms;
    ResponseJSON["InSimulationTimeRemaining_ms"] = 0.0;
    ResponseJSON["PercentComplete"] = 0.0;
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}


std::string SimulationRPCInterface::SimulationSave(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/Save", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    //std::cout << "Number of stored requests: " << Handle.Sim()->NumStoredRequests() << "\n\n";
    //std::cout << Handle.Sim()->StoredRequestsToString() << '\n';

    nlohmann::json ClientContext, UserFields;
    bool Unused = false;
    std::string MetadataWhy;
    if (!Util::Metadata::ParseCreateRequest(Handle.ReqJSON(), ClientContext, UserFields, Unused, MetadataWhy, false)) {
        Logger_->Log("Simulation/Save refused: " + MetadataWhy, 7);
        nlohmann::json ResponseJSON;
        ResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusInvalidParametersPassed);
        ResponseJSON["Error"] = MetadataWhy;
        return Handle.ResponseAndStoreRequest(ResponseJSON, false);
    }

    std::string SavedSimName = Handle.Sim()->StoredRequestsSave();
    if (SavedSimName.empty()) {
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }
    Logger_->Log("Saved Simulation with "+std::to_string(Handle.Sim()->NumStoredRequests())+" stored requets to "+SavedSimName, 3);

    std::string Owner = Util::Storage::SanitizeUsername(Handle.Sim()->OwnerUsername);
    if (!Util::Metadata::WriteFileItem(Util::Metadata::Kind::SavedSimulation, Owner, SavedSimName, Handle.RequestUsername(),
                                       ClientContext, UserFields, Handle.Sim()->Links())) {
        Logger_->Log("Simulation/Save: could not write the metadata of " + SavedSimName, 7);
    }

    // Return Saved File Name
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = int(Handle.GetStatus());
    ResponseJSON["SavedSimName"] = SavedSimName;
    ResponseJSON["SimulationUUID"] = Handle.Sim()->UUID;
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

std::string SimulationRPCInterface::SimulationGetSave(std::string _JSONRequest) {

    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetSave", &Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    //std::cout << "Number of stored requests: " << Handle.Sim()->NumStoredRequests() << "\n\n";
    //std::cout << Handle.Sim()->StoredRequestsToString() << '\n';

    std::string SaveName;
    Handle.GetParString("SaveHandle", SaveName);

    // Minor security feature (probably still exploitable, so be warned!)
    // We just remove .. from the incoming handle for the image, since they're just files right now
    // as such, if we didnt strip that, then people could read any files on the server!
    // Also, we prepend a '.' so people can't try and get to the root
    std::string Pattern = "..";
    std::string::size_type i = SaveName.find(Pattern);
    while (i != std::string::npos) {
        Logger_->Log("Detected '..' In SaveName, It's Possible That Someone Is Trying To Do Something Nasty", 8);
        SaveName.erase(i, Pattern.length());
        i = SaveName.find(Pattern, i);
    }
    std::string RelativeHandle = "SavedSimulations/" + SaveName + ".NES";
    std::string SafeHandle = Util::Storage::FindExisting(RelativeHandle, Handle.RequestUsername());
    if (SafeHandle.empty()) {
        SafeHandle = Util::Storage::Resolve(Handle.RequestUsername(), RelativeHandle);
    }


    // Now Check If The Handle Is Valid, If So, Load It
    std::ifstream DataStream(SafeHandle.c_str(), std::ios::binary);
    std::string RawData;
    if (DataStream.good()) {
        std::stringstream Buffer;
        Buffer << DataStream.rdbuf();
        RawData = Buffer.str();
        DataStream.close();

    } else {
        Logger_->Log("An Invalid SaveHandle Was Provided " + SafeHandle, 6);
        nlohmann::json ResponseJSON;
        ResponseJSON["StatusCode"] = 2; // error
        return ResponseJSON.dump();
    }

    // Now, Convert It To Base64
    std::string Base64Data = base64_encode(reinterpret_cast<const unsigned char*>(RawData.c_str()), RawData.length());


    return Handle.StringResponse("SaveData", Base64Data);
}

/**
 * The name of the simulation that a save was made from, as the save's metadata
 * links record it (from NES 1.12.0). _LoadedFrom is the load task's
 * description of the save: {"kind", "id", "owner", "sha256"}.
 */
static std::string SavedSimulationName(const nlohmann::json& _LoadedFrom) {
    nlohmann::json Doc;
    if (_LoadedFrom.is_object() && _LoadedFrom.contains("owner")
        && Util::Metadata::Read(Util::Metadata::MetadataPath(Util::Metadata::Kind::SavedSimulation, _LoadedFrom.value("owner", ""), _LoadedFrom.value("id", "")), Doc)
        && Doc.contains("links") && Doc["links"].is_object()
        && Doc["links"].contains("simulation_name") && Doc["links"]["simulation_name"].is_string()) {
        return Doc["links"]["simulation_name"].get<std::string>();
    }
    return Simulation::UnnamedLoadedSimulation;
}

void SimulationRPCInterface::SimLoadingTask(API::ManagerTaskData& TaskData) {
    //std::lock_guard<std::mutex> lock(ManTaskMtx);

    // *** Not sure if we should prepend with "std::string loadresponse = " to keep the full
    //     record of the loading requests in the task output JSON.

    // Build New Simulation Object, fully set up before it is published in Simulations_.
    auto NewSim = std::make_unique<Simulation>(Logger_);
    Simulation* Sim = NewSim.get();
    Sim->Name = SavedSimulationName(TaskData.InputJSON);
    Sim->CurrentTask = SIMULATION_NONE;
    Sim->SetRandomSeed(0);
    // Owned by whoever asked for the load (requests no longer re-assign owners).
    if (!TaskData.RequestUsername.empty()) {
        Sim->OwnerUsername = TaskData.RequestUsername;
        Util::Storage::EnsureUserRoot(Sim->OwnerUsername);
    }

    // Same index pairing as in SimulationCreate.
    {
        std::lock_guard<std::mutex> lock(SimCreateMtx_);
        size_t idx = Simulations_.size();
        Sim->ID = idx;
        Simulations_.append(std::move(NewSim));
        size_t ThreadIdx = SimulationThreads_.append(std::make_unique<std::thread>(&SimulationEngineThread, Logger_, Sim, RenderPool_, VisualizerPool_, &StopThreads_));
        assert(ThreadIdx == idx);
        (void)ThreadIdx;
    }


    // Items this simulation makes link to the save it was loaded from
    // (including the Netmorph output its replayed requests may make).
    if (!TaskData.InputJSON.is_null()) {
        std::lock_guard<std::mutex> Lock(Sim->MetadataMtx);
        Sim->LoadedFrom = TaskData.InputJSON;
    }

    // Get New SimID
    size_t NewSimID = Sim->ID;
    TaskData.ReplaceSimulationID = NewSimID;

    RPCManager_->NESRequest(TaskData.InputData, NewSimID, Sim->OwnerUsername);
    nlohmann::json Output;
    Output["SimulationID"] = TaskData.ReplaceSimulationID;
    Output["SimulationUUID"] = Sim->UUID;
    TaskData.Finish(std::move(Output), API::ManagerTaskStatus::Success);
    Logger_->Log("Loading Simulation " + std::to_string(TaskData.ReplaceSimulationID) + " Completed", 2);
}

void SimLoadingTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->SimLoadingTask(*TaskData); // Run the rest back in the Manager for full context.
}

/**
 * This can be a long task (from a computer's perspective) and can lead to
 * connection closing without a response if the handler response does not
 * come for a while.
 * 
 * Do the actual loading within a task, here just launch the task and
 * return the response that it was launched, and return the task ID.
 * 
 */
// This request starts a Manager Task.
std::string SimulationRPCInterface::SimulationLoad(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/Load", &Simulations_, true, true);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Get the Simulation File Name
    std::string SavedSimName;
    if (!Handle.GetParString("SavedSimName", SavedSimName)) {
        return Handle.ErrResponse();
    }

    Logger_->Log("Loading Saved Simulation " + SavedSimName, 2);

    // Prepare data structure to run the actual Simulation loading in a task
    std::unique_ptr<API::ManagerTaskData> LoadTaskData = std::make_unique<API::ManagerTaskData>(API::SimLoadingTask);

    // Check if save file exists and load its request contents into the task data
    std::string SaveOwner, SavedSimPath;
    if (NamesItem(SavedSimName, Handle.ReqJSON())) {
        std::string Why;
        SaveOwner = Util::Metadata::ResolveOwner(Util::Metadata::Kind::SavedSimulation, SavedSimName, Handle.ReqJSON(), Handle.RequestUsername(), Why);
        if (SaveOwner.empty()) {
            return Refuse(Handle, Logger_, "Simulation/Load", Why);
        }
        SavedSimPath = Util::Metadata::ItemPath(Util::Metadata::Kind::SavedSimulation, SaveOwner, SavedSimName);
    } else { // a path within the storage
        SavedSimPath = Util::Storage::FindExisting("SavedSimulations/" + SavedSimName + ".NES", Handle.RequestUsername());
    }
    if (!LoadFileIntoString(SavedSimPath, LoadTaskData->InputData)) {
        Logger_->Log("Unable to Read Simulation Save File " + SavedSimName, 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    LoadTaskData->RequestUsername = Handle.RequestUsername();
    LoadTaskData->InputJSON = {{"kind", "SavedSimulation"}, {"id", SavedSimName}, {"sha256", Util::SHA256Hex(LoadTaskData->InputData)}};
    if (!SaveOwner.empty()) {
        LoadTaskData->InputJSON["owner"] = SaveOwner;
    }

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(LoadTaskData, SimLoadingTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch Loading Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID, and whose save it is
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = int(Handle.GetStatus());
    ResponseJSON["TaskID"] = TaskID;
    if (!SaveOwner.empty()) {
        ResponseJSON["Owner"] = SaveOwner;
    }
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

// The function that handles the request.
void SimulationRPCInterface::SimulationSaveModelTask(API::ManagerTaskData & TaskData) {

    Logger_->Log("Saving Neuronal Circuit Model " + TaskData.InputData, 2);

    // Again here: it may have been marked since the request was accepted.
    std::string Protected = Util::Metadata::WhyProtected(TaskData.InputSim->ResolvePath("Models/" + TaskData.InputData));
    if (!Protected.empty()) {
        Logger_->Log("Simulation/SaveModel refused: model " + Protected, 7);
        TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
        return;
    }

    if (!TaskData.InputSim->SaveModel(TaskData.InputData)) {
        Logger_->Log("Failed to save neuronal circuit model as "+TaskData.InputData, 8);
        TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
        return;
    }

    Logger_->Log("Saved neuronal circuit model to "+TaskData.InputData, 3);

    {
        Simulation* Sim = TaskData.InputSim;
        nlohmann::json User = TaskData.InputJSON.value("Metadata", nlohmann::json::object());
        {
            std::lock_guard<std::mutex> Lock(Sim->MetadataMtx);
            if (!User.contains("cell_types") && !Sim->CellTypes.is_null()) {
                User["cell_types"] = Sim->CellTypes;
            }
        }
        nlohmann::json Nes;
        Nes["neuron_class"] = (Sim->SimNeuronClass == LIFCNEURONS) ? "LIFC" : "SC";
        Nes["model_format"] = ModelFileVersion;
        std::string Owner = Util::Storage::SanitizeUsername(Sim->OwnerUsername);
        if (!Util::Metadata::WriteFileItem(Util::Metadata::Kind::Model, Owner, TaskData.InputData, TaskData.RequestUsername,
                                           TaskData.InputJSON.value("ClientContext", nlohmann::json::object()), User,
                                           Sim->Links(), Nes)) {
            Logger_->Log("Simulation/SaveModel: could not write the metadata of model " + TaskData.InputData, 7);
        }
    }

    TaskData.SetStatus(API::ManagerTaskStatus::Success); // Signal task done
}

// The threadable function that calls the task handler above.
void SimulationSaveModelTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->SimulationSaveModelTask(*TaskData); // Run the rest back in the Manager for full context.
}

/**
 * This saves aspects of a Simulation that define the neuronal circuit model,
 * i.e. neurons, compartments, shapes, synapses, and a few other necessary
 * parameter values.
 */
std::string SimulationRPCInterface::SimulationSaveModel(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/SaveModel", &Simulations_, false, false); // false, false if applied to Simulation object
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> SimulationSaveModelTaskData = std::make_unique<API::ManagerTaskData>(API::SimulationSaveModelTask);

    // Get the Model File Name
    std::string SavedModelName;
    if (!Handle.GetParString("Name", SavedModelName)) {
        return Handle.ErrResponse();
    }
    {
        // A model marked do_not_delete keeps its content.
        std::string Protected = Util::Metadata::WhyProtected(Handle.Sim()->ResolvePath("Models/" + SavedModelName));
        if (!Protected.empty()) {
            return Refuse(Handle, Logger_, "Simulation/SaveModel", "model " + Protected);
        }
    }
    SimulationSaveModelTaskData->InputData = SavedModelName;
    SimulationSaveModelTaskData->InputSim = Handle.Sim();
    SimulationSaveModelTaskData->RequestUsername = Handle.RequestUsername();
    {
        nlohmann::json ClientContext, UserFields;
        bool Unused = false;
        std::string MetadataWhy;
        if (!Util::Metadata::ParseCreateRequest(Handle.ReqJSON(), ClientContext, UserFields, Unused, MetadataWhy, false)) {
            Logger_->Log("Simulation/SaveModel refused: " + MetadataWhy, 7);
            nlohmann::json ResponseJSON;
            ResponseJSON["StatusCode"] = int(API::BGStatusCode::BGStatusInvalidParametersPassed);
            ResponseJSON["Error"] = MetadataWhy;
            return Handle.ResponseAndStoreRequest(ResponseJSON, false);
        }
        SimulationSaveModelTaskData->InputJSON["ClientContext"] = ClientContext;
        SimulationSaveModelTaskData->InputJSON["Metadata"] = UserFields;
    }

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(SimulationSaveModelTaskData, SimulationSaveModelTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch SimulationSaveModel Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    return Handle.ResponseWithID("TaskID", TaskID);
}

// The function that handles the request.
void SimulationRPCInterface::SimulationLoadModelTask(API::ManagerTaskData & TaskData) {

    // --> This is where you put the actual code that handles the request
    Logger_->Log("Loading Neuronal Circuit Model " + TaskData.InputData, 2);

    // *** This may need to be a task with its own thread as well, like simulation load.
    std::string ModelOwner = TaskData.InputJSON.value("Owner", "");
    std::string ModelPath = TaskData.InputJSON.value("Path", "");
    std::error_code TimeError;
    const auto Written = std::filesystem::last_write_time(ModelPath, TimeError);
    if (!TaskData.InputSim->LoadModel(TaskData.InputData, ModelPath)) {
        Logger_->Log("Failed to load neuronal circuit model "+TaskData.InputData, 8);
        TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
        return;
    }

    Logger_->Log("Loaded neuronal circuit model "+TaskData.InputData, 3);

    {
        // Later items of this simulation link to the model, and through it to
        // its Netmorph output; the model's cell types carry over.
        Simulation* Sim = TaskData.InputSim;
        nlohmann::json ModelMeta;
        std::string Checksum;
        if (!ModelOwner.empty()) {
            Util::Metadata::Read(Util::Metadata::MetadataPath(Util::Metadata::Kind::Model, ModelOwner, TaskData.InputData), ModelMeta);
            Checksum = Util::SHA256File(ModelPath);
            // Saved again while it was being read: which version it was is not certain.
            if (TimeError || std::filesystem::last_write_time(ModelPath, TimeError) != Written || TimeError) {
                Checksum.clear();
            }
        }
        std::lock_guard<std::mutex> Lock(Sim->MetadataMtx);
        Sim->LoadedFrom = {{"kind", "Model"}, {"id", TaskData.InputData}};
        if (!ModelOwner.empty()) {
            Sim->LoadedFrom["owner"] = ModelOwner;
        }
        if (!Checksum.empty()) {
            Sim->LoadedFrom["sha256"] = Checksum; // the version that was loaded, as the model may be saved again
        }
        if (ModelMeta.contains("links") && ModelMeta["links"].is_object()
            && ModelMeta["links"].contains("netmorph_output") && ModelMeta["links"]["netmorph_output"].is_string()) {
            Sim->NetmorphOutputID = ModelMeta["links"]["netmorph_output"].get<std::string>();
        }
        if (ModelMeta.contains("user") && ModelMeta["user"].is_object() && ModelMeta["user"].contains("cell_types")) {
            Sim->CellTypes = ModelMeta["user"]["cell_types"];
        }
    }

    TaskData.SetStatus(API::ManagerTaskStatus::Success); // Signal task done
}

// The threadable function that calls the task handler above.
void SimulationLoadModelTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->SimulationLoadModelTask(*TaskData); // Run the rest back in the Manager for full context.
}

/**
 * This loads and replaces aspects of a Simulation that define the neuronal circuit model,
 * i.e. neurons, compartments, shapes, synapses, and a few other necessary parameter values.
 */
std::string SimulationRPCInterface::SimulationLoadModel(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/LoadModel", &Simulations_, false, false); // false, false if applied to Simulation object
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> SimulationLoadModelTaskData = std::make_unique<API::ManagerTaskData>(API::SimulationLoadModelTask);

    // Get the Model File Name
    std::string SavedModelName;
    if (!Handle.GetParString("Name", SavedModelName)) {
        return Handle.ErrResponse();
    }
    std::string ModelOwner;
    if (NamesItem(SavedModelName, Handle.ReqJSON())) {
        std::string Why;
        ModelOwner = Util::Metadata::ResolveOwner(Util::Metadata::Kind::Model, SavedModelName, Handle.ReqJSON(), Handle.Sim()->OwnerUsername, Why);
        if (ModelOwner.empty()) {
            return Refuse(Handle, Logger_, "Simulation/LoadModel", Why);
        }
        SimulationLoadModelTaskData->InputJSON["Owner"] = ModelOwner;
        SimulationLoadModelTaskData->InputJSON["Path"] = Util::Metadata::ItemPath(Util::Metadata::Kind::Model, ModelOwner, SavedModelName);
    } else { // a path within the storage: LoadModel looks it up
        SimulationLoadModelTaskData->InputJSON = nlohmann::json::object();
    }
    SimulationLoadModelTaskData->InputData = SavedModelName;
    SimulationLoadModelTaskData->InputSim = Handle.Sim();

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(SimulationLoadModelTaskData, SimulationLoadModelTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch SimulationLoadModel Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    if (ModelOwner.empty()) {
        return Handle.ResponseWithID("TaskID", TaskID);
    }
    // Store the request with the owner that was found, so that a save of this
    // simulation loads the same model again, whoever loads that save.
    nlohmann::json Stored = Handle.ReqJSON();
    Stored["Owner"] = ModelOwner;
    Handle.Sim()->StoreRequestHandled("Simulation/LoadModel", Stored.dump());
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = int(Handle.GetStatus());
    ResponseJSON["TaskID"] = TaskID;
    ResponseJSON["Owner"] = ModelOwner;
    return Handle.ResponseAndStoreRequest(ResponseJSON, false);
}

std::string SimulationRPCInterface::SimulationGetGeoCenter(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetGeoCenter", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    
    Geometries::Vec3D GeoCenter_um = Handle.Sim()->GetGeoCenter();

    // Return GeoCenter vector
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = 0;
    Util::SetVec3(ResponseJSON, GeoCenter_um, "GeoCenter");
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}



std::string SimulationRPCInterface::SimulationGetBoundingBox(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetBoundingBox", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }
    
    // Setup floats to store max/min values
    float BottomLeftX_um = 0.0;
    float BottomLeftY_um = 0.0;
    float BottomLeftZ_um = 0.0;
    float TopRightX_um = 0.0;
    float TopRightY_um = 0.0;
    float TopRightZ_um = 0.0;
    
    // Iterate all shapes and create a bounding box that encompasses them all
    for (size_t ShapeID = 0; ShapeID < Handle.Sim()->Collection.Size(); ShapeID++) {

        if (Handle.Sim()->Collection.IsBox(ShapeID)) { // (std::holds_alternative<Geometries::Box>(_Simulation->Collection.Geometries[ShapeID])) {
            const Geometries::Box& Box = Handle.Sim()->Collection.GetBox(ShapeID); // Geometries::Box Box = std::get<Geometries::Box>(_Simulation->Collection.Geometries[ShapeID]);

            BottomLeftX_um = std::min(BottomLeftX_um, Box.Center_um.x - Box.Dims_um.x);
            BottomLeftY_um = std::min(BottomLeftY_um, Box.Center_um.y - Box.Dims_um.y);
            BottomLeftZ_um = std::min(BottomLeftZ_um, Box.Center_um.z - Box.Dims_um.z);
            TopRightX_um = std::max(TopRightX_um, Box.Center_um.x + Box.Dims_um.x);
            TopRightY_um = std::max(TopRightY_um, Box.Center_um.y + Box.Dims_um.y);
            TopRightZ_um = std::max(TopRightZ_um, Box.Center_um.z + Box.Dims_um.z);


        } else if (Handle.Sim()->Collection.IsSphere(ShapeID)) { // (std::holds_alternative<Geometries::Sphere>(_Simulation->Collection.Geometries[ShapeID])) {
            const Geometries::Sphere& Sphere = Handle.Sim()->Collection.GetSphere(ShapeID); // Geometries::Sphere Sphere = std::get<Geometries::Sphere>(_Simulation->Collection.Geometries[ShapeID]);

            BottomLeftX_um = std::min(BottomLeftX_um, Sphere.Center_um.x - Sphere.Radius_um);
            BottomLeftY_um = std::min(BottomLeftY_um, Sphere.Center_um.y - Sphere.Radius_um);
            BottomLeftZ_um = std::min(BottomLeftZ_um, Sphere.Center_um.z - Sphere.Radius_um);
            TopRightX_um = std::max(TopRightX_um, Sphere.Center_um.x + Sphere.Radius_um);
            TopRightY_um = std::max(TopRightY_um, Sphere.Center_um.y + Sphere.Radius_um);
            TopRightZ_um = std::max(TopRightZ_um, Sphere.Center_um.z + Sphere.Radius_um);


        } else if (Handle.Sim()->Collection.IsCylinder(ShapeID)) { // (std::holds_alternative<Geometries::Cylinder>(_Simulation->Collection.Geometries[ShapeID])) {
            const Geometries::Cylinder& Cylinder = Handle.Sim()->Collection.GetCylinder(ShapeID); // Geometries::Cylinder Cylinder = std::get<Geometries::Cylinder>(_Simulation->Collection.Geometries[ShapeID]);

            BottomLeftX_um = std::min(BottomLeftX_um, Cylinder.End0Pos_um.x);
            BottomLeftY_um = std::min(BottomLeftY_um, Cylinder.End0Pos_um.y);
            BottomLeftZ_um = std::min(BottomLeftZ_um, Cylinder.End0Pos_um.z);
            TopRightX_um = std::max(TopRightX_um, Cylinder.End0Pos_um.x);
            TopRightY_um = std::max(TopRightY_um, Cylinder.End0Pos_um.y);
            TopRightZ_um = std::max(TopRightZ_um, Cylinder.End0Pos_um.z);

            BottomLeftX_um = std::min(BottomLeftX_um, Cylinder.End1Pos_um.x);
            BottomLeftY_um = std::min(BottomLeftY_um, Cylinder.End1Pos_um.y);
            BottomLeftZ_um = std::min(BottomLeftZ_um, Cylinder.End1Pos_um.z);
            TopRightX_um = std::max(TopRightX_um, Cylinder.End1Pos_um.x);
            TopRightY_um = std::max(TopRightY_um, Cylinder.End1Pos_um.y);
            TopRightZ_um = std::max(TopRightZ_um, Cylinder.End1Pos_um.z);

        }

    }

    // Now create bounding vectors
    Geometries::Vec3D BottomLeft_um = Geometries::Vec3D(BottomLeftX_um, BottomLeftY_um, BottomLeftZ_um);
    Geometries::Vec3D TopRight_um = Geometries::Vec3D(TopRightX_um, TopRightY_um, TopRightZ_um);


    // Return GeoCenter vector
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = 0;
    Util::SetVec3(ResponseJSON, BottomLeft_um, "BottomLeft");
    Util::SetVec3(ResponseJSON, TopRight_um, "TopRight");
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}



/**
 * Expects _JSONRequest:
 * {
 *   "SimulationID": <SimID>,
 *   "ElectrodeSpecs": [
 *     {
 *       "name": <electrode-name>,
 *       "tip_position": <3D-vector>,
 *       "end_position": <3D-vector>,
 *       "sites": [
 *         [<x-ratio>, <y-ratio>, <z-ratio>],
 *         (more site xyz ratios)
 *       ]
 *       "noise_level": <float>,
 *     },
 *     (more electrode specs)
 *   ]
 * }
 * Responds:
 * {
 *   "StatusCode": <status-code>,
 *   "ElectrodeIDs": [ <id>, (more IDs) ]
 * }
 */
std::string SimulationRPCInterface::AttachRecordingElectrodes(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/AttachRecordingElectrodes", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    std::vector<int> ElectrodeIDs;

    nlohmann::json::iterator ElectrodeSpecsIterator;
    if (!Handle.FindPar("ElectrodeSpecs", ElectrodeSpecsIterator, const_cast<nlohmann::json&>(Handle.ReqJSON()))) {
        Handle.ErrResponse();
    }
    auto ElectrodeList = ElectrodeSpecsIterator.value();
    if (!ElectrodeList.is_array()) {
        Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    }
    for (auto& ElectodeData : ElectrodeList) {

        // Collect electrode parameters and make electrode
        Tools::RecordingElectrode E(Handle.Sim());
        if (!Handle.GetParString("name", E.Name, ElectodeData)) {
            Handle.ErrResponse();
        }
        std::vector<float> TipPosition;
        if (!Handle.GetParVecFloat("tip_position", TipPosition, ElectodeData)) {
            Handle.ErrResponse();
        }
        std::vector<float> EndPosition;
        if (!Handle.GetParVecFloat("end_position", EndPosition, ElectodeData)) {
            Handle.ErrResponse();
        }
        if ((TipPosition.size()<3) || (EndPosition.size()<3)) {
            Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
        }
        E.TipPosition_um = TipPosition;
        E.EndPosition_um = EndPosition;
        if (!Handle.GetParFloat("noise_level", E.NoiseLevel, ElectodeData)) {
            Handle.ErrResponse();
        }
        nlohmann::json::iterator SitesIterator;
        if (!Handle.FindPar("sites", SitesIterator, ElectodeData)) {
            Handle.ErrResponse();
        }
        if (!SitesIterator.value().is_array()) {
            Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
        }
        for (auto& SiteData : SitesIterator.value()) {
            std::vector<float> SitePosition;
            if (!Handle.GetParVecFloat("", SitePosition, SiteData)) {
                Handle.ErrResponse();
            }
            if (SitePosition.size()<3) {
                Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
            }
            E.Sites.emplace_back(SitePosition);
        }

        E.ID = Handle.Sim()->RecordingElectrodes.size();
        Handle.Sim()->RecordingElectrodes.push_back(std::make_unique<Tools::RecordingElectrode>(E));

        ElectrodeIDs.emplace_back(E.ID);
    }

    // Return Result ID
    nlohmann::json ResponseJSON;
    ResponseJSON["StatusCode"] = 0; // ok
    ResponseJSON["ElectrodeIDs"] = ElectrodeIDs;
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

/**
 * Expects _JSONRequest:
 * {
 *   "SimulationID": <SimID>,
 *   "name": <Ca-imaging-name>,
 *   "fluorescing_neurons": [ <neuron-id>... ], -- Empty means all.
 *   "calcium_indicator": <indicator-type>,
 *   "indicator_rise_ms": <float>,
 *   "indicator_decay_ms": <float>,
 *   "indicator_interval_ms": <float>, -- Determines max trackable spike rate.
 *   "voxelspace_side_px": <num-pixels>,
 *   "imaged_subvolume": {
 *     "center": <3D-vector>,
 *     "half": <3D-vector>,
 *     "dx": <3D-vector>,
 *     "dy": <3D-vector>,
 *     "dz": <3D-vector>, -- Positive dz indicates most visible top surface.
 *   },
 *   "generate_during_sim": <bool>
 * }
 * Note: Possibly add "microscope_lensfront_position_um": <3D-vector>, "microscope_rear_position_um": <3D-vector>,
 * Responds:
 * {
 *   "StatusCode": <status-code>,
 * }
 */
std::string SimulationRPCInterface::CalciumImagingAttach(std::string _JSONRequest) {
    return "";
    // API::HandlerData Handle(_JSONRequest, Logger_, "CalciumImagingAttach",  &Simulations_);
    // if (Handle.HasError()) {
    //     return Handle.ErrResponse();
    // }

    // Tools::CalciumImaging C(Handle.Sim());
    // if (!Handle.GetParString("name", C.Name)) {
    //     Handle.ErrResponse();
    // }
    // if (!Handle.GetParVecInt("fluorescing_neurons", C.FluorescingNeurons)) {
    //     Handle.ErrResponse();
    // }
    // if (!Handle.GetParString("calcium_indicator", C.CalciumIndicator)) {
    //     Handle.ErrResponse();
    // }
    // if (!Handle.GetParFloat("indicator_rise_ms", C.IndicatorRise_ms)) {
    //     Handle.ErrResponse();
    // }
    // if (!Handle.GetParFloat("indicator_decay_ms", C.IndicatorDecay_ms)) {
    //     Handle.ErrResponse();
    // }
    // if (!Handle.GetParFloat("indicator_interval_ms", C.IndicatorInterval_ms)) {
    //     Handle.ErrResponse();
    // }
    // C.ImagingInterval_ms = C.IndicatorInterval_ms+10.0; // *** TODO: Could make this independently settable!
    // if (!Handle.GetParInt("voxelspace_side_px", C.VoxelSpaceSide_px)) {
    //     Handle.ErrResponse();
    // }
    // if (!Handle.GetParBool("generate_during_sim", C.GenerateDuringSim)) {
    //     Handle.ErrResponse();
    // }
    // nlohmann::json::iterator SubVolumeIterator;
    // if (!Handle.FindPar("imaged_subvolume", SubVolumeIterator)) {
    //     Handle.ErrResponse();
    // }
    // auto SubVolume = SubVolumeIterator.value();
    // if (!SubVolume.is_object()) {
    //     Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    // }
    // std::vector<float> Center;
    // if (!Handle.GetParVecFloat("center", Center, SubVolume)) {
    //     Handle.ErrResponse();
    // }
    // std::vector<float> Half;
    // if (!Handle.GetParVecFloat("half", Half, SubVolume)) {
    //     Handle.ErrResponse();
    // }
    // std::vector<float> Dx;
    // if (!Handle.GetParVecFloat("dx", Dx, SubVolume)) {
    //     Handle.ErrResponse();
    // }
    // std::vector<float> Dy;
    // if (!Handle.GetParVecFloat("dy", Dy, SubVolume)) {
    //     Handle.ErrResponse();
    // }
    // std::vector<float> Dz;
    // if (!Handle.GetParVecFloat("dz", Dz, SubVolume)) {
    //     Handle.ErrResponse();
    // }
    // if ((Center.size()<3) || (Half.size()<3) || (Dx.size()<3) || (Dy.size()<3) || (Dz.size()<3)) {
    //     Handle.ErrResponse(API::BGStatusCode::BGStatusInvalidParametersPassed);
    // }
    // C.Center_um = Center;
    // C.Half = Half;
    // C.Dx = Dx;
    // C.Dy = Dy;
    // C.Dz = Dz;

    // C.ID = 0;
    // Handle.Sim()->CaImaging = std::make_unique<Tools::CalciumImaging>(C);
    // //Handle.Sim()->CaImaging->Init(); // automatically called by the explicit copy constructor

    // return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::CalciumImagingShowVoxels(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "CalciumImagingShowVoxels", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Return JSON
    nlohmann::json ResponseJSON = Handle.Sim()->GetCaImagingVoxelsJSON();
    ResponseJSON["StatusCode"] = 0; // ok
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

std::string SimulationRPCInterface::CalciumImagingRecordAposteriori(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "CalciumImagingRecordAposteriori", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    Handle.Sim()->CalciumImagingRecordAposteriori();

    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::SetRecordInstruments(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/SetRecordInstruments", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    float MaxRecordTime = -1.0;
    if (!Handle.GetParFloat("MaxRecordTime_ms", MaxRecordTime)) {
        return Handle.ErrResponse();
    }
    Handle.Sim()->SetRecordInstruments(MaxRecordTime);

    // Return Result ID
    return Handle.ErrResponse(); // ok
}

std::string SimulationRPCInterface::GetInstrumentRecordings(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetInstrumentRecordings", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Return JSON
    nlohmann::json ResponseJSON = Handle.Sim()->GetInstrumentsRecordingJSON();
    ResponseJSON["StatusCode"] = 0; // ok
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

std::string SimulationRPCInterface::GetSomaPositions(std::string _JSONRequest) {
 
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetSomaPositions", &Simulations_);
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Return JSON
    nlohmann::json ResponseJSON = Handle.Sim()->GetSomaPositionsJSON();
    ResponseJSON["StatusCode"] = 0; // ok
    return Handle.ResponseAndStoreRequest(ResponseJSON);
}

// The function that handles the request.
void SimulationRPCInterface::GetConnectomeTask(API::ManagerTaskData & TaskData) {

    TaskData.Finish(TaskData.InputSim->GetConnectomeJSON(), API::ManagerTaskStatus::Success); // Signal task done
}

// The threadable function that calls the task handler above.
void GetConnectomeTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->GetConnectomeTask(*TaskData); // Run the rest back in the Manager for full context.
}

// The API request handling function that needs to return quickly.
std::string SimulationRPCInterface::GetConnectome(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetConnectome", &Simulations_, false, false); // false, false if applied to Simulation object
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> GetConnectomeTaskData = std::make_unique<API::ManagerTaskData>(API::GetConnectomeTask);

    GetConnectomeTaskData->InputSim = Handle.Sim();

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(GetConnectomeTaskData, GetConnectomeTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch GetConnectome Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    return Handle.ResponseWithID("TaskID", TaskID);
}

// The function that handles the request.
void SimulationRPCInterface::GetAbstractConnectomeTask(API::ManagerTaskData & TaskData) {

    TaskData.Finish(TaskData.InputSim->GetAbstractConnectomeJSON(TaskData.InputFlags[0], TaskData.InputFlags[1]), API::ManagerTaskStatus::Success); // Signal task done
}

// The threadable function that calls the task handler above.
void GetAbstractConnectomeTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->GetAbstractConnectomeTask(*TaskData); // Run the rest back in the Manager for full context.
}

// The API request handling function that needs to return quickly.
std::string SimulationRPCInterface::GetAbstractConnectome(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/GetAbstractConnectome", &Simulations_, false, false); // false, false if applied to Simulation object
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> GetAbstractConnectomeTaskData = std::make_unique<API::ManagerTaskData>(API::GetAbstractConnectomeTask);

    // --> Put necessary data into task data input variables, e.g.
    //     SomethingTaskData->InputInt = Handle.Sim()->ID;
    //     SomethingTaskData->InputData = _JSONRequest;
    //     LoadFileIntoString("Somepath", SomethingTaskData->InputData));
    bool Sparse, NonZero;
    if ((!Handle.GetParBool("Sparse", Sparse)) ||
        (!Handle.GetParBool("NonZero", NonZero))) {
        return Handle.ErrResponse();
    }
    GetAbstractConnectomeTaskData->InputFlags[0] = Sparse;
    GetAbstractConnectomeTaskData->InputFlags[1] = NonZero;
    GetAbstractConnectomeTaskData->InputSim = Handle.Sim();

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(GetAbstractConnectomeTaskData, GetAbstractConnectomeTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch GetAbstractConnectome Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    return Handle.ResponseWithID("TaskID", TaskID);
}

// bool SimulationRPCInterface::IsSimulationBusy(Simulation* _Sim) {
//     return _Sim->IsProcessing || _Sim->WorkRequested;
// }

ConcurrentUniquePtrRegistry<Simulation>* SimulationRPCInterface::GetSimulationVectorPtr() {
    return &Simulations_;
}


}; // Close Namespace Simulator
}; // Close Namespace NES
}; // Close Namespace BG

// ==== TEMPLATE for managed tasks:

/*

// The function that handles the request.
void SimulationRPCInterface::SomethingTask(API::ManagerTaskData & TaskData) {

    // --> This is where you put the actual code that handles the request

    // --> Use "Input" variables in TaskData if you need data.

    // --> Build output data in a local nlohmann::json and publish it with the
    //     final status in one step: TaskData.Finish(std::move(Output), Success).

    // --> If there are outcomes that can be an error, incomplete, or undoable
    //     then use TaskData.SetStatus(API::ManagerTaskStatus::GeneralFailure);
    //     and return.
    Logger_->Log("Indicate something in the Log as needed", 3);

    TaskData.SetStatus(API::ManagerTaskStatus::Success); // Signal task done
}

// The threadable function that calls the task handler above.
void SomethingTaskThread(SimulationRPCInterface* _Manager, API::ManagerTaskData* TaskData) {
    if (!TaskData) return;
    _Manager->SomethingTask(*TaskData); // Run the rest back in the Manager for full context.
}

// The API request handling function that needs to return quickly.
std::string SimulationRPCInterface::Something(std::string _JSONRequest) {
    API::HandlerData Handle(_JSONRequest, Logger_, "Simulation/Something", &Simulations_, false, false); // false, false if applied to Simulation object
    if (Handle.HasError()) {
        return Handle.ErrResponse();
    }

    // Prepare data structure for task
    std::unique_ptr<API::ManagerTaskData> SomethingTaskData = std::make_unique<API::ManagerTaskData>(API::SomethingTask);

    // --> Put necessary data into task data input variables, e.g.
    //     SomethingTaskData->InputInt = Handle.Sim()->ID;
    //     SomethingTaskData->InputData = _JSONRequest;
    //     LoadFileIntoString("Somepath", SomethingTaskData->InputData));

    // Add task with fresh task status and get task ID to be returned to requestor
    int TaskID = AddManagerTask(SomethingTaskData, SomethingTaskThread);
    if (TaskID<0) {
        Logger_->Log("Unable to launch Something Task", 8);
        return Handle.ErrResponse(API::BGStatusCode::BGStatusGeneralFailure);
    }

    // Return Result ID
    // --> Nullify ThisSimulation in HandlerData if the Simulation object may become invalid by handling the request:
    //     Handle.ResetThisSimulation(); // Just in case Simulation object invalidation is super fast
    return Handle.ResponseWithID("TaskID", TaskID);
}

*/
