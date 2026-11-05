#include <Simulator/Structs/Simulation.h>

#include <Simulator/Structs/RecordingElectrode.h>
#include <Simulator/Structs/CalciumImaging.h>
#include <Simulator/SimpleCompartmental/SCNeuron.h>
#include <Simulator/LIFCompartmental/LIFCNeuron.h>
#include <Simulator/Geometries/GeometryCollection.h>
#include <Simulator/Geometries/Geometry.h>
#include <Simulator/Geometries/Sphere.h>
#include <Simulator/Geometries/Cylinder.h>
#include <Simulator/Geometries/Box.h>



#include <iostream>
#include <sstream>
#include <filesystem>
#include <ctime>
#include <iomanip>
#include <fstream>
#include <memory>
#include <unordered_map>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <set>
#include <limits>
#include <unordered_set>

#include <iostream>
#include <Util/StoragePaths.h>
#include <uuid.h>

namespace BG {
namespace NES {
namespace Simulator {

//! Constructors
Simulation::Simulation(BG::Common::Logger::LoggingSystem* _Logger) : Logger_(_Logger) {
    UUID = uuids::to_string(uuids::uuid_system_generator{}());
};

nlohmann::json Simulation::Links() {
    std::lock_guard<std::mutex> Lock(MetadataMtx);
    nlohmann::json L = nlohmann::json::object();
    L["simulation"] = UUID;
    if (!NetmorphOutputID.empty()) {
        L["netmorph_output"] = NetmorphOutputID;
    }
    if (!LoadedFrom.is_null()) {
        L["loaded_from"] = LoadedFrom;
    }
    return L;
}

std::string Simulation::ResolvePath(const std::string& RelativePath) const {
    return Util::Storage::Resolve(OwnerUsername, RelativePath);
}

/**
 * Takes a fresh random seed and creates a new random generator with that
 * seed. This will be the master random generator for this simulation.
 */
void Simulation::SetRandomSeed(int Seed) {
    RandomSeed = Seed;
    MasterRandom_ = std::make_unique<Distributions::Generic>(Seed);
}

// void Simulation::AddCircuit(
//     std::shared_ptr<CoreStructs::NeuralCircuit> circuit) {
//     assert(circuit != nullptr);
//     auto ID = std::to_string(circuit->ID);
//     this->NeuralCircuits[ID] = circuit;
// };

// void Simulation::AddRegion(std::shared_ptr<BrainRegions::BrainRegion> region) {
//     auto regionPtr = std::dynamic_pointer_cast<BallAndStick::BSAlignedBrainRegion>(region);
//     assert(regionPtr != nullptr);
//     auto ID = std::to_string(regionPtr->ID);
//     this->Regions[ID] = regionPtr;
// };

int Simulation::AddCircuit(CoreStructs::NeuralCircuit& _C) {
    _C.ID = NeuralCircuits.size();
    NeuralCircuits.push_back(std::make_unique<CoreStructs::NeuralCircuit>(_C));
    return _C.ID;
}

/**
 * Note that adding a region automaticall adds a neural circuit.
 */
int Simulation::AddRegion(BrainRegions::BrainRegion& _R) {
    _R.ID = Regions.size();
    CoreStructs::NeuralCircuit _C(&Collection);
    _C.RegionID = _R.ID;
    _R.CircuitID = AddCircuit(_C);
    Regions.push_back(std::make_unique<BrainRegions::BrainRegion>(_R));
    return _R.ID;
}

int Simulation::AddSphere(Geometries::Sphere& _S) {
    _S.ID = Collection.Geometries.size();
    Collection.Geometries.push_back(_S);
    return _S.ID;
}

int Simulation::AddCylinder(Geometries::Cylinder& _S) {
    _S.ID = Collection.Geometries.size();
    Collection.Geometries.push_back(_S);
    return _S.ID;
}

int Simulation::AddBox(Geometries::Box& _S){
    _S.ID = Collection.Geometries.size();
    Collection.Geometries.push_back(_S);
    return _S.ID;
}

bool Simulation::CheckCompatibility(SimulationNeuronClass _NewObjectCategory) {
    if (SimNeuronClass == Simulator::UNDETERMINED) {
        SimNeuronClass = _NewObjectCategory;
        return true;
    }

    if (SimNeuronClass != _NewObjectCategory) {
        Logger_->Log("Error attempted mixing of neuron or compartment classes", 7);
        return false;
    }

    return true;
}

/**
 * Note: We cache the pointer to the shape in the compartment data, so that it
 *       does not need to reach back to the Simulation to search for it.
 */
int Simulation::AddSCCompartment(Compartments::BS& _C, SimulationNeuronClass _NewObjectCategory) {
    if (!CheckCompatibility(_NewObjectCategory)) return -1;

    _C.ShapePtr = Collection.GetGeometry(_C.ShapeID);
    if (!_C.ShapePtr) {
        Logger_->Log("Error: Shape with ID "+std::to_string(_C.ShapeID)+" not found", 7);
        return -1;
    }

    _C.ID = BSCompartments.size();
    BSCompartments.push_back(_C);
    return _C.ID;
}

int Simulation::AddLIFCCompartment(Compartments::LIFC& _C) {
    if (!CheckCompatibility(LIFCNEURONS)) return -1;

    _C.ShapePtr = Collection.GetGeometry(_C.ShapeID);
    if (!_C.ShapePtr) {
        Logger_->Log("Error: Shape with ID "+std::to_string(_C.ShapeID)+" not found", 7);
        return -1;
    }

    _C.ID = LIFCCompartments.size();
    LIFCCompartments.push_back(_C);
    return _C.ID;
}

int Simulation::AddBSNeuron(CoreStructs::BSNeuronStruct& _N) {
    if (!CheckCompatibility(BSNEURONS)) return -1;

    _N.ID = Neurons.size();
    
    Neurons.push_back(std::make_shared<BallAndStick::BSNeuron>(_N));

    NeuronByCompartment.emplace(_N.SomaCompartmentID, _N.ID);
    NeuronByCompartment.emplace(_N.AxonCompartmentID, _N.ID);

    RegisterNeuronUIDToCompartments(std::vector<int>(_N.SomaCompartmentID), _N.ID);
    RegisterNeuronUIDToCompartments(std::vector<int>(_N.AxonCompartmentID), _N.ID);

    return _N.ID;
}

int Simulation::AddSCNeuron(CoreStructs::SCNeuronStruct& _N) {
    if (!CheckCompatibility(SCNEURONS)) return -1;

    if (_N.SomaCompartmentIDs.size()<1) {
        Logger_->Log("Error: Missing soma campartments", 7);
        return -1;
    }

    _N.ID = Neurons.size();
    
    Neurons.push_back(std::make_shared<SCNeuron>(_N, *this));
    for (const auto & SomaID : _N.SomaCompartmentIDs) {
        NeuronByCompartment.emplace(SomaID, _N.ID);
    }
    for (const auto & DendriteID : _N.DendriteCompartmentIDs) {
        NeuronByCompartment.emplace(DendriteID, _N.ID);
    }
    for (const auto & AxonID : _N.AxonCompartmentIDs) {
        NeuronByCompartment.emplace(AxonID, _N.ID);
    }

    RegisterNeuronUIDToCompartments(_N.SomaCompartmentIDs, _N.ID);
    RegisterNeuronUIDToCompartments(_N.DendriteCompartmentIDs, _N.ID);
    RegisterNeuronUIDToCompartments(_N.AxonCompartmentIDs, _N.ID);

    // std::cout<<"Neuron Comp ID: "<<std::to_string(_N.ID)<<std::endl;
    // std::cout<<_N.SomaCompartmentIDs.size()<<std::endl;
    // std::cout<<_N.DendriteCompartmentIDs.size()<<std::endl;
    // std::cout<<_N.AxonCompartmentIDs.size()<<std::endl;

    return _N.ID;
}

bool Simulation::EditSCNeuron(int _ID, CoreStructs::SCNeuronStruct& _N, CoreStructs::SCEdit& _E) {
    if (!CheckCompatibility(SCNEURONS)) return false;
    if (_ID >= Neurons.size()) return false;

    return static_cast<SCNeuron*>(Neurons.at(_ID).get())->Edit(_N, _E);
}

std::string Simulation::LIFCCompartmentMismatch(const CoreStructs::LIFCNeuronStruct& _N) const {
    // A LIFC neuron is simulated as one electrical unit with its own membrane
    // values; the values of its compartments are stored for later
    // multi-compartment cell types but not used. Report values that differ, so
    // that a script that sets them on purpose knows they have no effect.
    auto Differs = [](float a, float b) { return std::fabs(a - b) > 1e-4f * std::max(1.0f, std::fabs(b)); };
    std::vector<int> CompIDs = _N.SomaCompartmentIDs;
    CompIDs.insert(CompIDs.end(), _N.DendriteCompartmentIDs.begin(), _N.DendriteCompartmentIDs.end());
    CompIDs.insert(CompIDs.end(), _N.AxonCompartmentIDs.begin(), _N.AxonCompartmentIDs.end());
    std::set<std::string> Fields;
    for (int ID : CompIDs) {
        if ((ID < 0) || (size_t(ID) >= LIFCCompartments.size())) continue;
        const Compartments::LIFC& Comp = LIFCCompartments[ID];
        if (Differs(Comp.RestingPotential_mV, _N.RestingPotential_mV)) Fields.insert("RestingPotential_mV");
        if (Differs(Comp.ResetPotential_mV, _N.ResetPotential_mV)) Fields.insert("ResetPotential_mV");
        if (Differs(Comp.SpikeThreshold_mV, _N.SpikeThreshold_mV)) Fields.insert("SpikeThreshold_mV");
        if (Differs(Comp.MembraneResistance_MOhm, _N.MembraneResistance_MOhm)) Fields.insert("MembraneResistance_MOhm");
        if (Differs(Comp.MembraneCapacitance_pF, _N.MembraneCapacitance_pF)) Fields.insert("MembraneCapacitance_pF");
        if (Differs(Comp.AfterHyperpolarizationAmplitude_mV, _N.AfterHyperpolarizationReversalPotential_mV)) Fields.insert("AfterHyperpolarizationAmplitude_mV");
    }
    if (Fields.empty()) return "";
    std::string List;
    for (const auto& F : Fields) List += (List.empty() ? "" : ", ") + F;
    return "compartment values differ from the neuron's (" + List + "). LIFC neurons are simulated with the "
        "neuron's own membrane values; compartment values are stored but not used.";
}

int Simulation::AddLIFCNeuron(CoreStructs::LIFCNeuronStruct& _N) {
    if (!CheckCompatibility(LIFCNEURONS)) return -1;

    if (_N.SomaCompartmentIDs.size()<1) {
        Logger_->Log("Error: Missing soma campartments", 7);
        return -1;
    }

    _N.ID = Neurons.size(); // the neuron is built with its ID
    std::shared_ptr<LIFCNeuron> NewNeuron;
    try {
        NewNeuron = std::make_shared<LIFCNeuron>(_N, *this);
    } catch (const std::invalid_argument& e) { // e.g. AHP/ADP rise and decay times that cannot be normalized
        Logger_->Log("Error: LIFC neuron '" + _N.Name + "': " + e.what(), 7);
        _N.ID = -1;
        return -1;
    }
    Neurons.push_back(NewNeuron);
    for (const auto & SomaID : _N.SomaCompartmentIDs) {
        NeuronByCompartment.emplace(SomaID, _N.ID);
    }
    for (const auto & DendriteID : _N.DendriteCompartmentIDs) {
        NeuronByCompartment.emplace(DendriteID, _N.ID);
    }
    for (const auto & AxonID : _N.AxonCompartmentIDs) {
        NeuronByCompartment.emplace(AxonID, _N.ID);
    }

    RegisterNeuronUIDToCompartments(_N.SomaCompartmentIDs, _N.ID);
    RegisterNeuronUIDToCompartments(_N.DendriteCompartmentIDs, _N.ID);
    RegisterNeuronUIDToCompartments(_N.AxonCompartmentIDs, _N.ID);

    return _N.ID;
}

bool Simulation::EditLIFCNeuron(int _ID, CoreStructs::LIFCNeuronStruct& _N, CoreStructs::LIFCEdit& _E) {
    if (!CheckCompatibility(LIFCNEURONS)) return false;
    if (_ID >= Neurons.size()) return false;

    return static_cast<LIFCNeuron*>(Neurons.at(_ID).get())->Edit(_N, _E);
}

int Simulation::AddReceptor(Connections::Receptor& _C) {

    // Check before storing: a refused receptor must not stay in the model.
    CoreStructs::Neuron* SrcNeuronPtr = FindNeuronByCompartment(_C.SourceCompartmentID);
    if (SrcNeuronPtr==nullptr) {
        Logger_->Log("Error: No source neuron associated with compartment "+std::to_string(_C.SourceCompartmentID), 7);
        return -1;
    }
    CoreStructs::Neuron* DstNeuronPtr = FindNeuronByCompartment(_C.DestinationCompartmentID);
    if (DstNeuronPtr==nullptr) {
        Logger_->Log("Error: No target neuron associated with compartment "+std::to_string(_C.DestinationCompartmentID), 7);
        return -1;
    }

    _C.ID = Receptors.size();
    Receptors.push_back(std::make_unique<Connections::Receptor>(_C));

    //CoreStructs::ReceptorData RData(_C.ID, Receptors.back().get(), SrcNeuronPtr, DstNeuronPtr);
    std::unique_ptr<CoreStructs::ReceptorData> RData = std::make_unique<CoreStructs::ReceptorData>(_C.ID, Receptors.back().get(), SrcNeuronPtr, DstNeuronPtr);
    SrcNeuronPtr->OutputTransmitterAdded(RData.get());
    DstNeuronPtr->InputReceptorAdded(RData.get());
    SrcNeuronPtr->UpdateType(_C.Neurotransmitter);
    ReceptorDataVec.emplace_back(RData.release());

    return _C.ID;
}

int Simulation::AddLIFCReceptor(Connections::LIFCReceptor& _C) {

    // Check before storing: a refused receptor must not stay in the model
    // (it would keep its ID, count as a receptor and be saved).
    std::string KernelError = Connections::KernelTimesError("Receptor PSP", _C.PSPRise_ms, _C.PSPDecay_ms);
    if (!KernelError.empty()) {
        Logger_->Log("Error: LIFC receptor '" + _C.Name + "': " + KernelError, 7);
        return -1;
    }
    CoreStructs::Neuron* SrcNeuronPtr = FindNeuronByCompartment(_C.SourceCompartmentID);
    if (SrcNeuronPtr==nullptr) {
        Logger_->Log("Error: No source neuron associated with compartment "+std::to_string(_C.SourceCompartmentID), 7);
        return -1;
    }
    CoreStructs::Neuron* DstNeuronPtr = FindNeuronByCompartment(_C.DestinationCompartmentID);
    if (DstNeuronPtr==nullptr) {
        Logger_->Log("Error: No target neuron associated with compartment "+std::to_string(_C.DestinationCompartmentID), 7);
        return -1;
    }

    _C.ID = LIFCReceptors.size();
    LIFCReceptors.push_back(std::make_unique<Connections::LIFCReceptor>(_C));

    if (use_abstracted_LIF_receptors) {
        CoreStructs::LIFCReceptorData* RDataFunctional = dynamic_cast<LIFCNeuron*>(DstNeuronPtr)->FindLIFCReceptorPairing(dynamic_cast<LIFCNeuron*>(SrcNeuronPtr), LIFCReceptors.back().get());
        if (RDataFunctional==nullptr) {
            std::unique_ptr<CoreStructs::LIFCReceptorData> RData = std::make_unique<CoreStructs::LIFCReceptorData>(_C.ID, LIFCReceptors.back().get(), SrcNeuronPtr, DstNeuronPtr);
            dynamic_cast<LIFCNeuron*>(SrcNeuronPtr)->OutputTransmitterAdded(RData.get());
            dynamic_cast<LIFCNeuron*>(DstNeuronPtr)->InputReceptorAdded(RData.get());
            dynamic_cast<LIFCNeuron*>(SrcNeuronPtr)->UpdateType(_C.Neurotransmitter);
            LIFCReceptorDataVec.emplace_back(RData.release());
        } else {
            RDataFunctional->AddToAbstractedFunctional(_C.ID, LIFCReceptors.back().get());
        }
    } else {
        std::unique_ptr<CoreStructs::LIFCReceptorData> RData = std::make_unique<CoreStructs::LIFCReceptorData>(_C.ID, LIFCReceptors.back().get(), SrcNeuronPtr, DstNeuronPtr);
        dynamic_cast<LIFCNeuron*>(SrcNeuronPtr)->OutputTransmitterAdded(RData.get());
        dynamic_cast<LIFCNeuron*>(DstNeuronPtr)->InputReceptorAdded(RData.get());
        dynamic_cast<LIFCNeuron*>(SrcNeuronPtr)->UpdateType(_C.Neurotransmitter);
        LIFCReceptorDataVec.emplace_back(RData.release());
    }

    return _C.ID;
}

// PeakConductance_nS, OnsetDelay_ms are determined from NetmorphLIFCReceptorRaw data.
// Conduction delay: HillocDistance_um / Velocity_mps is in um/(m/s) = 1e-6 s = 1e-3 ms.
int Simulation::AddNetmorphLIFCReceptor(Connections::LIFCReceptor& _C, Connections::NetmorphLIFCReceptorRaw& _CDataRaw) {

    // Written as !(x > 0) so that NaN is refused as well. With 0 the onset
    // delay would be infinite and the synapse would never transmit.
    if (!(_CDataRaw.Velocity_mps > 0.0f)) {
        Logger_->Log("Error: LIFC receptor '" + _C.Name + "': Velocity_mps must be > 0 (got " + std::to_string(_CDataRaw.Velocity_mps) + ")", 7);
        return -1;
    }

    _C.PeakConductance_nS = _CDataRaw.ReceptorQuantity * _CDataRaw.ReceptorPeakConductance_nS;
    _C.OnsetDelay_ms = _CDataRaw.SynapticDelay_ms + (_CDataRaw.HillocDistance_um*1e-3/_CDataRaw.Velocity_mps);

    return AddLIFCReceptor(_C);

}

// Note: _NeuronUID is incremented, because value 0 is reserved during Segmentation.
void Simulation::RegisterNeuronUIDToCompartments(std::vector<int> _GeometryCompartmentIDs, uint64_t _NeuronUID) {
    _NeuronUID += 1; // This is necessary to avoid UID 0 during Segmentation!
    
    // Iterate through all given geometry types so we can set the uuid of the parent neuron
    size_t MaxShapeIndex = Collection.Size();
    for (size_t i = 0; i < _GeometryCompartmentIDs.size(); i++) {
        size_t ShapeIndex = _GeometryCompartmentIDs[i];

        // Index Validation
        if (ShapeIndex > MaxShapeIndex) { // *** Should this be >= ?
            std::cout<<"Error! Shape Index out of shape bounds in registration for neuron uid to compartments\n";
            continue;
        }

        BG::NES::Simulator::Geometries::GeometryShapeEnum ShapeType = Collection.GetShapeType(ShapeIndex);

        if (ShapeType == BG::NES::Simulator::Geometries::GeometrySphere) {
            Geometries::Sphere& S = Collection.GetSphere(ShapeIndex);
            S.ParentID = _NeuronUID;
            
        } else if (ShapeType == BG::NES::Simulator::Geometries::GeometryCylinder) {
            Geometries::Cylinder& S = Collection.GetCylinder(ShapeIndex);
            S.ParentID = _NeuronUID;

        } else if (ShapeType == BG::NES::Simulator::Geometries::GeometryBox) {
            Geometries::Box& S = Collection.GetBox(ShapeIndex);
            S.ParentID = _NeuronUID;

        }

    }
}

std::string SaveLoadPrior::str() const {
    std::string s;
    s += "SimNeuronClass: " + std::to_string(SimNeuronClass);
    s += '\n';
    return s;
}

std::string SaverInfo::str() const {
    std::string s;
    s += "SGMapSize: " + std::to_string(SGMapSize);
    s += "\nSphereReferencesSize: " + std::to_string(SphereReferencesSize);
    s += "\nCylinderReferencesSize: " + std::to_string(CylinderReferencesSize);
    s += "\nBoxReferencesSize: " + std::to_string(BoxReferencesSize);
    s += "\nBSSCCompartmentsSize: " + std::to_string(BSSCCompartmentsSize);
    s += "\nReceptorsSize: " + std::to_string(ReceptorsSize);
    s += "\nNeuronsSize: " + std::to_string(NeuronsSize);
    s += "\nRegionsSize: " + std::to_string(RegionsSize);
    s += "\nCircuitsSize: " + std::to_string(CircuitsSize);
    s += '\n';
    return s;
}

std::string SaverGeometry::str() const {
    std::string s;
    s += "(Typ: "+std::to_string((int) Type);
    s += ",Idx: "+std::to_string(Idx);
    s += ") ";
    return s;
}

void Simulation::SetNeuronOrigin(int _NeuronID, const NeuronOrigin& _Origin) {
    if (_NeuronID < 0) return;
    if (NeuronOrigins.size() <= size_t(_NeuronID)) NeuronOrigins.resize(_NeuronID + 1);
    NeuronOrigins[_NeuronID] = _Origin;
}

void Simulation::SetCompartmentParent(int _CompartmentID, int _ParentID) {
    if (_CompartmentID < 0) return;
    if (CompartmentParentIDs.size() <= size_t(_CompartmentID)) CompartmentParentIDs.resize(_CompartmentID + 1, -1);
    CompartmentParentIDs[_CompartmentID] = _ParentID;
}

/**
 * Writes the start of a model file: the version 1 header, or for version 0
 * the SaveLoadPrior (neuron class only).
 */
static void WriteModelFileStart(std::fstream& _File, uint32_t _FormatVersion, SimulationNeuronClass _Class, uint32_t _Flags) {
    if (_FormatVersion == 0) {
        SaveLoadPrior Prior;
        Prior.SimNeuronClass = _Class;
        _File.write((char*)&Prior, sizeof(Prior));
        return;
    }
    ModelFileHeader Header;
    Header.SimNeuronClass = int32_t(_Class);
    Header.Flags = _Flags;
    _File.write((char*)&Header, sizeof(Header));
}

/**
 * Version 1 sections after the circuits: neuron records, compartment
 * parents, and the string table they refer to.
 */
static void WriteModelFileExtension(std::fstream& _File, const Simulation& _Sim, size_t _NumCompartments) {
    const size_t NumNeurons = _Sim.Neurons.size();
    std::string Strings;
    auto AddString = [&Strings](const std::string& _S, uint32_t& _Offset, uint32_t& _Size) {
        _Offset = uint32_t(Strings.size());
        _Size = uint32_t(_S.size());
        Strings += _S;
    };

    // Region of each neuron: the first region whose circuit lists it.
    std::vector<int32_t> RegionOfNeuron(NumNeurons, -1);
    for (const auto& RegionPtr : _Sim.Regions) {
        if (!RegionPtr) continue;
        int CircuitID = RegionPtr->CircuitID;
        if ((CircuitID < 0) || (size_t(CircuitID) >= _Sim.NeuralCircuits.size()) || !_Sim.NeuralCircuits[CircuitID]) continue;
        for (int NeuronID : _Sim.NeuralCircuits[CircuitID]->NeuronIDs) {
            if ((NeuronID >= 0) && (size_t(NeuronID) < NumNeurons) && (RegionOfNeuron[NeuronID] < 0)) {
                RegionOfNeuron[NeuronID] = RegionPtr->ID;
            }
        }
    }

    std::vector<NeuronInfoRecord> Records(NumNeurons);
    for (size_t i = 0; i < NumNeurons; i++) {
        NeuronInfoRecord& R = Records[i];
        R.RegionID = RegionOfNeuron[i];
        if (i < _Sim.NeuronOrigins.size()) {
            const NeuronOrigin& O = _Sim.NeuronOrigins[i];
            R.NetmorphIndex = O.NetmorphIndex;
            AddString(O.NetmorphLabel, R.LabelOffset, R.LabelSize);
            AddString(O.MorphologicalType, R.MorphologicalTypeOffset, R.MorphologicalTypeSize);
        }
    }
    _File.write((char*)Records.data(), sizeof(NeuronInfoRecord)*Records.size());

    std::vector<int32_t> Parents(_NumCompartments, -1);
    for (size_t i = 0; (i < _NumCompartments) && (i < _Sim.CompartmentParentIDs.size()); i++) {
        Parents[i] = _Sim.CompartmentParentIDs[i];
    }
    _File.write((char*)Parents.data(), sizeof(int32_t)*Parents.size());

    uint64_t StringsSize = Strings.size();
    _File.write((char*)&StringsSize, sizeof(StringsSize));
    _File.write(Strings.data(), Strings.size());
}

class Saver {
protected:
    std::string Name_;
    SaveLoadPrior _SaveLoadPrior;
    uint32_t FormatVersion_ = ModelFileVersion;
    Simulation* Sim_ = nullptr;
    SaverInfo _SaverInfo;
    std::vector<SaverGeometry> SGMap; // Vector indices follow those in Collection.Geometries.
    std::vector<Geometries::Sphere*> SphereReferences;
    std::vector<Geometries::Cylinder*> CylinderReferences;
    std::vector<Geometries::Box*> BoxReferences;
    std::vector<Compartments::BS>* RefToCompartments;
    std::vector<std::shared_ptr<CoreStructs::Neuron>>* RefToSCNeurons;
    std::vector<std::unique_ptr<Connections::Receptor>>* RefToReceptors;
    std::vector<std::unique_ptr<BrainRegions::BrainRegion>>* RefToRegions;
    std::vector<std::unique_ptr<CoreStructs::NeuralCircuit>>* RefToNeuralCircuits;

public:
    Saver(const std::string& _Name, SimulationNeuronClass _SimNeuronClass, uint32_t _FormatVersion): Name_(_Name), FormatVersion_(_FormatVersion) {
        _SaveLoadPrior.SimNeuronClass = _SimNeuronClass;
    }

    void AddSphere(Geometries::Sphere& S) {
        SGMap.emplace_back(Geometries::GeometrySphere, SphereReferences.size());
        SphereReferences.emplace_back(&S);
    }
    void AddCylinder(Geometries::Cylinder& C) {
        SGMap.emplace_back(Geometries::GeometryCylinder, CylinderReferences.size());
        CylinderReferences.emplace_back(&C);
    }
    void AddBox(Geometries::Box& B) {
        SGMap.emplace_back(Geometries::GeometryBox, BoxReferences.size());
        BoxReferences.emplace_back(&B);
    }
    void AddBSSCCompartments(std::vector<Compartments::BS>& _RefToCompartments) {
        RefToCompartments = &_RefToCompartments;
    }
    //! Warning: This assumes all neurons are of SCNeuron type.
    void AddNeurons(std::vector<std::shared_ptr<CoreStructs::Neuron>>& _RefToSCNeurons) {
        RefToSCNeurons = &_RefToSCNeurons;
    }
    void AddReceptors(std::vector<std::unique_ptr<Connections::Receptor>>& _RefToReceptors) {
        RefToReceptors = &_RefToReceptors;
    }
    void AddRegions(std::vector<std::unique_ptr<BrainRegions::BrainRegion>>& _RefToRegions) {
        RefToRegions = &_RefToRegions;
    }
    void AddCircuits(std::vector<std::unique_ptr<CoreStructs::NeuralCircuit>>& _RefToNeuralCircuits) {
        RefToNeuralCircuits = &_RefToNeuralCircuits;
    }

    bool Prepare(Simulation* Sim) {
        Sim_ = Sim;
        // Prepare to save shapes.
        for (size_t i = 0; i < Sim->Collection.Size(); i++) {
            switch (Sim->Collection.GetShapeType(i)) {
            case Geometries::GeometrySphere: {
                auto& S = Sim->Collection.GetSphere(i);
                AddSphere(S);
                break;
            }
            case Geometries::GeometryCylinder: {
                auto& C = Sim->Collection.GetCylinder(i);
                AddCylinder(C);
                break;
            }
            case Geometries::GeometryBox: {
                auto& B = Sim->Collection.GetBox(i);
                AddBox(B);
                break;
            }
            default: {
                Sim->Logger_->Log("Encountered a geometric shape for which model saving is not implemented!", 7);
                return false;
            }
            }
        }
        // Prepare to save compartments.
        AddBSSCCompartments(Sim->BSCompartments);
        // Save neurons.
        AddNeurons(Sim->Neurons);
        // Save synapses.
        AddReceptors(Sim->Receptors);
        // Save regions.
        AddRegions(Sim->Regions);
        // Save circuits.
        AddCircuits(Sim->NeuralCircuits);
        return true;
    }

    bool Save() {
        /** Save file structure is (Docs/SaveModel.md):
         *  0. ModelFileHeader (version 0: SaveLoadPrior)
         *  1. SaverInfo
         *  2. SaverGeometry[] (SaverInfo.SGMapSize elements)
         *  3. Geometries::SphereBase[] (SaverInfo.SphereReferencesSize elements)
         *  4. Geometries::CylinderBase[] (SaverInfo.CylinderReferencesSize elements)
         *  5. Geometries::BoxBase[] (SaverInfo.BoxReferencesSize elements)
         *  6. Compartments::BSBaseData[] (SaverInfo.BSSCCompartmentsSize elements)
         *  7. Connections::ReceptorBase[] (SaverInfo.ReceptorsSize elements)
         *  8. BrainRegions::RegionBase[] (SaverInfo.RegionsSize elements)
         *  9. flatdata_sizes[] (SaverInfo.NeuronsSize elements)
         *  10. circuitdata_sizes[] (SaverInfo.CircuitsSize.elements)
         *  11. concatenated SCNeuronStruct::GetFlat()->data() (SaverInfo.NeuronsSize variable size chunks)
         *  12. concatenated NeuralCircuit::GetFlat()->data() (SaverInfo.CircuitsSize variable size chunks)
         *  Version 1 only:
         *  13. NeuronInfoRecord[] (SaverInfo.NeuronsSize elements)
         *  14. int32_t parent compartment ID[] (SaverInfo.BSSCCompartmentsSize elements)
         *  15. uint64_t string table size, then the string table
         */
        auto SaveFile = std::fstream(Name_, std::ios::out | std::ios::binary);
        _SaverInfo.SGMapSize = SGMap.size();
        _SaverInfo.SphereReferencesSize = SphereReferences.size();
        _SaverInfo.CylinderReferencesSize = CylinderReferences.size();
        _SaverInfo.BoxReferencesSize = BoxReferences.size();
        _SaverInfo.BSSCCompartmentsSize = RefToCompartments->size();
        _SaverInfo.ReceptorsSize = RefToReceptors->size();
        _SaverInfo.NeuronsSize = RefToSCNeurons->size();
        _SaverInfo.RegionsSize = RefToRegions->size();
        _SaverInfo.CircuitsSize = RefToNeuralCircuits->size();

        WriteModelFileStart(SaveFile, FormatVersion_, _SaveLoadPrior.SimNeuronClass, 0);
        SaveFile.write((char*)&_SaverInfo, sizeof(_SaverInfo));
        SaveFile.write((char*)SGMap.data(), sizeof(SaverGeometry)*SGMap.size());
        for (auto& ptr : SphereReferences) {
            Geometries::SphereBase& basedataref = *ptr;
            SaveFile.write((char*)&basedataref, sizeof(Geometries::SphereBase));
        }
        for (auto& ptr : CylinderReferences) {
            Geometries::CylinderBase& basedataref = *ptr;
            SaveFile.write((char*)&basedataref, sizeof(Geometries::CylinderBase));
        }
        for (auto& ptr : BoxReferences) {
            Geometries::BoxBase& basedataref = *ptr;
            SaveFile.write((char*)&basedataref, sizeof(Geometries::BoxBase));
        }

        // Save fixed-size base data of compartments.
        for (auto& ref : (*RefToCompartments)) {
            Compartments::BSBaseData& basedataref = ref;
            SaveFile.write((char*)&basedataref, sizeof(Compartments::BSBaseData));
        }

        // Save fixed-size base data of receptors.
        for (auto& ref : (*RefToReceptors)) {
            Connections::ReceptorBase& basedataref = *ref;
            SaveFile.write((char*)&basedataref, sizeof(Connections::ReceptorBase));
        }

        // Save fixed-size base data of regions.
        for (auto& ref : (*RefToRegions)) {
            BrainRegions::RegionBase& basedataref = *ref;
            SaveFile.write((char*)&basedataref, sizeof(BrainRegions::RegionBase));
        }

        // Save fixed-size base data of neurons and flattened variable
        // size crucial data.
        std::vector<uint32_t> flatdata_sizes;
        std::vector<std::unique_ptr<uint8_t[]>> flatdata_list;
        for (auto& ref : (*RefToSCNeurons)) { // from a list of shared pointers to SCNeuron objects
            std::unique_ptr<uint8_t[]> flatdata = static_cast<SCNeuron*>(ref.get())->build_data.GetFlat();
            CoreStructs::SCNeuronStructFlatHeader* header_ptr = (CoreStructs::SCNeuronStructFlatHeader*) flatdata.get();
            flatdata_sizes.push_back(header_ptr->FlatBufSize);
            flatdata_list.emplace_back(flatdata.release());
        }

        // The same for neural circuits.
        std::vector<uint32_t> circuitdata_sizes;
        std::vector<std::unique_ptr<uint8_t[]>> circuitdata_list;
        for (auto& ref : (*RefToNeuralCircuits)) { // from a list of unique pointers to NeuralCircuit objects
            //std::unique_ptr<uint8_t[]> circuitdata = static_cast<CoreStructs::NeuralCircuit*>(ref.get())->build_data.GetFlat();
            std::unique_ptr<uint8_t[]> circuitdata = static_cast<CoreStructs::NeuralCircuit*>(ref.get())->GetFlat();
            CoreStructs::NeuralCircuitStructFlatHeader* header_ptr = (CoreStructs::NeuralCircuitStructFlatHeader*) circuitdata.get();
            circuitdata_sizes.push_back(header_ptr->FlatBufSize);
            circuitdata_list.emplace_back(circuitdata.release());
        }

        SaveFile.write((char*)flatdata_sizes.data(), sizeof(uint32_t)*flatdata_sizes.size());

        SaveFile.write((char*)circuitdata_sizes.data(), sizeof(uint32_t)*circuitdata_sizes.size());

        for (size_t i = 0; i < flatdata_list.size(); i++) {
            SaveFile.write((char*)flatdata_list.at(i).get(), flatdata_sizes.at(i));
        }

        for (size_t i = 0; i < circuitdata_list.size(); i++) {
            SaveFile.write((char*)circuitdata_list.at(i).get(), circuitdata_sizes.at(i));
        }

        if (FormatVersion_ >= 1) {
            WriteModelFileExtension(SaveFile, *Sim_, RefToCompartments->size());
        }

        SaveFile.close();
        return SaveFile.good();
    }
};

class LIFCSaver {
protected:
    std::string Name_;
    SaveLoadPrior _SaveLoadPrior;
    uint32_t FormatVersion_ = ModelFileVersion;
    Simulation* Sim_ = nullptr;
    SaverInfo _SaverInfo;
    std::vector<SaverGeometry> SGMap; // Vector indices follow those in Collection.Geometries.
    std::vector<Geometries::Sphere*> SphereReferences;
    std::vector<Geometries::Cylinder*> CylinderReferences;
    std::vector<Geometries::Box*> BoxReferences;
    std::vector<Compartments::LIFC>* RefToCompartments;
    std::vector<std::shared_ptr<CoreStructs::Neuron>>* RefToLIFCNeurons;
    std::vector<std::unique_ptr<Connections::LIFCReceptor>>* RefToReceptors;
    std::vector<std::unique_ptr<CoreStructs::LIFCReceptorData>>* RefToLIFCReceptorData = nullptr;
    std::vector<std::unique_ptr<BrainRegions::BrainRegion>>* RefToRegions;
    std::vector<std::unique_ptr<CoreStructs::NeuralCircuit>>* RefToNeuralCircuits;

public:
    LIFCSaver(const std::string& _Name, SimulationNeuronClass _SimNeuronClass, uint32_t _FormatVersion): Name_(_Name), FormatVersion_(_FormatVersion) {
        _SaveLoadPrior.SimNeuronClass = _SimNeuronClass;
    }

    void AddSphere(Geometries::Sphere& S) {
        SGMap.emplace_back(Geometries::GeometrySphere, SphereReferences.size());
        SphereReferences.emplace_back(&S);
    }
    void AddCylinder(Geometries::Cylinder& C) {
        SGMap.emplace_back(Geometries::GeometryCylinder, CylinderReferences.size());
        CylinderReferences.emplace_back(&C);
    }
    void AddBox(Geometries::Box& B) {
        SGMap.emplace_back(Geometries::GeometryBox, BoxReferences.size());
        BoxReferences.emplace_back(&B);
    }
    void AddLIFCCompartments(std::vector<Compartments::LIFC>& _RefToCompartments) {
        RefToCompartments = &_RefToCompartments;
    }
    //! Warning: This assumes all neurons are of LIFCNeuron type.
    void AddNeurons(std::vector<std::shared_ptr<CoreStructs::Neuron>>& _RefToLIFCNeurons) {
        RefToLIFCNeurons = &_RefToLIFCNeurons;
    }
    void AddLIFCReceptors(std::vector<std::unique_ptr<Connections::LIFCReceptor>>& _RefToReceptors) {
        RefToReceptors = &_RefToReceptors;
    }
    void AddLIFCReceptorData(std::vector<std::unique_ptr<CoreStructs::LIFCReceptorData>>& _RefToLIFCReceptorData) {
        RefToLIFCReceptorData = &_RefToLIFCReceptorData;
    }
    void AddRegions(std::vector<std::unique_ptr<BrainRegions::BrainRegion>>& _RefToRegions) {
        RefToRegions = &_RefToRegions;
    }
    void AddCircuits(std::vector<std::unique_ptr<CoreStructs::NeuralCircuit>>& _RefToNeuralCircuits) {
        RefToNeuralCircuits = &_RefToNeuralCircuits;
    }

    bool Prepare(Simulation* Sim) {
        Sim_ = Sim;
        // Prepare to save shapes.
        for (size_t i = 0; i < Sim->Collection.Size(); i++) {
            switch (Sim->Collection.GetShapeType(i)) {
            case Geometries::GeometrySphere: {
                auto& S = Sim->Collection.GetSphere(i);
                AddSphere(S);
                break;
            }
            case Geometries::GeometryCylinder: {
                auto& C = Sim->Collection.GetCylinder(i);
                AddCylinder(C);
                break;
            }
            case Geometries::GeometryBox: {
                auto& B = Sim->Collection.GetBox(i);
                AddBox(B);
                break;
            }
            default: {
                Sim->Logger_->Log("Encountered a geometric shape for which model saving is not implemented!", 7);
                return false;
            }
            }
        }
        // Prepare to save compartments.
        AddLIFCCompartments(Sim->LIFCCompartments);
        // Save neurons.
        AddNeurons(Sim->Neurons);
        // Save synapses.
        AddLIFCReceptors(Sim->LIFCReceptors);
        AddLIFCReceptorData(Sim->LIFCReceptorDataVec);
        // Save regions.
        AddRegions(Sim->Regions);
        // Save circuits.
        AddCircuits(Sim->NeuralCircuits);
        return true;
    }

    bool Save() {
        /** Save file structure is (Docs/SaveModel.md):
         *  0. ModelFileHeader (version 0: SaveLoadPrior)
         *  1. SaverInfo
         *  2. SaverGeometry[] (SaverInfo.SGMapSize elements)
         *  3. Geometries::SphereBase[] (SaverInfo.SphereReferencesSize elements)
         *  4. Geometries::CylinderBase[] (SaverInfo.CylinderReferencesSize elements)
         *  5. Geometries::BoxBase[] (SaverInfo.BoxReferencesSize elements)
         *  6. Compartments::LIFCBaseData[] (SaverInfo.LIFCCompartmentsSize elements)
         *  7. Connections::LIFCReceptorBase[] (SaverInfo.LIFCReceptorsSize elements)
         *  8. BrainRegions::RegionBase[] (SaverInfo.RegionsSize elements)
         *  9. flatdata_sizes[] (SaverInfo.NeuronsSize elements)
         *  10. circuitdata_sizes[] (SaverInfo.CircuitsSize.elements)
         *  11. concatenated LIFCNeuronStruct::GetFlat()->data() (SaverInfo.NeuronsSize variable size chunks)
         *  12. concatenated NeuralCircuit::GetFlat()->data() (SaverInfo.CircuitsSize variable size chunks)
         *  Version 1 only:
         *  13. NeuronInfoRecord[] (SaverInfo.NeuronsSize elements)
         *  14. int32_t parent compartment ID[] (SaverInfo.BSSCCompartmentsSize elements)
         *  15. uint64_t string table size, then the string table
         */
        auto SaveFile = std::fstream(Name_, std::ios::out | std::ios::binary);
        _SaverInfo.SGMapSize = SGMap.size();
        _SaverInfo.SphereReferencesSize = SphereReferences.size();
        _SaverInfo.CylinderReferencesSize = CylinderReferences.size();
        _SaverInfo.BoxReferencesSize = BoxReferences.size();
        _SaverInfo.BSSCCompartmentsSize = RefToCompartments->size();
        _SaverInfo.ReceptorsSize = RefToReceptors->size();
        _SaverInfo.NeuronsSize = RefToLIFCNeurons->size();
        _SaverInfo.RegionsSize = RefToRegions->size();
        _SaverInfo.CircuitsSize = RefToNeuralCircuits->size();

        WriteModelFileStart(SaveFile, FormatVersion_, _SaveLoadPrior.SimNeuronClass,
                            Sim_->use_abstracted_LIF_receptors ? ModelFileFlagGroupedReceptors : 0);
        SaveFile.write((char*)&_SaverInfo, sizeof(_SaverInfo));
        SaveFile.write((char*)SGMap.data(), sizeof(SaverGeometry)*SGMap.size());
        for (auto& ptr : SphereReferences) {
            Geometries::SphereBase& basedataref = *ptr;
            SaveFile.write((char*)&basedataref, sizeof(Geometries::SphereBase));
        }
        for (auto& ptr : CylinderReferences) {
            Geometries::CylinderBase& basedataref = *ptr;
            SaveFile.write((char*)&basedataref, sizeof(Geometries::CylinderBase));
        }
        for (auto& ptr : BoxReferences) {
            Geometries::BoxBase& basedataref = *ptr;
            SaveFile.write((char*)&basedataref, sizeof(Geometries::BoxBase));
        }

        // Save fixed-size base data of compartments.
        for (auto& ref : (*RefToCompartments)) {
            Compartments::LIFCBaseData& basedataref = ref;
            SaveFile.write((char*)&basedataref, sizeof(Compartments::LIFCBaseData));
        }

        // Save fixed-size base data of receptors.
        // The strength setters (SetPrePostStrength etc.) only change the
        // runtime LIFCReceptorData::weight, an abstraction over one or more
        // receptors (weight = sum(w_i*g_i)/sum(g_i)). Where that runtime
        // weight differs from what the base structs aggregate to, write it into
        // every receptor of the group (on a copy; the in-memory model is not
        // changed). Untouched groups keep their individual base weights.
        std::unordered_map<const Connections::LIFCReceptor*, float> RuntimeWeights;
        if (RefToLIFCReceptorData) {
            for (auto& RData : (*RefToLIFCReceptorData)) {
                float WeightGSum = 0.0f;
                float GSum = 0.0f;
                for (auto* RPtr : RData->ReceptorPtrs) {
                    WeightGSum += RPtr->Weight * RPtr->PeakConductance_nS;
                    GSum += RPtr->PeakConductance_nS;
                }
                float BaseWeight = (GSum > 0.0f) ? WeightGSum / GSum : RData->weight;
                if (std::fabs(RData->weight - BaseWeight) > 1e-6f * std::max(1.0f, std::fabs(BaseWeight))) {
                    for (auto* RPtr : RData->ReceptorPtrs) {
                        RuntimeWeights[RPtr] = RData->weight;
                    }
                }
            }
        }
        for (auto& ref : (*RefToReceptors)) {
            Connections::LIFCReceptorBase basedataref = *ref;
            auto RuntimeWeight = RuntimeWeights.find(ref.get());
            if (RuntimeWeight != RuntimeWeights.end()) {
                basedataref.Weight = RuntimeWeight->second;
            }
            SaveFile.write((char*)&basedataref, sizeof(Connections::LIFCReceptorBase));
        }

        // Save fixed-size base data of regions.
        for (auto& ref : (*RefToRegions)) {
            BrainRegions::RegionBase& basedataref = *ref;
            SaveFile.write((char*)&basedataref, sizeof(BrainRegions::RegionBase));
        }

        // Save fixed-size base data of neurons and flattened variable
        // size crucial data.
        std::vector<uint32_t> flatdata_sizes;
        std::vector<std::unique_ptr<uint8_t[]>> flatdata_list;
        for (auto& ref : (*RefToLIFCNeurons)) { // from a list of shared pointers to LIFCNeuron objects
            std::unique_ptr<uint8_t[]> flatdata = static_cast<LIFCNeuron*>(ref.get())->build_data.GetFlat();
            CoreStructs::LIFCNeuronStructFlatHeader* header_ptr = (CoreStructs::LIFCNeuronStructFlatHeader*) flatdata.get();
            flatdata_sizes.push_back(header_ptr->FlatBufSize);
            flatdata_list.emplace_back(flatdata.release());
        }

        // The same for neural circuits.
        std::vector<uint32_t> circuitdata_sizes;
        std::vector<std::unique_ptr<uint8_t[]>> circuitdata_list;
        for (auto& ref : (*RefToNeuralCircuits)) { // from a list of unique pointers to NeuralCircuit objects
            //std::unique_ptr<uint8_t[]> circuitdata = static_cast<CoreStructs::NeuralCircuit*>(ref.get())->build_data.GetFlat();
            std::unique_ptr<uint8_t[]> circuitdata = static_cast<CoreStructs::NeuralCircuit*>(ref.get())->GetFlat();
            CoreStructs::NeuralCircuitStructFlatHeader* header_ptr = (CoreStructs::NeuralCircuitStructFlatHeader*) circuitdata.get();
            circuitdata_sizes.push_back(header_ptr->FlatBufSize);
            circuitdata_list.emplace_back(circuitdata.release());
        }

        SaveFile.write((char*)flatdata_sizes.data(), sizeof(uint32_t)*flatdata_sizes.size());

        SaveFile.write((char*)circuitdata_sizes.data(), sizeof(uint32_t)*circuitdata_sizes.size());

        for (size_t i = 0; i < flatdata_list.size(); i++) {
            SaveFile.write((char*)flatdata_list.at(i).get(), flatdata_sizes.at(i));
        }

        for (size_t i = 0; i < circuitdata_list.size(); i++) {
            SaveFile.write((char*)circuitdata_list.at(i).get(), circuitdata_sizes.at(i));
        }

        if (FormatVersion_ >= 1) {
            WriteModelFileExtension(SaveFile, *Sim_, RefToCompartments->size());
        }

        SaveFile.close();
        return SaveFile.good();
    }
};

class Loader {
public:
    std::fstream& LoadFile;
    std::string Name_;
    SaveLoadPrior _SaveLoadPrior;
    SaverInfo _SaverInfo;
    std::unique_ptr<SaverGeometry[]> SGMap;
    std::unique_ptr<Geometries::SphereBase[]> SphereData;
    std::unique_ptr<Geometries::CylinderBase[]> CylinderData;
    std::unique_ptr<Geometries::BoxBase[]> BoxData;
    std::unique_ptr<Compartments::BSBaseData[]> CompartmentData;
    std::unique_ptr<Connections::ReceptorBase[]> ReceptorData;
    std::unique_ptr<BrainRegions::RegionBase[]> RegionData;
    std::unique_ptr<uint32_t[]> flatdata_sizes;
    std::unique_ptr<uint8_t[]> all_flatdata;
    std::unique_ptr<uint32_t[]> circuitdata_sizes;
    std::unique_ptr<uint8_t[]> all_circuitdata;

public:
    Loader(std::fstream& _LoadFile, const std::string& _Name, SaveLoadPrior& SaveLoadPrior): LoadFile(_LoadFile), Name_(_Name), _SaveLoadPrior(SaveLoadPrior) {}

    bool Load() {
        // 1. SaverInfo
        LoadFile.read((char*)&_SaverInfo, sizeof(_SaverInfo));

        // 2. SaverGeometry[] (SaverInfo.SGMapSize elements)
        SGMap = std::make_unique<SaverGeometry[]>(_SaverInfo.SGMapSize);
        LoadFile.read((char*)SGMap.get(), sizeof(SaverGeometry)*_SaverInfo.SGMapSize);
        // 3. Geometries::SphereBase[] (SaverInfo.SphereReferencesSize elements)
        SphereData = std::make_unique<Geometries::SphereBase[]>(_SaverInfo.SphereReferencesSize);
        LoadFile.read((char*)SphereData.get(), sizeof(Geometries::SphereBase)*_SaverInfo.SphereReferencesSize);
        // 4. Geometries::CylinderBase[] (SaverInfo.CylinderReferencesSize elements)
        CylinderData = std::make_unique<Geometries::CylinderBase[]>(_SaverInfo.CylinderReferencesSize);
        LoadFile.read((char*)CylinderData.get(), sizeof(Geometries::CylinderBase)*_SaverInfo.CylinderReferencesSize);
        // 5. Geometries::BoxBase[] (SaverInfo.BoxReferencesSize elements)
        BoxData = std::make_unique<Geometries::BoxBase[]>(_SaverInfo.BoxReferencesSize);
        LoadFile.read((char*)BoxData.get(), sizeof(Geometries::BoxBase)*_SaverInfo.BoxReferencesSize);

        // 6. Compartments::BSBaseData[] (SaverInfo.BSSCCompartmentsSize elements)
        CompartmentData = std::make_unique<Compartments::BSBaseData[]>(_SaverInfo.BSSCCompartmentsSize);
        LoadFile.read((char*)CompartmentData.get(), sizeof(Compartments::BSBaseData)*_SaverInfo.BSSCCompartmentsSize);

        // 7. Connections::ReceptorBase[] (SaverInfo.ReceptorsSize elements)
        ReceptorData = std::make_unique<Connections::ReceptorBase[]>(_SaverInfo.ReceptorsSize);
        LoadFile.read((char*)ReceptorData.get(), sizeof(Connections::ReceptorBase)*_SaverInfo.ReceptorsSize);

        // 8. BrainRegions::RegionBase[] (SaverInfo.RegionsSize elements)
        RegionData = std::make_unique<BrainRegions::RegionBase[]>(_SaverInfo.RegionsSize);
        LoadFile.read((char*)RegionData.get(), sizeof(BrainRegions::RegionBase)*_SaverInfo.RegionsSize);

        // 9. flatdata_sizes[] (SaverInfo.NeuronsSize elements)
        flatdata_sizes = std::make_unique<uint32_t[]>(_SaverInfo.NeuronsSize);
        LoadFile.read((char*)flatdata_sizes.get(), sizeof(uint32_t)*_SaverInfo.NeuronsSize);

        // 10. circuitdata_sizes[] (SaverInfo.CircuitsSize elements)
        circuitdata_sizes = std::make_unique<uint32_t[]>(_SaverInfo.CircuitsSize);
        LoadFile.read((char*)circuitdata_sizes.get(), sizeof(uint32_t)*_SaverInfo.CircuitsSize);

        // 11. concatenated NeuronStruct::GetFlat()->data() (SaverInfo.NeuronsSize variable size chunks)
        size_t totsize = 0;
        for (size_t i = 0; i < _SaverInfo.NeuronsSize; i++) totsize += flatdata_sizes.get()[i];
        all_flatdata = std::make_unique<uint8_t[]>(totsize);
        LoadFile.read((char*)all_flatdata.get(), totsize);

        // 12. concatenated NeuralCircuit::GetFlat()->data() (SaverInfo.CircuitsSize variable size chunks)
        totsize = 0;
        for (size_t i = 0; i < _SaverInfo.CircuitsSize; i++) totsize += circuitdata_sizes.get()[i];
        all_circuitdata = std::make_unique<uint8_t[]>(totsize);
        LoadFile.read((char*)all_circuitdata.get(), totsize);

        return LoadFile.good();
    }
};

class LIFCLoader {
public:
    std::fstream& LoadFile;
    std::string Name_;
    SaveLoadPrior _SaveLoadPrior;
    SaverInfo _SaverInfo;
    std::unique_ptr<SaverGeometry[]> SGMap;
    std::unique_ptr<Geometries::SphereBase[]> SphereData;
    std::unique_ptr<Geometries::CylinderBase[]> CylinderData;
    std::unique_ptr<Geometries::BoxBase[]> BoxData;
    std::unique_ptr<Compartments::LIFCBaseData[]> CompartmentData;
    std::unique_ptr<Connections::LIFCReceptorBase[]> ReceptorData;
    std::unique_ptr<BrainRegions::RegionBase[]> RegionData;
    std::unique_ptr<uint32_t[]> flatdata_sizes;
    std::unique_ptr<uint8_t[]> all_flatdata;
    std::unique_ptr<uint32_t[]> circuitdata_sizes;
    std::unique_ptr<uint8_t[]> all_circuitdata;

public:
    LIFCLoader(std::fstream& _LoadFile, const std::string& _Name, SaveLoadPrior& SaveLoadPrior): LoadFile(_LoadFile), Name_(_Name), _SaveLoadPrior(SaveLoadPrior) {}

    bool Load() {
        // 1. SaverInfo
        LoadFile.read((char*)&_SaverInfo, sizeof(_SaverInfo));

        // 2. SaverGeometry[] (SaverInfo.SGMapSize elements)
        SGMap = std::make_unique<SaverGeometry[]>(_SaverInfo.SGMapSize);
        LoadFile.read((char*)SGMap.get(), sizeof(SaverGeometry)*_SaverInfo.SGMapSize);
        // 3. Geometries::SphereBase[] (SaverInfo.SphereReferencesSize elements)
        SphereData = std::make_unique<Geometries::SphereBase[]>(_SaverInfo.SphereReferencesSize);
        LoadFile.read((char*)SphereData.get(), sizeof(Geometries::SphereBase)*_SaverInfo.SphereReferencesSize);
        // 4. Geometries::CylinderBase[] (SaverInfo.CylinderReferencesSize elements)
        CylinderData = std::make_unique<Geometries::CylinderBase[]>(_SaverInfo.CylinderReferencesSize);
        LoadFile.read((char*)CylinderData.get(), sizeof(Geometries::CylinderBase)*_SaverInfo.CylinderReferencesSize);
        // 5. Geometries::BoxBase[] (SaverInfo.BoxReferencesSize elements)
        BoxData = std::make_unique<Geometries::BoxBase[]>(_SaverInfo.BoxReferencesSize);
        LoadFile.read((char*)BoxData.get(), sizeof(Geometries::BoxBase)*_SaverInfo.BoxReferencesSize);

        // 6. Compartments::LIFCBaseData[] (SaverInfo.BSSCCompartmentsSize elements)
        CompartmentData = std::make_unique<Compartments::LIFCBaseData[]>(_SaverInfo.BSSCCompartmentsSize);
        LoadFile.read((char*)CompartmentData.get(), sizeof(Compartments::LIFCBaseData)*_SaverInfo.BSSCCompartmentsSize);

        // 7. Connections::LIFCReceptorBase[] (SaverInfo.ReceptorsSize elements)
        ReceptorData = std::make_unique<Connections::LIFCReceptorBase[]>(_SaverInfo.ReceptorsSize);
        LoadFile.read((char*)ReceptorData.get(), sizeof(Connections::LIFCReceptorBase)*_SaverInfo.ReceptorsSize);

        // 8. BrainRegions::RegionBase[] (SaverInfo.RegionsSize elements)
        RegionData = std::make_unique<BrainRegions::RegionBase[]>(_SaverInfo.RegionsSize);
        LoadFile.read((char*)RegionData.get(), sizeof(BrainRegions::RegionBase)*_SaverInfo.RegionsSize);

        // 9. flatdata_sizes[] (SaverInfo.NeuronsSize elements)
        flatdata_sizes = std::make_unique<uint32_t[]>(_SaverInfo.NeuronsSize);
        LoadFile.read((char*)flatdata_sizes.get(), sizeof(uint32_t)*_SaverInfo.NeuronsSize);

        // 10. circuitdata_sizes[] (SaverInfo.CircuitsSize elements)
        circuitdata_sizes = std::make_unique<uint32_t[]>(_SaverInfo.CircuitsSize);
        LoadFile.read((char*)circuitdata_sizes.get(), sizeof(uint32_t)*_SaverInfo.CircuitsSize);

        // 11. concatenated LIFCNeuronStruct::GetFlat()->data() (SaverInfo.NeuronsSize variable size chunks)
        size_t totsize = 0;
        for (size_t i = 0; i < _SaverInfo.NeuronsSize; i++) totsize += flatdata_sizes.get()[i];
        all_flatdata = std::make_unique<uint8_t[]>(totsize);
        LoadFile.read((char*)all_flatdata.get(), totsize);

        // 12. concatenated NeuralCircuit::GetFlat()->data() (SaverInfo.CircuitsSize variable size chunks)
        totsize = 0;
        for (size_t i = 0; i < _SaverInfo.CircuitsSize; i++) totsize += circuitdata_sizes.get()[i];
        all_circuitdata = std::make_unique<uint8_t[]>(totsize);
        LoadFile.read((char*)all_circuitdata.get(), totsize);

        return LoadFile.good();
    }
};

/**
 * Save neuronal circuit specifications to file.
 */
bool Simulation::SaveModel(const std::string& Name) {
    return SaveModel(Name, ModelFileVersion);
}

bool Simulation::SaveModel(const std::string& Name, uint32_t FormatVersion) {
    if (FormatVersion > ModelFileVersion) return false;
    std::error_code Error;
    if (Util::Storage::CreateDirectories(OwnerUsername, "Models/", Error).empty()) {
        return false;
    }
    std::string ModelPath = ResolvePath(std::string("Models/") + Name);
    if (SimNeuronClass == LIFCNEURONS) {
        LIFCSaver _Saver(ModelPath, SimNeuronClass, FormatVersion);
        if (!_Saver.Prepare(this)) return false;
        return _Saver.Save();
    } else {
        Saver _Saver(ModelPath, SimNeuronClass, FormatVersion);
        if (!_Saver.Prepare(this)) return false;
        return _Saver.Save();
    }
}

/**
 * Load neuronal circuit specifications from file, replacing any
 * previous specifications in this simulation object.
 */
bool Simulation::LoadModel(const std::string& Name) {
    SaveLoadPrior _SaveLoadPrior;
    std::string ModelPath = Util::Storage::FindExisting(std::string("Models/") + Name, OwnerUsername);
    if (ModelPath.empty()) {
        ModelPath = ResolvePath(std::string("Models/") + Name);
    }
    std::fstream LoadFile = std::fstream(ModelPath, std::ios::in | std::ios::binary);
    if (!LoadFile.is_open()) return false;

    // 0. ModelFileHeader (version 1 and later) or SaveLoadPrior (version 0).
    //    A version 0 file starts with the neuron class, never with "NESM".
    uint32_t FormatVersion = 0;
    uint32_t FileFlags = 0;
    char Start[4] = {0, 0, 0, 0};
    LoadFile.read(Start, sizeof(Start));
    if (std::equal(Start, Start + 4, ModelFileMagic)) {
        ModelFileHeader Header;
        LoadFile.seekg(0);
        LoadFile.read((char*)&Header, sizeof(Header));
        if (!LoadFile.good() || (Header.Version < 1) || (Header.HeaderSize < sizeof(ModelFileHeader))) {
            Logger_->Log("Error: Model file header is not valid: " + ModelPath, 7);
            return false;
        }
        if (Header.Version > ModelFileVersion) {
            Logger_->Log("Error: Model file version " + std::to_string(Header.Version) + " is newer than this NES reads (" + std::to_string(ModelFileVersion) + "): " + ModelPath, 7);
            return false;
        }
        LoadFile.seekg(Header.HeaderSize); // skip header fields of a later minor change
        FormatVersion = Header.Version;
        FileFlags = Header.Flags;
        _SaveLoadPrior.SimNeuronClass = SimulationNeuronClass(Header.SimNeuronClass);
    } else {
        static_assert(sizeof(SaveLoadPrior) == sizeof(Start), "SaveLoadPrior must be the 4-byte neuron class");
        std::memcpy(&_SaveLoadPrior, Start, sizeof(Start));
    }
    (void)FileFlags; // Informational: loading keeps the simulation's own grouping setting.
    NeuronOrigins.clear();
    CompartmentParentIDs.clear();
    size_t FileNeurons = 0;
    size_t FileCompartments = 0;

    if (_SaveLoadPrior.SimNeuronClass == LIFCNEURONS) {
        LIFCLoader _Loader(LoadFile, Name, _SaveLoadPrior);
        if (!_Loader.Load()) return false;
        FileNeurons = _Loader._SaverInfo.NeuronsSize;
        FileCompartments = _Loader._SaverInfo.BSSCCompartmentsSize;

        // Reset and instantiate shapes.
        Collection.Geometries.clear();

        int ID;
        for (size_t i = 0; i < _Loader._SaverInfo.SGMapSize; i++) {
            auto& sgm = _Loader.SGMap.get()[i];
            switch (sgm.Type) {
            case Geometries::GeometrySphere: {
                Geometries::Sphere _S(_Loader.SphereData.get()[sgm.Idx]);
                _S.Name = "sphere-"+std::to_string(i);
                ID = AddSphere(_S);
                break;
            }
            case Geometries::GeometryCylinder: {
                Geometries::Cylinder _S(_Loader.CylinderData.get()[sgm.Idx]);
                _S.Name = "cylinder-"+std::to_string(i);
                ID = AddCylinder(_S);
                break;
            }
            case Geometries::GeometryBox: {
                Geometries::Box _S(_Loader.BoxData.get()[sgm.Idx]);
                _S.Name = "box-"+std::to_string(i);
                ID = AddBox(_S);
                break;
            }
            default: {
                Logger_->Log("Loaded unknown shape type.", 7);
            }
            }
        }

        // Reset and instantiate compartments.
        LIFCCompartments.clear();

        for (size_t i = 0; i < _Loader._SaverInfo.BSSCCompartmentsSize; i++) {
            Compartments::LIFC _C(_Loader.CompartmentData.get()[i]);
            _C.Name = "compartment-"+std::to_string(i);
            ID = AddLIFCCompartment(_C);
        }

        // Reset and instantiate LIFCNeurons.
        Neurons.clear();

        size_t offset = 0;
        for (size_t i = 0; i < _Loader._SaverInfo.NeuronsSize; i++) {
            CoreStructs::LIFCNeuronStruct _N;
            _N.FromFlat((CoreStructs::LIFCNeuronStructFlatHeader*) (_Loader.all_flatdata.get()+offset));
            ID = AddLIFCNeuron(_N);
            offset += _Loader.flatdata_sizes.get()[i];
        }

        // Reset and instantiate receptors.
        LIFCReceptors.clear();
        LIFCReceptorDataVec.clear(); // Abstractions point into LIFCReceptors; rebuilt by AddLIFCReceptor.

        for (size_t i = 0; i < _Loader._SaverInfo.ReceptorsSize; i++) {
            Connections::LIFCReceptor _R(_Loader.ReceptorData.get()[i]);
            _R.Name = "syn-"+std::to_string(i);
            ID = AddLIFCReceptor(_R);
        }

        // Reset and instantiate regions and neural circuits.
        NeuralCircuits.clear();
        Regions.clear();

        offset = 0;
        for (size_t i = 0; i < _Loader._SaverInfo.RegionsSize; i++) {
            BrainRegions::BrainRegion _R(_Loader.RegionData.get()[i]);
            ID = AddRegion(_R);
            NeuralCircuits.at(_R.CircuitID)->FromFlat((CoreStructs::NeuralCircuitStructFlatHeader*) (_Loader.all_circuitdata.get()+offset));
            offset += _Loader.circuitdata_sizes.get()[i];
        }

    } else {
        Loader _Loader(LoadFile, Name, _SaveLoadPrior);
        if (!_Loader.Load()) return false;
        FileNeurons = _Loader._SaverInfo.NeuronsSize;
        FileCompartments = _Loader._SaverInfo.BSSCCompartmentsSize;

        // Reset and instantiate shapes.
        Collection.Geometries.clear();

        int ID;
        for (size_t i = 0; i < _Loader._SaverInfo.SGMapSize; i++) {
            auto& sgm = _Loader.SGMap.get()[i];
            switch (sgm.Type) {
            case Geometries::GeometrySphere: {
                Geometries::Sphere _S(_Loader.SphereData.get()[sgm.Idx]);
                _S.Name = "sphere-"+std::to_string(i);
                ID = AddSphere(_S);
                break;
            }
            case Geometries::GeometryCylinder: {
                Geometries::Cylinder _S(_Loader.CylinderData.get()[sgm.Idx]);
                _S.Name = "cylinder-"+std::to_string(i);
                ID = AddCylinder(_S);
                break;
            }
            case Geometries::GeometryBox: {
                Geometries::Box _S(_Loader.BoxData.get()[sgm.Idx]);
                _S.Name = "box-"+std::to_string(i);
                ID = AddBox(_S);
                break;
            }
            default: {
                Logger_->Log("Loaded unknown shape type.", 7);
            }
            }
        }

        // Reset and instantiate compartments.
        BSCompartments.clear();

        for (size_t i = 0; i < _Loader._SaverInfo.BSSCCompartmentsSize; i++) {
            Compartments::BS _C(_Loader.CompartmentData.get()[i]);
            _C.Name = "compartment-"+std::to_string(i);
            ID = AddSCCompartment(_C, _SaveLoadPrior.SimNeuronClass);
        }

        // Reset and instantiate SCNeurons.
        Neurons.clear();

        size_t offset = 0;
        for (size_t i = 0; i < _Loader._SaverInfo.NeuronsSize; i++) {
            CoreStructs::SCNeuronStruct _N;
            _N.FromFlat((CoreStructs::SCNeuronStructFlatHeader*) (_Loader.all_flatdata.get()+offset));
            ID = AddSCNeuron(_N);
            offset += _Loader.flatdata_sizes.get()[i];
        }

        // Reset and instantiate receptors.
        Receptors.clear();

        for (size_t i = 0; i < _Loader._SaverInfo.ReceptorsSize; i++) {
            Connections::Receptor _R(_Loader.ReceptorData.get()[i]);
            _R.Name = "syn-"+std::to_string(i);
            ID = AddReceptor(_R);
        }

        // Reset and instantiate regions and neural circuits.
        NeuralCircuits.clear();
        Regions.clear();

        offset = 0;
        for (size_t i = 0; i < _Loader._SaverInfo.RegionsSize; i++) {
            BrainRegions::BrainRegion _R(_Loader.RegionData.get()[i]);
            ID = AddRegion(_R);
            NeuralCircuits.at(_R.CircuitID)->FromFlat((CoreStructs::NeuralCircuitStructFlatHeader*) (_Loader.all_circuitdata.get()+offset));
            offset += _Loader.circuitdata_sizes.get()[i];
        }

    }

    // 13.-15. Version 1: neuron records, compartment parents, string table.
    if (FormatVersion >= 1) {
        std::vector<NeuronInfoRecord> Records(FileNeurons);
        LoadFile.read((char*)Records.data(), sizeof(NeuronInfoRecord)*Records.size());
        std::vector<int32_t> Parents(FileCompartments);
        LoadFile.read((char*)Parents.data(), sizeof(int32_t)*Parents.size());
        uint64_t StringsSize = 0;
        LoadFile.read((char*)&StringsSize, sizeof(StringsSize));
        if (!LoadFile.good() || (StringsSize > (uint64_t(1) << 32))) {
            Logger_->Log("Error: Model file is truncated or damaged after the circuits: " + ModelPath, 7);
            return false;
        }
        std::string Strings(StringsSize, '\0');
        LoadFile.read(Strings.data(), StringsSize);
        if (!LoadFile.good()) {
            Logger_->Log("Error: Model file string table is truncated: " + ModelPath, 7);
            return false;
        }
        auto GetString = [&Strings](uint32_t _Offset, uint32_t _Size) -> std::string {
            if ((uint64_t(_Offset) + _Size) > Strings.size()) return std::string();
            return Strings.substr(_Offset, _Size);
        };
        NeuronOrigins.resize(FileNeurons);
        for (size_t i = 0; i < FileNeurons; i++) {
            NeuronOrigins[i].NetmorphIndex = Records[i].NetmorphIndex;
            NeuronOrigins[i].NetmorphLabel = GetString(Records[i].LabelOffset, Records[i].LabelSize);
            NeuronOrigins[i].MorphologicalType = GetString(Records[i].MorphologicalTypeOffset, Records[i].MorphologicalTypeSize);
        }
        CompartmentParentIDs.assign(Parents.begin(), Parents.end());
    }

    Show();
    //InspectSavedModel(Name, _SaveLoadPrior);
    return true;
}

/**
 * We can remove this or put it somewhere else as a stand-alone tool.
 * 
 * This uses a different approach to load a saved model file and to
 * inspect its contents. It is meant as a sanity test.
 */
void Simulation::InspectSavedModel(const std::string& Name, SaveLoadPrior& _SaveLoadPrior) const {
    std::filesystem::path savedmodel = Name;
    size_t fsize = std::filesystem::file_size(savedmodel);
    std::cout << ">-- File size: " << fsize << '\n';
    std::vector<uint8_t> data(fsize); 
    auto LoadFile = std::fstream(Name, std::ios::in | std::ios::binary);
    LoadFile.read((char*)data.data(), fsize);
    LoadFile.close();

    uint8_t* ptr = data.data();
    SaveLoadPrior* slpptr = (SaveLoadPrior*) ptr;
    std::cout << slpptr->str();

    if (slpptr->SimNeuronClass != _SaveLoadPrior.SimNeuronClass) {
        std::cout << ">-- WARNING: SimNeuronClass does not match expected!\n";
    }

    ptr += sizeof(SaveLoadPrior);
    SaverInfo* siptr = (SaverInfo*) ptr;
    std::cout << siptr->str();

    ptr += sizeof(SaverInfo);
    SaverGeometry* sgptr = (SaverGeometry*) ptr;
    std::cout << ">-- Geometry Shapes Map:\n";
    for (size_t i = 0; i < siptr->SGMapSize; i++) std::cout << sgptr[i].str();
    std::cout << '\n';

    ptr += siptr->SGMapSize * sizeof(SaverGeometry);
    Geometries::SphereBase* sbptr = (Geometries::SphereBase*) ptr;
    std::cout << ">-- Sphere Base Data:\n";
    for (size_t i = 0; i < siptr->SphereReferencesSize; i++) std::cout << sbptr[i].str();

    ptr += siptr->SphereReferencesSize * sizeof(Geometries::SphereBase);
    Geometries::CylinderBase* cbptr = (Geometries::CylinderBase*) ptr;
    std::cout << ">-- Cylinder Base Data:\n";
    for (size_t i = 0; i < siptr->CylinderReferencesSize; i++) std::cout << cbptr[i].str();

    ptr += siptr->CylinderReferencesSize * sizeof(Geometries::CylinderBase);
    Geometries::BoxBase* bbptr = (Geometries::BoxBase*) ptr;
    std::cout << ">-- Box Base Data:\n";
    for (size_t i = 0; i < siptr->BoxReferencesSize; i++) std::cout << bbptr[i].str();

    ptr += siptr->BoxReferencesSize * sizeof(Geometries::BoxBase);
    if (slpptr->SimNeuronClass == LIFCNEURONS) {
        Compartments::LIFCBaseData* cpbptr = (Compartments::LIFCBaseData*) ptr;
        std::cout << ">-- LIFC Compartments Base Data:\n";
        for (size_t i = 0; i < siptr->BSSCCompartmentsSize; i++) std::cout << cpbptr[i].str();

        ptr += siptr->BSSCCompartmentsSize * sizeof(Compartments::LIFCBaseData);
        Connections::LIFCReceptorBase* rbptr = (Connections::LIFCReceptorBase*) ptr;
        std::cout << ">-- LIFC Receptors Base Data:\n";
        for (size_t i = 0; i < siptr->ReceptorsSize; i++) std::cout << rbptr[i].str();        

        ptr += siptr->ReceptorsSize * sizeof(Connections::LIFCReceptorBase);
    } else {
        Compartments::BSBaseData* cpbptr = (Compartments::BSBaseData*) ptr;
        std::cout << ">-- Compartments Base Data:\n";
        for (size_t i = 0; i < siptr->BSSCCompartmentsSize; i++) std::cout << cpbptr[i].str();

        ptr += siptr->BSSCCompartmentsSize * sizeof(Compartments::BSBaseData);
        Connections::ReceptorBase* rbptr = (Connections::ReceptorBase*) ptr;
        std::cout << ">-- Receptors Base Data:\n";
        for (size_t i = 0; i < siptr->ReceptorsSize; i++) std::cout << rbptr[i].str();        

        ptr += siptr->ReceptorsSize * sizeof(Connections::ReceptorBase);
    }

    BrainRegions::RegionBase* rgptr = (BrainRegions::RegionBase*) ptr;
    std::cout << ">-- Regions Base Data:\n";
    for (size_t i = 0; i < siptr->RegionsSize; i++) std::cout << rgptr[i].str();

    ptr += siptr->RegionsSize * sizeof(BrainRegions::RegionBase);
    uint32_t* fdsptr = (uint32_t*) ptr;
    std::cout << ">-- SC Neurons Flat Data Sizes:\n";
    for (size_t i = 0; i < siptr->NeuronsSize; i++) std::cout << fdsptr[i] << ' ';
    std::cout << '\n';

    ptr += siptr->NeuronsSize * sizeof(uint32_t);
    uint32_t* cdsptr = (uint32_t*) ptr;
    std::cout << ">-- Neural Circuits Flat Data Sizes:\n";
    for (size_t i = 0; i < siptr->CircuitsSize; i++) std::cout << cdsptr[i] << ' ';
    std::cout << '\n';

    ptr += siptr->CircuitsSize * sizeof(uint32_t);
    if (slpptr->SimNeuronClass == LIFCNEURONS) {
        for (size_t i = 0; i < siptr->NeuronsSize; i++) {
            CoreStructs::LIFCNeuronStructFlatHeader* scfhptr = (CoreStructs::LIFCNeuronStructFlatHeader*) ptr;

            std::cout << ">-- LIFC Neuron Flat Data:\n";
            std::cout << scfhptr->str();
            std::cout << scfhptr->name_str();
            std::cout << scfhptr->scid_str();
            std::cout << scfhptr->dcid_str();
            std::cout << scfhptr->acid_str();

            ptr += scfhptr->FlatBufSize;
        }        

    } else {
        for (size_t i = 0; i < siptr->NeuronsSize; i++) {
            CoreStructs::SCNeuronStructFlatHeader* scfhptr = (CoreStructs::SCNeuronStructFlatHeader*) ptr;

            std::cout << ">-- SC Neuron Flat Data:\n";
            std::cout << scfhptr->str();
            std::cout << scfhptr->name_str();
            std::cout << scfhptr->scid_str();
            std::cout << scfhptr->dcid_str();
            std::cout << scfhptr->acid_str();

            ptr += scfhptr->FlatBufSize;
        }        
    }

    for (size_t i = 0; i < siptr->CircuitsSize; i++) {
        CoreStructs::NeuralCircuitStructFlatHeader* ncfhptr = (CoreStructs::NeuralCircuitStructFlatHeader*) ptr;

        std::cout << ">-- Neural Circuit Flat Data:\n";
        std::cout << ncfhptr->str();
        std::cout << ncfhptr->nid_str();

        ptr += ncfhptr->FlatBufSize;
    }

}

size_t Simulation::GetNumCompartments() {
    if (SimNeuronClass == LIFCNEURONS) return LIFCCompartments.size();
    return BSCompartments.size();
}

// This can be static_cast<Compartments::LIFC> or static_cast<Compartments::BS> if valid.
Compartments::Compartment* Simulation::GetCompartmentByIdx(size_t Idx) {
    if (SimNeuronClass == LIFCNEURONS) {
        if (Idx >= LIFCCompartments.size()) return nullptr;
        return &(LIFCCompartments.at(Idx));
    } else {
        if (Idx >= BSCompartments.size()) return nullptr;
        return &(BSCompartments.at(Idx));
    }
}

size_t Simulation::GetNumReceptors() {
    if (SimNeuronClass == LIFCNEURONS) return LIFCReceptors.size();
    return Receptors.size();
}

// This can be static_cast<Connections::LIFCReceptor> or static_cast<Connections::Receptor> if valid.
Connections::ReceptorCommonBase* Simulation::GetReceptorByIdx(size_t Idx) {
    if (SimNeuronClass == LIFCNEURONS) {
        if (Idx >= LIFCReceptors.size()) return nullptr;
        return LIFCReceptors.at(Idx).get();
    } else {
        if (Idx >= Receptors.size()) return nullptr;
        return Receptors.at(Idx).get();
    }
}

size_t Simulation::GetTotalNumberOfNeurons() {
    return Neurons.size();
    // size_t long num_neurons = 0;
    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     num_neurons += circuit->GetNumberOfNeurons();
    // }
    // return num_neurons;
}

std::vector<std::shared_ptr<CoreStructs::Neuron>> Simulation::GetAllNeurons() {
    std::vector<std::shared_ptr<CoreStructs::Neuron>> allNeurons{};
    for (auto & neuron : Neurons) {
        allNeurons.emplace_back(neuron);
    }
    return allNeurons;

    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     auto neurons = circuit->GetNeurons();
    //     for (auto neuron : neurons)
    //         allNeurons.emplace_back(neuron);
    // }
    // return allNeurons;
};

std::vector<size_t> Simulation::GetAllNeuronIDs() {
    std::vector<size_t> allNeuronIDs{};
    for (auto & neuron : Neurons) {
        allNeuronIDs.emplace_back(neuron->ID);
    }
    return allNeuronIDs;

    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     auto neurons = circuit->GetNeurons();
    //     for (auto neuron : neurons)
    //         allNeuronIDs.emplace_back(neuron->ID);
    // }
    // return allNeuronIDs;
};

std::vector<std::shared_ptr<CoreStructs::Neuron>>
Simulation::GetNeuronsByIDs(std::vector<size_t> IDList) {
    std::vector<std::shared_ptr<CoreStructs::Neuron>> foundNeurons{};
    for (auto & neuron_id : IDList) {
        if (neuron_id < Neurons.size()) {
            foundNeurons.emplace_back(Neurons.at(neuron_id));
        }
    }
    return foundNeurons;

    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     auto neurons = circuit->GetNeuronsByIDs(IDList);
    //     for (auto neuron : neurons)
    //         foundNeurons.emplace_back(neuron);
    // }
    // return foundNeurons;
};

Geometries::Vec3D Simulation::GetGeoCenter() const {
    Geometries::Vec3D geoCenter_um{};
    // size_t numCells = 0;

    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     auto circuitPtr = std::dynamic_pointer_cast<BG::NES::Simulator::BallAndStick::BSAlignedNC>(circuit);
    //     assert(circuitPtr);

    //     auto circuitCellCenters = circuitPtr->GetCellCenters();

    //     for (auto cellCenter : circuitCellCenters) geoCenter_um = geoCenter_um + cellCenter;
    //     numCells += circuitCellCenters.size();
    // }
    // geoCenter_um = geoCenter_um / static_cast<double>(numCells);

    for (const auto & neuron : Neurons) {
        geoCenter_um = geoCenter_um + neuron->GetCellCenter();
    }
    geoCenter_um = geoCenter_um / float(Neurons.size());

    return geoCenter_um;
};

/**
 * Update the abstract strength of a connection between a specific
 * presynaptic neuron and postsynaptic neuron pair.
 * This is a short-hand method. All the receptors involved in
 * transmission between that pair are collected, for all but
 * one the conductance is set to 0. The remaining receptor
 * conductance is used to express the new strength.
 */
bool Simulation::UpdatePrePostStrength(int PresynapticID, int PostsynapticID, float NewConductance_nS, int NT) {
    if (PostsynapticID >= Neurons.size()) return false;

    CoreStructs::Neuron* PostsynapticPtr = Neurons.at(PostsynapticID).get();
    if (PostsynapticPtr->Class_<CoreStructs::_BSNeuron) return false;

    if (SimNeuronClass == LIFCNEURONS) {
        return static_cast<LIFCNeuron*>(PostsynapticPtr)->UpdatePrePostStrength(PresynapticID, NewConductance_nS, NT);
    } else {
        if (NT >= 0) return false; // Per-receptor-type update is only available for LIFC neurons.
        return static_cast<BallAndStick::BSNeuron*>(PostsynapticPtr)->UpdatePrePostStrength(PresynapticID, NewConductance_nS);
    }
}

/**
 * This is particularly useful for clearing all effective connection
 * strengths before setting specific ones.
 */
void Simulation::UpdateAllStrength(float NewConductance_nS, int NT) {
    for (int PostSynIdx = 0; PostSynIdx < Neurons.size(); PostSynIdx++) {
        for (int PreSynIdx = 0; PreSynIdx < Neurons.size(); PreSynIdx++) {
            UpdatePrePostStrength(PreSynIdx, PostSynIdx, NewConductance_nS, NT);
        }
    }
}

bool Simulation::UpdateBatchPrePostStrength(const std::vector<int>& PresynapticIDVec, const std::vector<int>& PostsynapticIDVec, const std::vector<float>& NewConductance_nSVec, const std::vector<int>& NeurotransmitterVec) {
    if ((PresynapticIDVec.size()!=PostsynapticIDVec.size()) || (PresynapticIDVec.size()!=NewConductance_nSVec.size())) return false;
    if ((!NeurotransmitterVec.empty()) && (NeurotransmitterVec.size()!=PresynapticIDVec.size())) return false;

    for (size_t Idx = 0; Idx < PresynapticIDVec.size(); Idx++) {
        int NT = NeurotransmitterVec.empty() ? -1 : NeurotransmitterVec.at(Idx);
        if (!UpdatePrePostStrength(PresynapticIDVec.at(Idx), PostsynapticIDVec.at(Idx), NewConductance_nSVec.at(Idx), NT)) return false;
    }

    return true;
}

// *** THIS IS NOT USED BY THE API CALL
void Simulation::AttachDirectStim(
    std::vector<std::tuple<float, size_t>> listOfStims) {

    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     auto circuitPtr =
    //         std::dynamic_pointer_cast<BallAndStick::BSAlignedNC>(circuit);
    //     assert(circuitPtr);
    //     circuitPtr->AttachDirectStim(listOfStims);
    // }
}

// *** THIS IS NOT USED BY THE API CALL
void Simulation::SetSpontaneousActivity(
    std::vector<std::tuple<float, float, size_t>> spontSpikeSettings) {
    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     auto circuitPtr = std::dynamic_pointer_cast<
    //         BG::NES::Simulator::BallAndStick::BSAlignedNC>(circuit);
    //     assert(circuitPtr);
    //     circuitPtr->SetSpontaneousActivity(spontSpikeSettings);
    // }
};

unsigned long Simulation::TotalSpikes() const {
    unsigned long NumSpikes = 0;
    for (auto & neuron_ptr : this->Neurons) {
        NumSpikes += neuron_ptr->NumSpikes();
    }
    return NumSpikes;
}

//! Record all dynamically calculated values for a maximum of tMax_ms
//! milliseconds. Setting t_max_ms=0 effectively turns off recording.
//! Setting t_max_ms to -1 means record forever.
void Simulation::SetRecordAll(float tMax_ms) {
    assert(tMax_ms == _RECORD_FOREVER_TMAX_MS || tMax_ms >= 0.0);

    bool recordingWasOff = this->MaxRecordTime_ms == 0.0;

    this->MaxRecordTime_ms = tMax_ms;
    if (this->MaxRecordTime_ms != 0) {
        if (!recordingWasOff) this->StartRecordTime_ms = this->T_ms;
    }
};

bool Simulation::IsRecording() const {
    if (this->MaxRecordTime_ms < 0) return true;

    return this->T_ms < (this->StartRecordTime_ms + this->MaxRecordTime_ms);
};

// *** THIS IS NOT USED BY THE API CALL
std::unordered_map<std::string, CoreStructs::CircuitRecording> Simulation::GetRecording() {
    std::unordered_map<std::string, CoreStructs::CircuitRecording> recording;
    // for (auto &[circuitID, circuit] : this->NeuralCircuits) {
    //     auto circuitPtr = std::dynamic_pointer_cast<BallAndStick::BSAlignedNC>(circuit);
    //     assert(circuitPtr);
    //     recording[circuitID] = circuitPtr->GetRecording();
    // }

    return recording;
};

nlohmann::json Simulation::GetSpikeTimesJSON() const {
    return GetSpikeTimesJSON(std::numeric_limits<float>::lowest());
}

nlohmann::json Simulation::GetSpikeTimesJSON(float SinceTime_ms, const std::vector<int>* NeuronIDs) const {
    nlohmann::json spiketimes; // null when there are no neurons, as before

    if (NeuronIDs == nullptr) {
        for (const auto & neuron_ptr : this->Neurons) {
            assert(neuron_ptr);
            spiketimes[std::to_string(neuron_ptr->ID)] = neuron_ptr->GetSpikeTimesJSON(SinceTime_ms);
        }
    } else {
        spiketimes = nlohmann::json::object(); // an ID filter always yields an object
        std::unordered_set<int> requestedIDs(NeuronIDs->begin(), NeuronIDs->end());
        for (const auto & neuron_ptr : this->Neurons) {
            assert(neuron_ptr);
            if (requestedIDs.count(neuron_ptr->ID) == 0) continue;
            spiketimes[std::to_string(neuron_ptr->ID)] = neuron_ptr->GetSpikeTimesJSON(SinceTime_ms);
        }
    }

    return spiketimes;
}

nlohmann::json Simulation::GetRecordingJSON() const {
    nlohmann::json recording;

    recording["t_ms"] = nlohmann::json(this->TRecorded_ms);

    // *** The by-neural-circuit version is presently not being used.
    // if (!this->NeuralCircuits.empty()) {
    //     // If there are circuits then obtain the recording from each circuit.
    //     recording["circuits"] = nlohmann::json::object(); // = {}
    //     nlohmann::json & circuit_recordings = recording.at("circuits");
    //     for (const auto &[circuitID, circuit_ptr] : this->NeuralCircuits) {
    //         assert(circuit_ptr);
    //         circuit_recordings[circuitID] = circuit_ptr->GetRecordingJSON();
    //     }

    // } else {
        // Otherwise, obtain recordings directly from the list of neurons.
        recording["neurons"] = nlohmann::json::object(); // = {}
        nlohmann::json & neuron_recordings = recording.at("neurons");
        for (const auto & neuron_ptr : this->Neurons) {
            assert(neuron_ptr);
            neuron_recordings[std::to_string(neuron_ptr->ID)] = neuron_ptr->GetRecordingJSON();
        }

    // }
    
    return recording;
}

nlohmann::json Simulation::GetCaImagingVoxelsJSON() {
    nlohmann::json voxels;
    return voxels;
}

void Simulation::CalciumImagingRecordAposteriori() {

}

void Simulation::SetRecordInstruments(float tMax_ms) {
    assert(tMax_ms == _RECORD_FOREVER_TMAX_MS || tMax_ms >= 0.0);

    bool recordingWasOff = this->InstrumentsMaxRecordTime_ms == 0.0;

    this->InstrumentsMaxRecordTime_ms = tMax_ms;
    if (this->InstrumentsMaxRecordTime_ms != 0) {
        if (!recordingWasOff) this->InstrumentsStartRecordTime_ms = this->T_ms;
    }
}

bool Simulation::InstrumentsAreRecording() const {
    if (InstrumentsMaxRecordTime_ms < 0 ) return true; // -1 means record forever
    return T_ms < (InstrumentsStartRecordTime_ms + InstrumentsMaxRecordTime_ms);
}

nlohmann::json Simulation::GetInstrumentsRecordingJSON() const {
    nlohmann::json recording;

    recording["t_ms"] = nlohmann::json(this->TInstruments_ms);

    // Virtual experimental functional data from recording electrodes
    if (!RecordingElectrodes.empty()) {
        recording["Electrodes"] = nlohmann::json::object();
        for (const auto & Electrode : RecordingElectrodes) {
            recording["Electrodes"][Electrode->Name] = Electrode->GetRecordingJSON();
        }
    }

    // God's eye functional data about neuron calcium concentrations
    if (CaData_->State_ != BG::NES::VSDA::Calcium::CA_NOT_INITIALIZED) {
        recording["Calcium"] = nlohmann::json::object();
        recording["Calcium"]["Ca_t_ms"] = CaData_->CaImaging.TRecorded_ms;
        if (CaData_->Params_.FlourescingNeuronIDs_.empty()) {
            // All neurons fluoresce.
            for (auto & neuron_ptr : Neurons) {
                BallAndStick::BSNeuron* bsneuron_ptr = static_cast<BallAndStick::BSNeuron*>(neuron_ptr.get());
                recording["Calcium"][std::to_string(bsneuron_ptr->ID)] = bsneuron_ptr->CaSamples;
            }

        } else {
            // For specified fluorescing neurons set.
            for (auto & neuron_id : CaData_->Params_.FlourescingNeuronIDs_) if (neuron_id < Neurons.size()) {
                BallAndStick::BSNeuron* bsneuron_ptr = static_cast<BallAndStick::BSNeuron*>(Neurons.at(neuron_id).get());
                recording["Calcium"][std::to_string(bsneuron_ptr->ID)] = bsneuron_ptr->CaSamples;
            }
        }
    }
    
    return recording;
}

nlohmann::json Simulation::GetSomaPositionsJSON() const {
    nlohmann::json somapositions;
    somapositions["SomaCenters"] = nlohmann::json::array();
    nlohmann::json& positionslist(somapositions["SomaCenters"]);
    somapositions["SomaTypes"] = nlohmann::json::array();
    nlohmann::json& typeslist(somapositions["SomaTypes"]);
    somapositions["SomaRadius"] = nlohmann::json::array();
    nlohmann::json& radiuslist(somapositions["SomaRadius"]);

    for (auto& neuron_ptr : Neurons) {
        nlohmann::json vec(nlohmann::json::value_t::array);
        for (auto & element : neuron_ptr->GetCellCenter().AsFloatVector()) {
            vec.push_back(element);
        }
        positionslist.push_back(vec);
        typeslist.push_back(int(neuron_ptr->Type_));
        radiuslist.push_back(neuron_ptr->GetSomaRadius());
    }

    return somapositions;
}

nlohmann::json Simulation::GetConnectomeJSON() const {
    nlohmann::json connectome;
    connectome["ConnectionTargets"] = nlohmann::json::array();
    nlohmann::json& targetslist(connectome["ConnectionTargets"]);
    connectome["ConnectionTypes"] = nlohmann::json::array();
    nlohmann::json& typeslist(connectome["ConnectionTypes"]);
    connectome["ConnectionWeights"] = nlohmann::json::array();
    nlohmann::json& weightslist(connectome["ConnectionWeights"]);
    if (SimNeuronClass == LIFCNEURONS) {
        connectome["ConnectionGPeakSum"] = nlohmann::json::array();
        nlohmann::json& gpeaksumlist(connectome["ConnectionGPeakSum"]);
        connectome["NumReceptors"] = nlohmann::json::array();
        nlohmann::json& numreceptorslist(connectome["NumReceptors"]);
        for (auto& neuron_ptr : Neurons) {
            nlohmann::json targetvec(nlohmann::json::value_t::array);
            nlohmann::json typevec(nlohmann::json::value_t::array);
            nlohmann::json weightvec(nlohmann::json::value_t::array);
            nlohmann::json gpeaksumvec(nlohmann::json::value_t::array);
            nlohmann::json numreceptorsvec(nlohmann::json::value_t::array);
            static_cast<LIFCNeuron*>(neuron_ptr.get())->GetConnectomeTargetsJSON(targetvec, typevec, weightvec, gpeaksumvec, numreceptorsvec);
            targetslist.push_back(targetvec);
            typeslist.push_back(typevec);
            weightslist.push_back(weightvec);
            gpeaksumlist.push_back(gpeaksumvec);
            numreceptorslist.push_back(numreceptorsvec);
        } 
    } else {
        for (auto& neuron_ptr : Neurons) {
            nlohmann::json targetvec(nlohmann::json::value_t::array);
            nlohmann::json typevec(nlohmann::json::value_t::array);
            nlohmann::json weightvec(nlohmann::json::value_t::array);
            static_cast<BallAndStick::BSNeuron*>(neuron_ptr.get())->GetConnectomeTargetsJSON(targetvec, typevec, weightvec);
            targetslist.push_back(targetvec);
            typeslist.push_back(typevec);
            weightslist.push_back(weightvec);
        }        
    }

    return connectome;
}

/**
 * Count the number of receptors involved in a connection
 * between a pair of presynaptic neuron and postsynaptic neuron.
 * If the NonZero flag is set then only receptors with non-zero
 * conductance are included, i.e. are considered active receptors.
 */
size_t Simulation::GetAbstractConnection(int PreSynID, int PostSynID, bool NonZero) const {
    if (PostSynID >= Neurons.size()) return 0;

    CoreStructs::Neuron* PostsynapticPtr = Neurons.at(PostSynID).get();
    if (PostsynapticPtr->Class_<CoreStructs::_BSNeuron) return 0;

    if (SimNeuronClass == LIFCNEURONS) {
        return static_cast<LIFCNeuron*>(PostsynapticPtr)->GetAbstractConnection(PreSynID, NonZero);
    } else {
        return static_cast<BallAndStick::BSNeuron*>(PostsynapticPtr)->GetAbstractConnection(PreSynID, NonZero);
    }
}

/**
 * Loop through all possible combinations of presynaptic and
 * postsynaptic neurons and count the number of receptors involved
 * in connections between each pair.
 * Note that the columns are presynaptic indices while the rows are
 * postsynaptic indices.
 * If the NonZero flag is set then only receptors with non-zero
 * conductance are included, i.e. are considered active receptors.
 */
std::vector<std::vector<size_t>> Simulation::GetAbstractConnectome(bool NonZero) const {
    std::vector<std::vector<size_t>> PrePostReceptorCounts(
        Neurons.size(),
        std::vector<size_t>(Neurons.size(), 0));
    for (int PostSynIdx = 0; PostSynIdx < Neurons.size(); PostSynIdx++) {
        for (int PreSynIdx = 0; PreSynIdx < Neurons.size(); PreSynIdx++) {
            size_t NumReceptors = GetAbstractConnection(PreSynIdx, PostSynIdx, NonZero);
            PrePostReceptorCounts[PostSynIdx][PreSynIdx] = NumReceptors;
        }
    }
    return PrePostReceptorCounts;
}

/**
 * Convert abstract connectome information into JSON for delivery
 * via API.
 * Here, the minor index is the postsynaptic index and the major
 * index is the presynaptic index: data[PreSynIdx][PostSynIdx].
 */
nlohmann::json Simulation::GetAbstractConnectomeJSON(bool Sparse, bool NonZero) const {
    auto PrePostReceptorCounts = GetAbstractConnectome(NonZero);
    nlohmann::json connectome;
    connectome["PrePostNumReceptors"] = nlohmann::json::array();
    nlohmann::json& reccntlist(connectome["PrePostNumReceptors"]);
    connectome["Regions"] = nlohmann::json::object();
    nlohmann::json& regiondict(connectome["Regions"]);
    connectome["Types"] = nlohmann::json::array();
    nlohmann::json& typeslist(connectome["Types"]);

    for (size_t PreSynIdx = 0; PreSynIdx<PrePostReceptorCounts.size(); PreSynIdx++) {
        nlohmann::json frompresynreccntvec(nlohmann::json::value_t::array);
        for (size_t PostSynIdx = 0; PostSynIdx<PrePostReceptorCounts.size(); PostSynIdx++) {

            size_t ReceptorCount = PrePostReceptorCounts[PostSynIdx][PreSynIdx];

            if (Sparse) {

                if (ReceptorCount>0) {
                    nlohmann::json connectiondata(nlohmann::json::value_t::array);
                    connectiondata.push_back(PreSynIdx);
                    connectiondata.push_back(PostSynIdx);
                    connectiondata.push_back(ReceptorCount);
                    reccntlist.push_back(connectiondata);
                }

            } else {

                frompresynreccntvec.push_back(ReceptorCount);
            }

        }
        if (!Sparse) reccntlist.push_back(frompresynreccntvec);
    }

    for (auto& RegionPtr : Regions) {
        regiondict[RegionPtr->Name()] = nlohmann::json::array();
        int CircuitID = RegionPtr->CircuitID;
        //auto CircuitPtr = NeuralCircuits.at(CircuitID);
        for (auto& NeuronID : NeuralCircuits.at(CircuitID)->NeuronIDs) {
            regiondict[RegionPtr->Name()].push_back(NeuronID);
        }
    }

    for (auto& NeuronPtr : Neurons) {
        typeslist.push_back(NeuronPtr->Type_);
    }

    return connectome;
}

enum sim_methods {
    simmethod_list_of_neurons,
    simmethod_circuits,
    NUMsimmethods,
};

void Simulation::RunFor(float tRun_ms) {
    assert(Logger_ != nullptr);
    
    if (!(tRun_ms >= 0.0))
        return;

    float tEnd_ms = this->T_ms + tRun_ms;

    Logger_->Log("Simulation run includes:", 3);
    Logger_->Log(std::to_string(NeuralCircuits.size())+" circuits with a total of", 3);
    Logger_->Log(std::to_string(Neurons.size())+" neurons drafted in Neurons vector and a total of", 3);
    Logger_->Log(std::to_string(GetTotalNumberOfNeurons())+" neurons residing in defined circuits and a total of", 3);
    Logger_->Log(std::to_string(GetNumCompartments())+" compartments and", 3);
    Logger_->Log(std::to_string(GetNumReceptors())+" receptors.", 3);
    if (SimNeuronClass == LIFCNEURONS) {
        Logger_->Log(std::to_string(LIFCReceptorDataVec.size())+" abstracted functional receptors.", 3);
    }

    // *** TODO: add making circuits and brain regions
    //           to be able to use the other method

    // *** TODO: obtain this from an API call...
    sim_methods simmethod = simmethod_list_of_neurons;

    // STDP in "Nearest" mode runs after all neurons were updated in a step,
    // so that the order of neurons does not matter. When it starts (STDP
    // turned on, or a switch to Nearest), spikes from before are skipped:
    // activity while STDP was off never changes weights.
    const bool NearestSTDP = STDP && (STDPMode == STDP_NEAREST) && (SimNeuronClass == LIFCNEURONS);
    if (NearestSTDP && !STDPNearestCaughtUp) {
        for (auto & RData : LIFCReceptorDataVec) {
            RData->STDP_Skip(this->T_ms);
        }
    }
    STDPNearestCaughtUp = NearestSTDP;

    unsigned long num_updates_called = 0;
    while (this->T_ms < tEnd_ms) {

        // Track time-points for God's eye recording
        bool recording = this->IsRecording();
        if (recording) {
            //std::cout << 'R'; std::cout.flush();
            this->TRecorded_ms.emplace_back(this->T_ms);
        }

        // Call update in circuits (neurons, etc)
        switch (simmethod) {
            case simmethod_circuits: // *** For now, use the same method
            case simmethod_list_of_neurons: {
                //std::cout << "DEBUG --> "; std::cout.flush();
                for (auto & neuron_ptr : this->Neurons) {
                    if (neuron_ptr) {
                        //std::cout << "."; std::cout.flush();
                        neuron_ptr->Update(this->T_ms, recording);
                        num_updates_called++;
                    }
                }
                //std::cout << '\n'; std::cout.flush();
                break;
            }
            // case simmethod_circuits: {
            //     for (auto &[circuitID, circuit] : this->NeuralCircuits) {
            //         auto circuitPtr = std::dynamic_pointer_cast<BallAndStick::BSAlignedNC>(circuit);
            //         assert(circuitPtr);
            //         circuitPtr->Update(this->T_ms, recording);
            //         num_updates_called++;
            //     }
            //     break;
            // }
        }

        if (NearestSTDP) {
            for (auto & RData : LIFCReceptorDataVec) {
                RData->STDP_Step(this->T_ms, true);
            }
        }

        // Carry out simulated instrument recordings
        if (InstrumentsAreRecording()) {
            this->TInstruments_ms.emplace_back(this->T_ms);

            // Electrodes
            for (auto & Electrode : RecordingElectrodes) {
                Electrode->Record(this->T_ms);
            }

            // Calcium Imaging
            if (CaData_->State_ != BG::NES::VSDA::Calcium::CA_NOT_INITIALIZED) {
                CaData_->CaImaging.Record(this->T_ms, this, CaData_->Params_); // flatten this later please
            }
        }

        this->T_ms += this->Dt_ms;
    }
    Logger_->Log("Number of top-level Update() calls: "+std::to_string(num_updates_called), 3);
    Logger_->Log("Total number of spikes on all neurons: "+std::to_string(TotalSpikes()), 3);
};

/**
 * Text overview of the state of the current simulation.
 */
void Simulation::Show() {
    std::string simreport("Simulation ID="+std::to_string(ID)+" Name="+Name+" Status Report:\n");
    simreport += "\nSimNeuronClass: "+std::to_string(SimNeuronClass);
    simreport += "\nNumber of neurons: "+std::to_string(Neurons.size());
    simreport += "\nNumber of compartments: "+std::to_string(GetNumCompartments());
    simreport += "\nNumber of geometric shapes: "+std::to_string(Collection.Geometries.size());
    simreport += "\n\nLocations of neuron somas:\n";
    for (auto& nptr : Neurons) {
        auto& ref = nptr->GetCellCenter();
        simreport += ref.str() + '\n';
    }
    Logger_->Log(simreport, 3);
    return;
};

Compartments::BS * Simulation::FindBSCompartmentByID(int CompartmentID) {
    if (CompartmentID >= BSCompartments.size()) {
        return nullptr;
    }

    return &(BSCompartments.at(CompartmentID));
}

CoreStructs::Neuron * Simulation::FindNeuronByCompartment(int CompartmentID) const {
    auto it = NeuronByCompartment.find(CompartmentID);
    if (it == NeuronByCompartment.end()) {
        return nullptr;
    }
    int neuron_id = it->second;
    if ((neuron_id < 0) || (neuron_id >= Neurons.size())) {
        return nullptr;
    }
    return Neurons.at(neuron_id).get();
}

int Simulation::GetNeuronIndexByCompartment(int CompartmentID) const {
    auto it = NeuronByCompartment.find(CompartmentID);
    if (it == NeuronByCompartment.end()) {
        return -1;
    }
    int neuron_id = it->second;
    if ((neuron_id < 0) || (neuron_id >= Neurons.size())) {
        return -1;
    }
    return neuron_id;
}


Geometries::Geometry* Simulation::FindShapeByID(int ShapeID) {
    if (ShapeID >= Collection.Size()) {
        return nullptr;
    }

    return Collection.GetGeometry(ShapeID);
}

// std::string Simulation::WrapAsNESRequest(const std::string & ReqFunc, const std::string & _RequestJSON) {
//     std::string wrapped("[ { \"ReqID\": ");
//     wrapped += std::to_string(StoredReqID) + ", \"";
//     wrapped += ReqFunc +"\": ";
//     wrapped += _RequestJSON + " } ]";
//     StoredReqID++;
//     return wrapped;
// }

std::string Simulation::WrapAsNESRequest( const std::string & _RequestJSON, const std::string & _Route) {
    std::string wrapped("{ \"ReqID\": ");
    wrapped += std::to_string(StoredReqID) + ", \"";
    wrapped += _Route + "\": ";
    wrapped += _RequestJSON + " }";
    StoredReqID++;
    return wrapped;
}

// void Simulation::StoreRequestHandled(const std::string & ReqFunc, const std::string & _Route, const std::string & _RequestJSON) {
//     if (_Route.empty()) {
//         // Store it as an NESRequest instead:
//         StoredRequests.emplace_back("NES", WrapAsNESRequest(ReqFunc, _RequestJSON));

//     } else {
//         StoredRequests.emplace_back(_Route, _RequestJSON);
//     }
//     //Logger_->Log("DEBUGGING --> Number of stored requests: "+std::to_string(StoredRequests.size()), 1);
// }

void Simulation::StoreRequestHandled(const std::string & _Route, const std::string & _RequestJSON) {
    // We store everything as a Request within a NESRequest block:
    StoredRequests.emplace_back(_Route, WrapAsNESRequest(_RequestJSON, _Route));
}

std::string Simulation::StoredRequestsToString() const {
    std::stringstream ss;
    for (const auto & storedreq: StoredRequests) {
        ss << storedreq.Str() << '\n';
    }
    return ss.str();
}

std::string Simulation::StoredRequestsToNESRequestArray() const {
    std::stringstream ss;
    ss << "[\n";
    for (size_t i = 0; i < StoredRequests.size(); i++) {
        ss << StoredRequests.at(i).RequestJSON;
        if (i == (StoredRequests.size()-1)) {
            ss << '\n';
        } else {
            ss << ",\n";
        }
    }
    ss << "]\n";
    return ss.str();
}

bool MkDirRecursive(std::string const & dirName, std::error_code & err, bool must_be_new = false) {
    err.clear();
    if (!std::filesystem::create_directories(dirName, err)) {
        if (std::filesystem::exists(dirName)) {
            // The folder already exists:
            if (must_be_new) {
                return false;
            }
            err.clear();
            BG::NES::Util::Storage::ApplyWorldRwx(dirName);
            return true;    
        }
        return false;
    }
    BG::NES::Util::Storage::ApplyWorldRwx(dirName);
    return true;
}

std::string TimeStamp() {
    std::stringstream ss;
    std::time_t t = std::time(nullptr);
    ss << std::put_time(std::localtime(&t), "%F_%T");
    return ss.str();
}

std::string Simulation::StoredRequestsSave() const {
    // Make sure the directory exists under the owner's shared root with ACLs.
    std::error_code err;
    std::string SaveDir = Util::Storage::CreateDirectories(OwnerUsername, "SavedSimulations/", err);
    if (SaveDir.empty()) {
        return "";
    }

    // Make unique filename.
    std::string FileName = TimeStamp()+'-';
    if (Name.empty()) {
        FileName += "UnNamed";
    } else {
        FileName += Name;
    }

    std::ofstream SaveFile(ResolvePath("SavedSimulations/" + FileName + ".NES"));
    if (!SaveFile.is_open()) {
        return "";
    }
    SaveFile << StoredRequestsToNESRequestArray();
    SaveFile.close();

    return FileName;
}

}; // namespace Simulator
}; // namespace NES
}; // namespace BG
