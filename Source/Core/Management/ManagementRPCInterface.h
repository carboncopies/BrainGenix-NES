//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Read-only management routes used by the BrainGenix Manager UI.
    Additional Notes: Both routes are registered with the generic NES request
                      dispatcher, so they're reachable through the API's /NES
                      endpoint without API changes:
                        [{"ReqID": 1, "Manage/ServerInfo": {}}]
                        [{"ReqID": 1, "Manage/ListExperiments": {"Owner": "alice"}}]
*/

#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <string>

#include <BG/Common/Logger/Logger.h>
#include <Config/Config.h>
#include <RPC/RPCManager.h>
#include <Simulator/Structs/Simulation.h>
#include <Util/SafeContainers.h>

namespace BG {
namespace NES {
namespace Simulator {
class NetmorphRPCInterface;
}
namespace Management {

class ManagementRPCInterface {
public:
    ManagementRPCInterface(BG::Common::Logger::LoggingSystem* _Logger,
                           Config::Config* _Config,
                           ConcurrentUniquePtrRegistry<Simulator::Simulation>* _Simulations,
                           Simulator::NetmorphRPCInterface* _Netmorph,
                           API::RPCManager* _RPCManager);

    /** Who runs this NES process, where, since when, and what it is holding in memory. */
    std::string ServerInfo(std::string _JSONRequest);

    /** Stored outputs under the shared output root, one entry per experiment item. */
    std::string ListExperiments(std::string _JSONRequest);

private:
    BG::Common::Logger::LoggingSystem* Logger_;
    Config::Config* Config_;
    ConcurrentUniquePtrRegistry<Simulator::Simulation>* Simulations_;
    Simulator::NetmorphRPCInterface* Netmorph_; // to tell whether a Netmorph output is still being written
    std::chrono::system_clock::time_point StartedAt_;
};

}; // namespace Management
}; // namespace NES
}; // namespace BG
