#include <Main.h>
#include <Util/StoragePaths.h>
#include <Util/Blender.h>


/**
 * @brief The main entry point for the BrainGenix-NES Neuron Emulation System.
 * 
 * This function initializes the system components, including configuration, logging, API server,
 * rendering pool, and simulator. It also prints the BrainGenix logo to the console and runs
 * the main loop to keep the servers running.
 * 
 * @param NumArguments The number of command-line arguments.
 * @param ArgumentValues An array containing the command-line arguments.
 * @return int The exit code of the program.
 */
int main(int NumArguments, char** ArgumentValues) {

    // Startup With Config Manager, Will Read Args And Config File, Then Parse Into Config Struct
    BG::NES::Config::Manager ConfigManager(NumArguments, ArgumentValues);
    BG::NES::Config::Config& SystemConfiguration = ConfigManager.GetConfig();
    BG::NES::Util::Storage::SetOutputBasePath(SystemConfiguration.OutputBasePath);
    BG::NES::Util::Blender::SetConfigFile(SystemConfiguration.ConfigFileUsed);

    // Setup Logging System
    BG::Common::Logger::LoggingSystem Logger;
    Logger.SetKeepVectorLogs(false);
    Logger.Log("NES output base path: " + BG::NES::Util::Storage::GetOutputBasePath(), 5);
    {
        std::string Why;
        std::string BlenderPath = BG::NES::Util::Blender::Find(Why);
        Logger.Log(BlenderPath.empty() ? "Netmorph .blend output: unavailable, " + Why
                                       : "Netmorph .blend output uses Blender at " + BlenderPath, 5);
    }

    // Setup API Server
    BG::NES::API::RPCManager APIManager(&SystemConfiguration, &Logger);

    // Setup RenderPools
    BG::NES::Simulator::VSDA::RenderPool RenderPool(&SystemConfiguration, &Logger, false, 5);
    BG::NES::Simulator::VisualizerPool VisualizerPool(&Logger, false, 1);

    // Setup Simulator (Adding the routes here)
    BG::NES::Simulator::SimulationRPCInterface SimulationRPCInterface(&Logger, &SystemConfiguration, &RenderPool, &VisualizerPool, &APIManager);
    BG::NES::Simulator::GeometryRPCInterface   GeometryRPCInterface(&Logger, SimulationRPCInterface.GetSimulationVectorPtr(), &APIManager);
    BG::NES::Simulator::ModelRPCInterface      ModelRPCInterface(&Logger, SimulationRPCInterface.GetSimulationVectorPtr(), &APIManager);
    BG::NES::Simulator::VisualizerRPCInterface VisualizerRPCInterface(&Logger, SimulationRPCInterface.GetSimulationVectorPtr(), &APIManager);
    BG::NES::Simulator::VSDA::VSDARPCInterface VSDARPCInterface(&Logger, &APIManager, SimulationRPCInterface.GetSimulationVectorPtr());
    BG::NES::Simulator::NetmorphRPCInterface   NetmorphRPCInterface(&Logger, SimulationRPCInterface.GetSimulationVectorPtr(), &APIManager);
    BG::NES::Management::ManagementRPCInterface ManagementRPCInterface(&Logger, &SystemConfiguration, SimulationRPCInterface.GetSimulationVectorPtr(), &NetmorphRPCInterface, &APIManager);
    BG::NES::Management::StorageRPCInterface StorageRPCInterface(&Logger, SimulationRPCInterface.GetSimulationVectorPtr(), &NetmorphRPCInterface, &APIManager);

    // All routes are registered: start serving requests.
    APIManager.Start();

    // Print ASCII BrainGenix Logo To Console
    BG::NES::Util::LogLogo(&Logger);


    // Check if we have profiling enabled, if so do that then quit
    if (SystemConfiguration.ProfilingStatus_ != BG::NES::Config::PROFILE_NONE) {
        BG::NES::Profiling::Manager(&Logger, &SystemConfiguration, &SimulationRPCInterface, &RenderPool, &VisualizerPool, &APIManager);
        return 0;
    }

    // Block forever while servers are running
    while (true) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    return 0;
}
