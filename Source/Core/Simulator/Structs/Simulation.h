//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: This file provides the simulation struct.
    Additional Notes: None
    Date Created: 2023-06-26
*/

#pragma once

// Standard Libraries (BG convention: use <> instead of "")
#include <atomic>
#include <cassert>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <tuple>
#include <thread>
#include <unordered_map>
#include <vector>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <nlohmann/json.hpp>

// Internal Libraries (BG convention: use <> instead of "")
#include <Simulator/BallAndStick/BSAlignedBrainRegion.h>
//#include <Simulator/BallAndStick/BSAlignedNC.h>
#include <Simulator/BrainRegion/BrainRegion.h>
#include <Simulator/Geometries/Geometry.h>
#include <Simulator/Geometries/GeometryCollection.h>
#include <Simulator/Geometries/VecTools.h>
#include <Simulator/Structs/BS.h>
#include <Simulator/Structs/LIFC.h>
#include <Simulator/Structs/ModelFile.h>
#include <Simulator/Structs/NeuralCircuit.h>
#include <Simulator/Structs/Neuron.h>
#include <Simulator/Structs/PatchClampADC.h>
#include <Simulator/Structs/PatchClampDAC.h>
#include <Simulator/Structs/Receptor.h>
#include <Simulator/Structs/Staple.h>
#include <Simulator/Distributions/Generic.h>
#include <BG/Common/Logger/Logger.h>

#include <Visualizer/VisualizerParameters.h>
#include <Netmorph/NetmorphParameters.h>

#include <VSDA/EM/VoxelSubsystem/Structs/VSDAData.h>
#include <VSDA/Ca/VoxelSubsystem/Structs/CaData.h>

//! The value of tMax_ms at which recording will be done forever.
#define _RECORD_FOREVER_TMAX_MS -1.0

namespace BG {
namespace NES {
namespace Simulator {

// For forward declarations
namespace Tools {
    struct RecordingElectrode;
    struct CalciumImaging;
}

enum SimulationActions { SIMULATION_NONE, SIMULATION_RESET, SIMULATION_RUNFOR, SIMULATION_VSDA, SIMULATION_CALCIUM, SIMULATION_VISUALIZATION};

enum SimulationNeuronClass: int {
    UNDETERMINED = -1,
    BSNEURONS = 0,
    SCNEURONS = 1,
    LIFCNEURONS = 2
};

// Globally essential prior information that determines how to save or load.
struct SaveLoadPrior {
    SimulationNeuronClass SimNeuronClass = UNDETERMINED;

    std::string str() const;
};

struct StoredRequest {
    std::string Route;
    std::string RequestJSON;

    StoredRequest(const std::string & _Route, const std::string & _RequestJSON): Route(_Route), RequestJSON(_RequestJSON) {}
    std::string Str() const { return "{ \"" + Route + "\": " + RequestJSON + " }"; }
};

/**
 * @brief Name of the simulation
 *
 */
struct Simulation {
protected:
    std::vector<StoredRequest> StoredRequests;
    int StoredReqID = 0; // Used to create request IDs for stored NESRequests.

    std::atomic<int> RunningManagedTasksCounter{0}; // Tracks running managed tasks, but not Netmorph thread or the thread in SimulationThreads_.

public:
    BG::Common::Logger::LoggingSystem* Logger_ = nullptr;

    std::string Name; /**Name of the simulation*/
    static constexpr const char* UnnamedLoadedSimulation = "Loaded Simulation"; /**Name of one loaded from a save that doesn't tell its name; not written in Links()*/
    int ID;           /**ID of the simulation*/
    std::string OwnerUsername = "anonymous"; /**API username that owns this simulation's filesystem outputs*/

    // Links between stored items (Docs/Metadata.md). UUID is the permanent
    // SimulationUUID (SimulationIDs restart at 0 with every NES restart).
    // Guarded by MetadataMtx, as the Netmorph thread sets some of them.
    std::string UUID;
    std::mutex MetadataMtx;
    nlohmann::json LoadedFrom;     // {"kind": "SavedSimulation" or "Model", "id": ...}, or null
    std::string NetmorphOutputID;  // the Netmorph output last grown into this simulation
    nlohmann::json CellTypes;      // cell_types passed on to models saved from this simulation, or null
    nlohmann::json Links();       // links section for items this simulation produces
    std::atomic<bool> KeepResident{true}; // Can be used to delete this specific simulation (see DeleteResidentByID)
    std::atomic<bool> Deleting{false};    // Set (under RequestMtx) when deleting this Simulation starts, to refuse new requests on it

    // Held by API::HandlerData for the whole of each request handler on this
    // Simulation, so handlers on the same Simulation run one at a time (they
    // modify its members without other locking). Recursive in case a handler
    // ends up handling a nested request on the same Simulation.
    std::recursive_mutex RequestMtx;

    int RandomSeed = 0; /** Master random seed for this simulation. */
    std::unique_ptr<Distributions::Generic> MasterRandom_;

    SimulationNeuronClass SimNeuronClass = UNDETERMINED;

    float T_ms = 0.0;
    float Dt_ms = 1.0;
    std::vector<float> TRecorded_ms{};

    bool STDP = false; // STDP simulation included when true
    enum STDPModeEnum: int {
        STDP_LEGACY = 0,  // update at postsynaptic spikes only, with the presynaptic spike time (NES before 2026-12)
        STDP_NEAREST = 1, // both spike orders, presynaptic arrival time, independent of neuron order
    };
    int STDPMode = STDP_NEAREST;
    bool STDPNearestCaughtUp = false; // Nearest STDP has seen all spikes up to T_ms
    bool use_abstracted_LIF_receptors = true; // Abstracted functional receptors with LIFCNeuron
    bool triangulate_precise_spiketimes = false; // Use this with larger Dt_ms for better spike time precision

    bool ShowFunctionalParameters = false; // Mostly for testing, turn on if needed

    std::atomic<bool> IsProcessing = false;  /**Indicator if the simulation is currently being modified or not*/
    std::atomic<bool> WorkRequested = false; /**Indicator if work is requested to be done on this simulation by a worker thread*/
    std::atomic<bool> IsRendering = false;   /**Indicates if this simulation is being acted upon by a renderer or not*/
    float RunTimes_ms; /**Number of ms to be simulated next time runfor is called - if not, set to -1*/
    SimulationActions CurrentTask; /**Current task to be processed on this simulation, could be run for, or reset, etc. See above enum for more info.*/

    std::vector<float> TInstruments_ms{};
    std::vector<std::unique_ptr<Tools::RecordingElectrode>> RecordingElectrodes;
    //std::unique_ptr<Tools::CalciumImaging> CaImaging; --- Replaced by Calcium below.

    float InstrumentsStartRecordTime_ms = 0.0;
    float InstrumentsMaxRecordTime_ms = 0.0;

    float StartRecordTime_ms = 0.0;
    float MaxRecordTime_ms = 0.0;

    //std::unordered_map<std::string, std::shared_ptr<BrainRegions::BrainRegion>> Regions;
    std::vector<std::unique_ptr<BrainRegions::BrainRegion>> Regions;
    //std::unordered_map<std::string, std::shared_ptr<CoreStructs::NeuralCircuit>> NeuralCircuits;
    std::vector<std::unique_ptr<CoreStructs::NeuralCircuit>> NeuralCircuits;

    Geometries::GeometryCollection Collection; /**Instance of GeometryCollection struct containing all geometries in this simulation*/

    std::vector<Compartments::BS> BSCompartments;
    std::vector<Compartments::LIFC> LIFCCompartments;
    std::map<int, int> NeuronByCompartment; // Fast look-up map built while creating neurons.

    // Saved in model files of version 1 (see Docs/SaveModel.md). Index =
    // neuron ID or compartment ID; shorter vectors mean "not known".
    std::vector<NeuronOrigin> NeuronOrigins;
    std::vector<int> CompartmentParentIDs; // -1: none (soma) or not known
    void SetNeuronOrigin(int _NeuronID, const NeuronOrigin& _Origin);
    void SetCompartmentParent(int _CompartmentID, int _ParentID);
    bool SaveModel(const std::string& Name, uint32_t FormatVersion); // FormatVersion 0 writes the old format

    std::vector<std::shared_ptr<CoreStructs::Neuron>> Neurons; /** List of neurons, index is their id. Notice that this takes a Neuron base class object (not BSNeuron and other derivatives). */

    std::vector<Connections::Staple> Staples; /**List of staple connections, index is their id (also stored in struct)*/
    // The following must contain smart pointers, because content will be
    // moved as the vector is expanded and remapped, and InputReceptorAdded delivers
    // a static pointer:
    std::vector<std::unique_ptr<Connections::Receptor>> Receptors; /**List of receptor connections, index is their id (and it's also stored in the struct itself)*/
    std::vector<std::unique_ptr<Connections::LIFCReceptor>> LIFCReceptors; /**List of receptor connections, index is their id (and it's also stored in the struct itself)*/
    std::vector<std::unique_ptr<CoreStructs::ReceptorData>> ReceptorDataVec; // Used for functional data access
    std::vector<std::unique_ptr<CoreStructs::LIFCReceptorData>> LIFCReceptorDataVec;

    std::vector<Tools::PatchClampDAC> PatchClampDACs; /**List of patchclamp dacs, id is index*/
    std::vector<Tools::PatchClampADC> PatchClampADCs; /**List of patchclamp adcs, id is index*/

    std::unique_ptr<VSDAData> VSDAData_ = std::make_unique<VSDAData>(); /**Instance of the simulator VSDA data - stores the state for the renderer to use*/
    std::unique_ptr<VSDA::Calcium::CalciumImagingData> CaData_ = std::make_unique<VSDA::Calcium::CalciumImagingData>(); /**Instance of CA Data - stores state info about calcium imaging*/

    std::unique_ptr<VisualizerParameters> VisualizerParams = std::make_unique<VisualizerParameters>(); /**Instance of visualizer parameters, used to generate visualizations in vulkan*/
    std::unique_ptr<NetmorphParameters> NetmorphParams = std::make_unique<NetmorphParameters>(); /**Instance of the netmorph parameters, used to configure netmorph's neuron culture simulation*/

    std::thread NetmorphWorkerThread; /**Thread that when exists, runs the netmorph simulation.*/


    //! Constructors
    Simulation(BG::Common::Logger::LoggingSystem* _Logger);

    int GetRunningManagedTasksCounter() { return RunningManagedTasksCounter; }
    void IncRunningManagedTasksCounter() { RunningManagedTasksCounter++; }
    void DecRunningManagedTasksCounter() {
        int Current = RunningManagedTasksCounter.load();
        while (Current > 0 && !RunningManagedTasksCounter.compare_exchange_weak(Current, Current - 1)) {}
    }

    /**
     * Takes a fresh random seed and creates a new random generator with that
     * seed. This will be the master random generator for this simulation.
     */
    void SetRandomSeed(int Seed);

    Geometries::Vec3D GetGeoCenter() const;

    //void AddCircuit(std::shared_ptr<CoreStructs::NeuralCircuit> circuit);
    int AddCircuit(CoreStructs::NeuralCircuit& _C);
    //void AddRegion(std::shared_ptr<BrainRegions::BrainRegion> region);
    int AddRegion(BrainRegions::BrainRegion& _R);

    //! Direct builder functions
    //!   Call these from various '..Create' functions to ensure identical
    //!   and up-to-date requirements are fulfilled.
    int AddSphere(Geometries::Sphere& _S);
    int AddCylinder(Geometries::Cylinder& _S);
    int AddBox(Geometries::Box& _S);

    bool CheckCompatibility(SimulationNeuronClass _NewObjectCategory);
    int AddSCCompartment(Compartments::BS& _C, SimulationNeuronClass _NewObjectCategory);
    int AddLIFCCompartment(Compartments::LIFC& _C);
    int AddBSNeuron(CoreStructs::BSNeuronStruct& _N);
    int AddSCNeuron(CoreStructs::SCNeuronStruct& _N);
    //! Empty, or which membrane values of the neuron's compartments differ
    //! from the neuron's own (LIFC neurons simulate with their own values).
    std::string LIFCCompartmentMismatch(const CoreStructs::LIFCNeuronStruct& _N) const;
    int AddLIFCNeuron(CoreStructs::LIFCNeuronStruct& _N);

    int AddReceptor(Connections::Receptor& _C);
    int AddLIFCReceptor(Connections::LIFCReceptor& _C);
    int AddNetmorphLIFCReceptor(Connections::LIFCReceptor& _C, Connections::NetmorphLIFCReceptorRaw& _CDataRaw);

    bool EditSCNeuron(int _ID, CoreStructs::SCNeuronStruct& _N, CoreStructs::SCEdit& _E);
    bool EditLIFCNeuron(int _ID, CoreStructs::LIFCNeuronStruct& _N, CoreStructs::LIFCEdit& _E);

    void RegisterNeuronUIDToCompartments(std::vector<int> _GeometryCompartmentIDs, uint64_t _NeuronUID);

    bool SaveModel(const std::string& Name);
    // Path: the model file, when it is known whose model of this name is meant.
    bool LoadModel(const std::string& Name, const std::string& Path = "");
    void InspectSavedModel(const std::string& Name, SaveLoadPrior& _SaveLoadPrior) const;

    // Resolve a relative output handle under this simulation owner's shared root.
    std::string ResolvePath(const std::string& RelativePath) const;

    size_t GetNumCompartments(); // independent of SimNeuronClass
    Compartments::Compartment* GetCompartmentByIdx(size_t Idx); // independent of SimNeuronClass
    size_t GetNumReceptors(); // independent of SimNeuronClass
    Connections::ReceptorCommonBase* GetReceptorByIdx(size_t Idx); // independent of SimNeuronClass

    size_t GetTotalNumberOfNeurons();
    std::vector<std::shared_ptr<CoreStructs::Neuron>> GetAllNeurons();
    std::vector<size_t> GetAllNeuronIDs();
    std::vector<std::shared_ptr<CoreStructs::Neuron>> GetNeuronsByIDs(std::vector<size_t> IDList);

    Compartments::BS * FindBSCompartmentByID(int CompartmentID);
    CoreStructs::Neuron * FindNeuronByCompartment(int CompartmentID) const;
    int GetNeuronIndexByCompartment(int CompartmentID) const;

    Geometries::Geometry* FindShapeByID(int ShapeID);

    // NT < 0 (default) keeps the legacy behavior; NT >= 0 is a
    // Connections::NeurotransmitterType and restricts the update to that type.
    bool UpdatePrePostStrength(int PresynapticID, int PostsynapticID, float NewConductance_nS, int NT = -1);
    void UpdateAllStrength(float NewConductance_nS, int NT = -1);
    // NeurotransmitterVec is empty (legacy) or has one entry per pair (-1 = legacy for that pair).
    bool UpdateBatchPrePostStrength(const std::vector<int>& PresynapticIDVec, const std::vector<int>& PostsynapticIDVec, const std::vector<float>& NewConductance_nSVec, const std::vector<int>& NeurotransmitterVec = {});

    void AttachDirectStim(std::vector<std::tuple<float, size_t>> listOfStims);
    void SetSpontaneousActivity(std::vector<std::tuple<float, float, size_t>> spontSpikeSettings);

    unsigned long TotalSpikes() const;

    //! Record all dynamically calculated values for a maximum of tMax_ms
    //! milliseconds. Setting t_max_ms=0 effectively turns off recording.
    //! Setting t_max_ms to -1 means record forever.
    void SetRecordAll(float tMax_ms = _RECORD_FOREVER_TMAX_MS);
    bool IsRecording() const;
    std::unordered_map<std::string, CoreStructs::CircuitRecording> GetRecording();
    nlohmann::json GetSpikeTimesJSON() const;
    nlohmann::json GetRecordingJSON(bool _Packed = false) const; // _Packed: see Util/PackedArray.h

    nlohmann::json GetCaImagingVoxelsJSON();
    void CalciumImagingRecordAposteriori();

    void SetRecordInstruments(float tMax_ms = _RECORD_FOREVER_TMAX_MS);
    bool InstrumentsAreRecording() const;
    nlohmann::json GetInstrumentsRecordingJSON() const;

    nlohmann::json GetSomaPositionsJSON() const;
    nlohmann::json GetConnectomeJSON() const;
    size_t GetAbstractConnection(int PreSynID, int PostSynID, bool NonZero) const;
    std::vector<std::vector<size_t>> GetAbstractConnectome(bool NonZero) const;
    nlohmann::json GetAbstractConnectomeJSON(bool Sparse, bool NonZero) const;

    void RunFor(float tRun_ms);

    void Show();

    std::string WrapAsNESRequest(const std::string & _RequestJSON, const std::string & _Route);
    void StoreRequestHandled(const std::string & _Route, const std::string & _RequestJSON);
    size_t NumStoredRequests() const { return StoredRequests.size(); }
    std::string StoredRequestsToString() const;
    std::string StoredRequestsToNESRequestArray() const;
    std::string StoredRequestsSave() const;
    void ClearStoredRequests() { StoredRequests.clear(); }
};

}; // namespace Simulator
}; // namespace NES
}; // namespace BG
