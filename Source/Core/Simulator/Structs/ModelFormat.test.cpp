//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Saved model files are raw dumps of these structs, so their
                 sizes and field offsets are the file format (Docs/SaveModel.md,
                 x86-64). This test fails when a change to a struct would
                 silently change the format: then raise ModelFileVersion,
                 update Docs/SaveModel.md and the numbers here, and update
                 the readers that it lists: the realism tester's io_nes.py
                 and BrainGenix-NetworkViewer's nes_model.py.
    Date Created: 2026-12-16
*/

#include <cstddef>

#include <gtest/gtest.h>

#include <Simulator/Structs/Simulation.h>
#include <Simulator/Structs/ModelFile.h>
#include <Simulator/Geometries/Sphere.h>
#include <Simulator/Geometries/Cylinder.h>
#include <Simulator/Geometries/Box.h>

// offsetof on the geometry structs (which have a vtable pointer) is
// conditionally supported; GCC and Clang give the layout used in the files.
#pragma GCC diagnostic ignored "-Winvalid-offsetof"

using namespace BG::NES::Simulator;

TEST(ModelFormat, test_HeaderAndSectionRecordSizes) {
    EXPECT_EQ(sizeof(SaveLoadPrior), 4u);      // version 0 file start
    EXPECT_EQ(sizeof(ModelFileHeader), 24u);   // version 1 file start
    EXPECT_EQ(offsetof(ModelFileHeader, Version), 4u);
    EXPECT_EQ(offsetof(ModelFileHeader, HeaderSize), 8u);
    EXPECT_EQ(offsetof(ModelFileHeader, SimNeuronClass), 12u);
    EXPECT_EQ(offsetof(ModelFileHeader, Flags), 16u);
    EXPECT_EQ(sizeof(SaverInfo), 72u);         // 9 x size_t
    EXPECT_EQ(sizeof(SaverGeometry), 16u);
    EXPECT_EQ(offsetof(SaverGeometry, Idx), 8u);
    EXPECT_EQ(sizeof(NeuronInfoRecord), 24u);
    EXPECT_EQ(offsetof(NeuronInfoRecord, RegionID), 4u);
    EXPECT_EQ(offsetof(NeuronInfoRecord, LabelOffset), 8u);
    EXPECT_EQ(offsetof(NeuronInfoRecord, MorphologicalTypeOffset), 16u);
}

TEST(ModelFormat, test_ShapeRecords) {
    EXPECT_EQ(sizeof(Geometries::SphereBase), 40u);
    EXPECT_EQ(offsetof(Geometries::SphereBase, ID), 8u); // after the vtable pointer
    EXPECT_EQ(offsetof(Geometries::SphereBase, GeometryShape), 12u);
    EXPECT_EQ(offsetof(Geometries::SphereBase, Center_um), 16u);
    EXPECT_EQ(offsetof(Geometries::SphereBase, Radius_um), 28u);
    EXPECT_EQ(offsetof(Geometries::SphereBase, ParentID), 32u);
    EXPECT_EQ(sizeof(Geometries::CylinderBase), 64u);
    EXPECT_EQ(offsetof(Geometries::CylinderBase, End0Radius_um), 28u);
    EXPECT_EQ(offsetof(Geometries::CylinderBase, End0Pos_um), 32u);
    EXPECT_EQ(offsetof(Geometries::CylinderBase, End1Radius_um), 44u);
    EXPECT_EQ(offsetof(Geometries::CylinderBase, End1Pos_um), 48u);
    EXPECT_EQ(sizeof(Geometries::BoxBase), 56u);
    EXPECT_EQ(offsetof(Geometries::BoxBase, Dims_um), 28u);
}

TEST(ModelFormat, test_CompartmentReceptorAndRegionRecords) {
    EXPECT_EQ(sizeof(Compartments::BSBaseData), 28u);
    EXPECT_EQ(sizeof(Compartments::LIFCBaseData), 32u);
    EXPECT_EQ(sizeof(Connections::ReceptorBase), 40u);
    EXPECT_EQ(sizeof(Connections::LIFCReceptorBase), 72u);
    EXPECT_EQ(offsetof(Connections::LIFCReceptorBase, SourceCompartmentID), 8u);
    EXPECT_EQ(offsetof(Connections::LIFCReceptorBase, Weight), 32u);
    EXPECT_EQ(offsetof(Connections::LIFCReceptorBase, OnsetDelay_ms), 36u);
    EXPECT_EQ(offsetof(Connections::LIFCReceptorBase, voltage_gated), 40u);
    EXPECT_EQ(offsetof(Connections::LIFCReceptorBase, STDP_Method), 44u);
    EXPECT_EQ(offsetof(Connections::LIFCReceptorBase, STDP_Shift), 64u);
    EXPECT_EQ(offsetof(Connections::LIFCReceptorBase, Neurotransmitter), 68u);
    EXPECT_EQ(sizeof(BrainRegions::RegionBase), 72u);
    EXPECT_EQ(offsetof(BrainRegions::RegionBase, CircuitID), 4u);
    EXPECT_EQ(offsetof(BrainRegions::RegionBase, RegionLabel), 8u);
}

TEST(ModelFormat, test_NeuronAndCircuitFlatHeaders) {
    EXPECT_EQ(sizeof(CoreStructs::SCNeuronBase), 36u);
    EXPECT_EQ(sizeof(CoreStructs::SCNeuronStructFlatHeader), 72u);
    EXPECT_EQ(offsetof(CoreStructs::SCNeuronStructFlatHeader, Base), 36u);
    EXPECT_EQ(sizeof(CoreStructs::LIFCNeuronBase), 152u);
    EXPECT_EQ(sizeof(CoreStructs::LIFCNeuronStructFlatHeader), 188u);
    EXPECT_EQ(offsetof(CoreStructs::LIFCNeuronStructFlatHeader, Base), 36u);
    EXPECT_EQ(sizeof(CoreStructs::NeuralCircuitStructFlatHeader), 20u);
}
