//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: This file provides the main simulation manager code.
    Additional Notes: None
    Date Created: 2024-02-13
*/

#pragma once

// Standard Libraries (BG convention: use <> instead of "")
#include <vector>
#include <memory>
#include <iostream>
#include <atomic>
#include <thread>
#include <mutex>
#include <chrono>
#include <map>
#include <string>
#include <assert.h>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <nlohmann/json.hpp>

// Internal Libraries (BG convention: use <> instead of "")
#include <Util/SafeContainers.h>
#include <Simulator/Structs/Simulation.h>

#include <RPC/RPCManager.h>
#include <RPC/RPCHandlerHelper.h>

#include <Simulator/EngineController.h>
#include <BG/Common/Logger/Logger.h>


namespace BG {
namespace NES {
namespace Simulator {


/**
 * @brief This class provides the infrastructure to run simulations.
 */
class NetmorphRPCInterface {

private:

    ConcurrentUniquePtrRegistry<Simulation>* Simulations_; /**Vector containing simulation instances. Index in this vector is the simulation's ID (Also stored in the simulation struct for reference.)*/

    BG::Common::Logger::LoggingSystem* Logger_ = nullptr; /**Pointer to the instance of the logging system*/

    /**
     * Output IDs of Netmorph runs started by this NES process, mapped to their
     * Simulation, so the output routes can say whether a run is still writing
     * to an output directory. Entries for finished runs are pruned on lookup.
     */
    std::mutex ActiveOutputsMtx_;
    std::map<std::string, std::weak_ptr<Simulation>> ActiveOutputs_;

    void TrackActiveOutput(const std::string& _OutputID, const std::shared_ptr<Simulation>& _Sim);


public:

    /** True while a Netmorph run started by this NES process is still writing to output _OutputID. */
    bool OutputInProgress(const std::string& _OutputID);

    /**
     * @brief Construct a new Manager object
     * Give this a pointer to an initialized configuration object.
     * 
     * @param _Logger Pointer to the logging interface
     * @param _Config 
     * @param _RPCManager
     * @param _Renderer Instance of the rendering system.
     */
    NetmorphRPCInterface(BG::Common::Logger::LoggingSystem* _Logger, ConcurrentUniquePtrRegistry<Simulation>* _Simulations, API::RPCManager* _RPCManager);

    /**
     * @brief Destroy the NetmorphRPCInterface object
     * 
     */
    ~NetmorphRPCInterface();

    /**
     * @brief Various routes for API
     * Note that since this file is getting too long, several RPC handlers are being set up - each taking over part of this.
     * See the relevant file in RPCInterface.(cpp/h) in various directories. 
     * 
     * @param _JSONRequest 
     * @return std::string 
     */
    std::string NetmorphSetModelfile(std::string _JSONRequest);
    std::string NetmorphStartSimulation(std::string _JSONRequest);
    std::string NetmorphGetStatus(std::string _JSONRequest);
    std::string NetmorphGetFile(std::string _JSONRequest);

    /**
     * @brief Routes that reach stored Netmorph output by its output ID (the
     * UUID directory name under the caller's NetmorphOutput directory), so they
     * work for finished runs, deleted simulations and after an NES restart.
     * They need no SimulationID and only read files.
     */
    std::string NetmorphListOutputs(std::string _JSONRequest);
    std::string NetmorphListOutputFiles(std::string _JSONRequest);
    std::string NetmorphGetOutputFile(std::string _JSONRequest);


};

}; // Close Namespace Simulator
}; // Close Namespace NES
}; // Close Namespace BG
