//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Records written to and read from saved model files
    (Simulation/Model/Save, Simulation/Model/Load) that are not simulation
    structs themselves. See Docs/SaveModel.md for the byte layout.
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace BG {
namespace NES {
namespace Simulator {

//! Current version of the saved model format. Version 0 files have no
//! header: they start with SaveLoadPrior (the neuron class as a 4-byte int).
constexpr uint32_t ModelFileVersion = 1;

//! "NESM" as the first four bytes of a file of version 1 or later.
constexpr char ModelFileMagic[4] = {'N', 'E', 'S', 'M'};

//! Flags in ModelFileHeader::Flags.
constexpr uint32_t ModelFileFlagGroupedReceptors = 1u << 0; // LIFC: receptors were grouped (LIFCAbstractedFunctional) when saved

//! Starts a model file of version 1 or later (replaces SaveLoadPrior).
struct ModelFileHeader {
    char Magic[4] = {ModelFileMagic[0], ModelFileMagic[1], ModelFileMagic[2], ModelFileMagic[3]};
    uint32_t Version = ModelFileVersion;
    uint32_t HeaderSize = sizeof(ModelFileHeader); // A reader skips header fields it does not know.
    int32_t SimNeuronClass = 0;                    // SimulationNeuronClass
    uint32_t Flags = 0;
    uint32_t Reserved = 0;
};

//! Counts of the sections that follow the header (unchanged from version 0).
struct SaverInfo {
    size_t SGMapSize = 0;
    size_t SphereReferencesSize = 0;
    size_t CylinderReferencesSize = 0;
    size_t BoxReferencesSize = 0;
    size_t BSSCCompartmentsSize = 0; // BS/SC or LIFC compartments, by neuron class
    size_t ReceptorsSize = 0;
    size_t NeuronsSize = 0;
    size_t RegionsSize = 0;
    size_t CircuitsSize = 0;

    std::string str() const;
};

//! Shape list entry: which type-specific list holds shape i.
struct SaverGeometry {
    int32_t Type = 0;   // Geometries::GeometryShapeEnum: sphere, cylinder or box
    size_t Idx = 0;     // Index within the type-specific list
    SaverGeometry() {}
    SaverGeometry(int32_t _Type, size_t _Idx): Type(_Type), Idx(_Idx) {}

    std::string str() const;
};

//! Version 1: one record per neuron, in neuron ID order. Strings are
//! (offset, size) pairs into the string table at the end of the file.
struct NeuronInfoRecord {
    int32_t NetmorphIndex = -1;   // Row in Netmorph's .neurons list (-1: not built by Netmorph)
    int32_t RegionID = -1;        // First NES region whose circuit lists the neuron (-1: none)
    uint32_t LabelOffset = 0;     // Netmorph label (the neuron's address in that run)
    uint32_t LabelSize = 0;
    uint32_t MorphologicalTypeOffset = 0; // Netmorph neuron type, e.g. "principal", "interneuron"
    uint32_t MorphologicalTypeSize = 0;
};

//! Where a neuron came from, kept by the simulation (index = neuron ID)
//! and saved in NeuronInfoRecord.
struct NeuronOrigin {
    int NetmorphIndex = -1;
    std::string NetmorphLabel;
    std::string MorphologicalType;
};

} // namespace Simulator
} // namespace NES
} // namespace BG
