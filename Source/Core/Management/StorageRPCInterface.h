//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Routes that list stored items and read or change their
                 metadata (Docs/Metadata.md):
                   Storage/List, Storage/GetMetadata, Storage/SetMetadata,
                   Storage/SetDoNotDelete, Storage/GetNeuroglancerURL
    Additional Notes: Registered with the generic NES request dispatcher, so
                      the API's /NES endpoint reaches them without API changes.
*/

#pragma once

#include <string>

#include <BG/Common/Logger/Logger.h>
#include <RPC/RPCManager.h>
#include <Simulator/Structs/Simulation.h>
#include <Util/SafeContainers.h>

namespace BG {
namespace NES {
namespace Simulator {
class NetmorphRPCInterface;
}
namespace Management {

class StorageRPCInterface {
public:
    StorageRPCInterface(BG::Common::Logger::LoggingSystem* _Logger,
                        ConcurrentUniquePtrRegistry<Simulator::Simulation>* _Simulations,
                        Simulator::NetmorphRPCInterface* _Netmorph,
                        API::RPCManager* _RPCManager);

    std::string List(std::string _JSONRequest);
    std::string GetMetadata(std::string _JSONRequest);
    std::string SetMetadata(std::string _JSONRequest);
    std::string SetDoNotDelete(std::string _JSONRequest);
    std::string GetNeuroglancerURL(std::string _JSONRequest);
    std::string SaveRecording(std::string _JSONRequest);
    std::string GetRecordingFile(std::string _JSONRequest);
    std::string SaveAnalysis(std::string _JSONRequest);
    std::string GetAnalysisFile(std::string _JSONRequest);

private:
    BG::Common::Logger::LoggingSystem* Logger_;
    ConcurrentUniquePtrRegistry<Simulator::Simulation>* Simulations_;
    Simulator::NetmorphRPCInterface* Netmorph_; // to tell whether a Netmorph output is still being written
};

}; // namespace Management
}; // namespace NES
}; // namespace BG
