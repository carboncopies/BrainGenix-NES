//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: This file provides bgStatusCode.
    Additional Notes: None
    Date Created: 2024-02-06
*/

#pragma once

// Standard Libraries (BG convention: use <> instead of "")
#include <string>
#include <memory>
#include <map>
#include <mutex>
#include <atomic>
#include <chrono>
#include <thread>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <nlohmann/json.hpp>


// Internal Libraries (BG convention: use <> instead of "")
#include <Simulator/Structs/Simulation.h>

namespace BG {
namespace NES {
namespace API {


enum ManagerTaskStatus {
    Success = 0, // Completed successfully.
    Active = 1,  // Freshly created and/or actively operating.
    TimeOut = 2, // Failed due to time-out.
    GeneralFailure = 3,
    NUMManagerTaskStatus
};

/**
 * Let's enumerate the kinds of tasks that can be launched as
 * managed tasks. This way we keep track of them throughout the
 * codebase.
 */
enum ManagedTasks {
    DeleteResidentByIDTask = 0,
    GetResourceStatusTask = 1,
    SimLoadingTask = 2,
    SimulationSaveModelTask = 3,
    SimulationLoadModelTask = 4,
    GetConnectomeTask = 5,
    GetAbstractConnectomeTask = 6,
    SimulationGetRecordingTask = 7,
    NUMManagedTasks
};


/**
 * This is useful for various requests that may take longer to complete than the
 * NES request timeout (def: 5 seconds) when the server is under significant load.
 * See for example how this is used for SimulationLoad or GetResourceStatus.
 * 
 * Process:
 * 1. Prepare the data that the Task will need.
 * 2. Launch the specific Task function within a std::thread, giving it a pointer to this struct.
 * 3. Call AddManagerTask with this struct.
 * 4. Use the Task ID to refer to the status and results of the Task, as stored in this struct.
 */
struct ManagerTaskData {
    // Must be set before launching Task:
    // Simulator::Manager& Man;
    ManagedTasks TaskType;

    std::string InputData; // optional, string for input data (JSON or whatever)
    int InputInt; // optional, useful for something like Simulation ID
    Simulator::Simulation* InputSim = nullptr; // optional, quick pointer to Simulation object
    std::map<int, bool> InputFlags; // optional, map of options
    std::string RequestUsername; // optional, API user who made the request (e.g. owner of a loaded Simulation)
    nlohmann::json InputJSON; // optional, e.g. metadata fields of the request (Docs/Metadata.md)

    // Set by AddManagerTask when InputSim is given: keeps InputSim alive until the task ends.
    std::shared_ptr<Simulator::Simulation> InputSimRef;

    // Must be set before calling AddManagerTask:
    std::unique_ptr<std::thread> Task;

    // Is set within AddManagerTask:
    int ID = -1; 

    // Results set by the Task thread. The task thread and ManTaskStatus
    // requests run concurrently, so Status and OutputData are only accessed
    // through the methods below, which hold Mtx_.
    int ReplaceSimulationID = -1;

    ManagerTaskData(ManagedTasks _task): TaskType(_task) {}

    /** Sets the status (task thread). */
    void SetStatus(ManagerTaskStatus _status) {
        std::lock_guard<std::mutex> Lock(Mtx_);
        Status_ = _status;
        if (_status != ManagerTaskStatus::Active) FinishedAt_ = std::chrono::steady_clock::now();
    }

    /** Publishes the task's output and final status in one step (task thread).
     *  Build the output in a local object first; it is moved in, not copied. */
    void Finish(nlohmann::json&& _Output, ManagerTaskStatus _status) {
        std::lock_guard<std::mutex> Lock(Mtx_);
        OutputData_ = std::move(_Output);
        Status_ = _status;
        FinishedAt_ = std::chrono::steady_clock::now();
    }

    ManagerTaskStatus GetStatus() {
        std::lock_guard<std::mutex> Lock(Mtx_);
        return Status_;
    }

    /** The ManTaskStatus response: the output data plus StatusCode and TaskStatus.
     *  Records the first delivery of a final status, for expiry. */
    std::string StatusResponse(int _StatusCode) {
        std::lock_guard<std::mutex> Lock(Mtx_);
        OutputData_["StatusCode"] = _StatusCode;
        OutputData_["TaskStatus"] = int(Status_);
        if (Status_ != ManagerTaskStatus::Active && !Delivered_) {
            Delivered_ = true;
            DeliveredAt_ = std::chrono::steady_clock::now();
        }
        return OutputData_.dump();
    }

    /** Whether this finished task may be dropped: its result was delivered at
     *  least _AfterDelivery ago, or it finished _Unclaimed ago and nobody asked. */
    bool Expired(std::chrono::steady_clock::time_point _Now, std::chrono::seconds _AfterDelivery, std::chrono::seconds _Unclaimed) {
        if (!ThreadDone) return false;
        std::lock_guard<std::mutex> Lock(Mtx_);
        if (Status_ == ManagerTaskStatus::Active) return false;
        if (Delivered_) return _Now - DeliveredAt_ >= _AfterDelivery;
        return _Now - FinishedAt_ >= _Unclaimed;
    }

    bool HasReplacementSimID() { return ReplaceSimulationID >= 0; }

    std::atomic<bool> ThreadDone{false}; // Set as the very last step of the task thread.

private:
    std::mutex Mtx_;
    ManagerTaskStatus Status_ = ManagerTaskStatus::Active;
    nlohmann::json OutputData_ = nlohmann::json::object();
    std::chrono::steady_clock::time_point FinishedAt_{};
    bool Delivered_ = false;
    std::chrono::steady_clock::time_point DeliveredAt_{};
};



}; // Close Namespace API
}; // Close Namespace NES
}; // Close Namespace BG
