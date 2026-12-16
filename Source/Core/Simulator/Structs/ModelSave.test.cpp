//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
     Description: Unit tests for LIFC receptor weight persistence in model
                  Save/Load.
     Additional Notes: None
     Date Created: 2026-11-04
*/

#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <unistd.h>

#include <gtest/gtest.h>

#include <BG/Common/Logger/Logger.h>
#include <Simulator/Structs/Simulation.h>
#include <Simulator/LIFCompartmental/LIFCNeuron.h>
#include <Simulator/Structs/RecordingElectrode.h>
#include <Simulator/Structs/CalciumImaging.h>
#include <Util/StoragePaths.h>

/**
 * LIFC receptor strengths live in LIFCReceptorData::weight at runtime, while
 * the model file stores the underlying LIFCReceptorBase structs. This fixture
 * exercises a save/load round-trip after SetPrePostStrength.
 */
struct ModelSaveTest : testing::Test {
    BG::Common::Logger::LoggingSystem Logger;
    std::unique_ptr<BG::NES::Simulator::Simulation> testSimulation{};
    // One folder per process: ctest runs each test as its own process, in parallel.
    std::string TestRoot = "/tmp/nes-modelsave-unit-test-" + std::to_string(::getpid());
    std::string PreviousOutputBase{};

    void SetUp() override {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
        testSimulation = std::make_unique<BG::NES::Simulator::Simulation>(&Logger);
        testSimulation->OwnerUsername = "modelsave-test";
    }

    void TearDown() override {
        std::error_code Error;
        std::filesystem::remove_all(TestRoot, Error);
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
    }

    //! Create a minimal LIFC neuron and return its soma compartment ID.
    int AddLIFCCell(BG::NES::Simulator::Simulation & Sim, size_t Index) {
        using namespace BG::NES::Simulator;
        auto & S = Sim.Collection.AddSphere(Geometries::Vec3D(Index * 20.0f, 0.0f, 0.0f), 5.0f);

        Compartments::LIFC C;
        C.ShapeID = S.ID;
        C.RestingPotential_mV = -70.0f;
        C.ResetPotential_mV = -55.0f;
        C.SpikeThreshold_mV = -50.0f;
        C.MembraneResistance_MOhm = 100.0f;
        C.MembraneCapacitance_pF = 100.0f;
        C.AfterHyperpolarizationAmplitude_mV = -90.0f;
        EXPECT_GE(Sim.AddLIFCCompartment(C), 0);

        CoreStructs::LIFCNeuronStruct N{};
        N.Name = "test-lifc-" + std::to_string(Index);
        N.RestingPotential_mV = -70.0f;
        N.ResetPotential_mV = -55.0f;
        N.SpikeThreshold_mV = -50.0f;
        N.MembraneResistance_MOhm = 100.0f;
        N.MembraneCapacitance_pF = 100.0f;
        N.RefractoryPeriod_ms = 2.0f;
        N.SpikeDepolarization_mV = 30.0f;
        N.UpdateMethod = CoreStructs::EXPEULER_CM;
        N.ResetMethod = CoreStructs::TOVM;
        N.FastAfterHyperpolarizationRise_ms = 2.5f;
        N.FastAfterHyperpolarizationDecay_ms = 30.0f;
        N.SlowAfterHyperpolarizationRise_ms = 30.0f;
        N.SlowAfterHyperpolarizationDecay_ms = 300.0f;
        N.AfterDepolarizationRise_ms = 20.0f;
        N.AfterDepolarizationDecay_ms = 200.0f;
        // Fixed threshold at SpikeThreshold_mV: no change per spike, no floor rise.
        N.AdaptiveThresholdDiffPerSpike = 0.0f;
        N.AdaptiveTresholdRecoveryTime_ms = 50.0f;
        N.AdaptiveThresholdDiffPotential_mV = 0.0f;
        N.AdaptiveThresholdFloor_mV = -50.0f;
        N.AdaptiveThresholdFloorDeltaPerSpike_mV = 0.0f;
        N.AdaptiveThresholdFloorRecoveryTime_ms = 100.0f;
        N.SomaCompartmentIDs.push_back(C.ID);
        EXPECT_GE(Sim.AddLIFCNeuron(N), 0);
        return C.ID;
    }

    void AddLIFCReceptor(BG::NES::Simulator::Simulation & Sim, int SrcComp, int DstComp,
                         BG::NES::Simulator::Connections::NeurotransmitterType Type,
                         float PeakConductance_nS, float Weight) {
        using namespace BG::NES::Simulator;
        Connections::LIFCReceptor R;
        R.SourceCompartmentID = SrcComp;
        R.DestinationCompartmentID = DstComp;
        R.Neurotransmitter = Type;
        R.PeakConductance_nS = PeakConductance_nS;
        R.Weight = Weight;
        R.PSPRise_ms = 1.0f;
        R.PSPDecay_ms = 5.0f;
        EXPECT_GE(Sim.AddLIFCReceptor(R), 0);
    }

    //! Runtime abstracted weight of the receptor group of the given type, from
    //! SrcNeuron to DstNeuron.
    static float FindWeight(BG::NES::Simulator::Simulation & Sim, int SrcNeuron, int DstNeuron,
                            BG::NES::Simulator::Connections::NeurotransmitterType Type) {
        for (auto & RData : Sim.LIFCReceptorDataVec) {
            if (RData->SrcNeuronID == SrcNeuron && RData->DstNeuronID == DstNeuron && RData->Type() == Type) return RData->weight;
        }
        return -1.0f;
    }

    //! Save, then load into a fresh simulation, as ModelSave/ModelLoad do over the RPC.
    std::unique_ptr<BG::NES::Simulator::Simulation> RoundTrip(const std::string & Name) {
        EXPECT_TRUE(testSimulation->SaveModel(Name));
        auto Loaded = std::make_unique<BG::NES::Simulator::Simulation>(&Logger);
        Loaded->OwnerUsername = testSimulation->OwnerUsername;
        EXPECT_TRUE(Loaded->LoadModel(Name));
        return Loaded;
    }
};

TEST_F(ModelSaveTest, test_ModelSaveLoad_PersistsEditedReceptorWeights) {
    using namespace BG::NES::Simulator;

    int Comp0 = AddLIFCCell(*testSimulation, 0);
    int Comp1 = AddLIFCCell(*testSimulation, 1);
    int Comp2 = AddLIFCCell(*testSimulation, 2);

    // Neuron 0 -> 1: an AMPA/NMDA pair (the setter edits the AMPA and zeroes the NMDA).
    AddLIFCReceptor(*testSimulation, Comp0, Comp1, Connections::AMPA, 2.0f, 0.25f);
    AddLIFCReceptor(*testSimulation, Comp0, Comp1, Connections::NMDA, 1.0f, 0.5f);
    // Neuron 2 -> 1: never edited.
    AddLIFCReceptor(*testSimulation, Comp2, Comp1, Connections::AMPA, 4.0f, 0.7f);
    ASSERT_EQ(testSimulation->LIFCReceptorDataVec.size(), 3u);

    // New conductance is divided by the abstracted peak conductance to give the weight.
    ASSERT_TRUE(testSimulation->UpdatePrePostStrength(0, 1, 1.0f));
    ASSERT_NEAR(FindWeight(*testSimulation, 0, 1, Connections::AMPA), 0.5f, 1e-6f);
    ASSERT_NEAR(FindWeight(*testSimulation, 0, 1, Connections::NMDA), 0.0f, 1e-6f);

    auto Loaded = RoundTrip("modelsave-roundtrip");
    ASSERT_EQ(Loaded->LIFCReceptorDataVec.size(), 3u);

    // Edited receptors: what the running simulation used is what was saved.
    EXPECT_NEAR(FindWeight(*Loaded, 0, 1, Connections::AMPA), 0.5f, 1e-6f);
    EXPECT_NEAR(FindWeight(*Loaded, 0, 1, Connections::NMDA), 0.0f, 1e-6f);
    // Unedited receptor keeps its weight.
    EXPECT_NEAR(FindWeight(*Loaded, 2, 1, Connections::AMPA), 0.7f, 1e-6f);

    // The saved base structs agree too (receptor order is preserved).
    ASSERT_EQ(Loaded->LIFCReceptors.size(), 3u);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(0)->Weight, 0.5f, 1e-6f);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(1)->Weight, 0.0f, 1e-6f);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(2)->Weight, 0.7f, 1e-6f);

    // Saving must not alter the in-memory model's base structs.
    EXPECT_NEAR(testSimulation->LIFCReceptors.at(0)->Weight, 0.25f, 1e-6f);
}

TEST_F(ModelSaveTest, test_ModelSaveLoad_UneditedAbstractedGroupKeepsIndividualWeights) {
    using namespace BG::NES::Simulator;

    int Comp0 = AddLIFCCell(*testSimulation, 0);
    int Comp1 = AddLIFCCell(*testSimulation, 1);

    // Two AMPA receptors between the same pair are abstracted into one group
    // whose runtime weight is their g_peak-weighted mean. Without any edit the
    // individual base weights must survive unchanged.
    AddLIFCReceptor(*testSimulation, Comp0, Comp1, Connections::AMPA, 1.0f, 0.2f);
    AddLIFCReceptor(*testSimulation, Comp0, Comp1, Connections::AMPA, 3.0f, 0.6f);
    ASSERT_EQ(testSimulation->LIFCReceptorDataVec.size(), 1u);

    auto Loaded = RoundTrip("modelsave-unedited-group");
    ASSERT_EQ(Loaded->LIFCReceptors.size(), 2u);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(0)->Weight, 0.2f, 1e-6f);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(1)->Weight, 0.6f, 1e-6f);
}

TEST_F(ModelSaveTest, test_ModelSaveLoad_EditedAbstractedGroupSavedForAllMembers) {
    using namespace BG::NES::Simulator;

    int Comp0 = AddLIFCCell(*testSimulation, 0);
    int Comp1 = AddLIFCCell(*testSimulation, 1);

    AddLIFCReceptor(*testSimulation, Comp0, Comp1, Connections::AMPA, 1.0f, 0.2f);
    AddLIFCReceptor(*testSimulation, Comp0, Comp1, Connections::AMPA, 3.0f, 0.6f);
    ASSERT_EQ(testSimulation->LIFCReceptorDataVec.size(), 1u);

    // Group g_peak sum is 4 nS, so 1 nS gives a runtime weight of 0.25 (the unedited aggregate is 0.5).
    ASSERT_TRUE(testSimulation->UpdatePrePostStrength(0, 1, 1.0f));
    ASSERT_NEAR(FindWeight(*testSimulation, 0, 1, Connections::AMPA), 0.25f, 1e-6f);

    auto Loaded = RoundTrip("modelsave-edited-group");
    EXPECT_NEAR(FindWeight(*Loaded, 0, 1, Connections::AMPA), 0.25f, 1e-6f);
    ASSERT_EQ(Loaded->LIFCReceptors.size(), 2u);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(0)->Weight, 0.25f, 1e-6f);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(1)->Weight, 0.25f, 1e-6f);
}

// ---------------------------------------------------------------------------
// Added 2026-12-15: the simulated synaptic strength must not change through a
// save & load, in grouped (use_abstracted_LIF_receptors, the default) and in
// non-grouped mode. A group's simulated peak conductance is
// weight * g_peak_sum_nS (LIFCReceptorData::Update_Conductance), and on load
// a group's weight is rebuilt as the g_peak-weighted mean of the weights of
// its receptors.
// ---------------------------------------------------------------------------

namespace {

//! Sum of weight * g_peak_sum_nS over the groups of one type from Src to Dst.
float EffectivePeak_nS(BG::NES::Simulator::Simulation & Sim, int SrcNeuron, int DstNeuron,
                       BG::NES::Simulator::Connections::NeurotransmitterType Type) {
    float Sum = 0.0f;
    for (auto & RData : Sim.LIFCReceptorDataVec) {
        if (RData->SrcNeuronID == SrcNeuron && RData->DstNeuronID == DstNeuron && RData->Type() == Type) {
            Sum += RData->weight * RData->g_peak_sum_nS;
        }
    }
    return Sum;
}

//! Set the runtime weights of all groups of one type from Src to Dst, in
//! order, as STDP would (it changes only LIFCReceptorData::weight).
void SetGroupWeights(BG::NES::Simulator::Simulation & Sim, int SrcNeuron, int DstNeuron,
                     BG::NES::Simulator::Connections::NeurotransmitterType Type,
                     const std::vector<float> & Weights) {
    size_t Idx = 0;
    for (auto & RData : Sim.LIFCReceptorDataVec) {
        if (RData->SrcNeuronID == SrcNeuron && RData->DstNeuronID == DstNeuron && RData->Type() == Type) {
            ASSERT_LT(Idx, Weights.size());
            RData->weight = Weights.at(Idx++);
        }
    }
    ASSERT_EQ(Idx, Weights.size());
}

} // namespace

struct ModelSaveModesTest : ModelSaveTest {
    //! Two cells; 0 -> 1 has three AMPA receptors (g_peak 2, 3, 5 nS) and one
    //! NMDA receptor (4 nS), each with its own build-time weight.
    void BuildPair(BG::NES::Simulator::Simulation & Sim) {
        using namespace BG::NES::Simulator;
        int Comp0 = AddLIFCCell(Sim, 0);
        int Comp1 = AddLIFCCell(Sim, 1);
        AddLIFCReceptor(Sim, Comp0, Comp1, Connections::AMPA, 2.0f, 0.2f);
        AddLIFCReceptor(Sim, Comp0, Comp1, Connections::AMPA, 3.0f, 0.4f);
        AddLIFCReceptor(Sim, Comp0, Comp1, Connections::AMPA, 5.0f, 0.6f);
        AddLIFCReceptor(Sim, Comp0, Comp1, Connections::NMDA, 4.0f, 0.3f);
    }

    std::unique_ptr<BG::NES::Simulator::Simulation> RoundTripInMode(const std::string & Name, bool LoadGrouped) {
        EXPECT_TRUE(testSimulation->SaveModel(Name));
        auto Loaded = std::make_unique<BG::NES::Simulator::Simulation>(&Logger);
        Loaded->OwnerUsername = testSimulation->OwnerUsername;
        Loaded->use_abstracted_LIF_receptors = LoadGrouped;
        EXPECT_TRUE(Loaded->LoadModel(Name));
        return Loaded;
    }

    //! Neuron 0 fires every 2 ms from 1 ms to 59 ms; returns neuron 1's spike times after 80 ms.
    static std::vector<float> DriveAndRecord(BG::NES::Simulator::Simulation & Sim) {
        for (float t = 1.0f; t < 60.0f; t += 2.0f) Sim.Neurons.at(0)->AddSpecificAPTime(t);
        Sim.RunFor(80.0f);
        return Sim.Neurons.at(1)->TAct_ms;
    }
};

TEST_F(ModelSaveModesTest, test_ModelSaveLoad_GroupedEditKeepsSimulatedStrength) {
    using namespace BG::NES::Simulator;
    BuildPair(*testSimulation);
    ASSERT_EQ(testSimulation->LIFCReceptorDataVec.size(), 2u); // one AMPA group, one NMDA group

    SetGroupWeights(*testSimulation, 0, 1, Connections::AMPA, {0.9f}); // as after STDP
    float AMPA_nS = EffectivePeak_nS(*testSimulation, 0, 1, Connections::AMPA);
    float NMDA_nS = EffectivePeak_nS(*testSimulation, 0, 1, Connections::NMDA);
    ASSERT_NEAR(AMPA_nS, 9.0f, 1e-5f);

    auto Loaded = RoundTripInMode("modelsave-grouped-edit", true);
    ASSERT_EQ(Loaded->LIFCReceptorDataVec.size(), 2u);
    EXPECT_NEAR(FindWeight(*Loaded, 0, 1, Connections::AMPA), 0.9f, 1e-6f);
    EXPECT_NEAR(EffectivePeak_nS(*Loaded, 0, 1, Connections::AMPA), AMPA_nS, 1e-5f);
    EXPECT_NEAR(EffectivePeak_nS(*Loaded, 0, 1, Connections::NMDA), NMDA_nS, 1e-5f);
}

TEST_F(ModelSaveModesTest, test_ModelSaveLoad_NonGroupedKeepsEachReceptorWeight) {
    using namespace BG::NES::Simulator;
    testSimulation->use_abstracted_LIF_receptors = false;
    BuildPair(*testSimulation);
    ASSERT_EQ(testSimulation->LIFCReceptorDataVec.size(), 4u); // one group per receptor

    SetGroupWeights(*testSimulation, 0, 1, Connections::AMPA, {0.1f, 0.7f, 0.95f}); // as after STDP
    auto Loaded = RoundTripInMode("modelsave-nongrouped-edit", false);
    ASSERT_EQ(Loaded->LIFCReceptorDataVec.size(), 4u);
    ASSERT_EQ(Loaded->LIFCReceptors.size(), 4u);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(0)->Weight, 0.1f, 1e-6f);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(1)->Weight, 0.7f, 1e-6f);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(2)->Weight, 0.95f, 1e-6f);
    EXPECT_NEAR(Loaded->LIFCReceptors.at(3)->Weight, 0.3f, 1e-6f); // NMDA, not edited
    for (size_t i = 0; i < 4; i++) {
        EXPECT_NEAR(Loaded->LIFCReceptorDataVec.at(i)->weight, testSimulation->LIFCReceptorDataVec.at(i)->weight, 1e-6f);
    }
}

TEST_F(ModelSaveModesTest, test_ModelSaveLoad_GroupedToNonGroupedKeepsTotalStrength) {
    using namespace BG::NES::Simulator;
    BuildPair(*testSimulation);
    SetGroupWeights(*testSimulation, 0, 1, Connections::AMPA, {0.8f});
    float AMPA_nS = EffectivePeak_nS(*testSimulation, 0, 1, Connections::AMPA);

    auto Loaded = RoundTripInMode("modelsave-grouped-to-nongrouped", false);
    ASSERT_EQ(Loaded->LIFCReceptorDataVec.size(), 4u);
    EXPECT_NEAR(EffectivePeak_nS(*Loaded, 0, 1, Connections::AMPA), AMPA_nS, 1e-5f);
}

TEST_F(ModelSaveModesTest, test_ModelSaveLoad_NonGroupedToGroupedKeepsTotalStrength) {
    using namespace BG::NES::Simulator;
    testSimulation->use_abstracted_LIF_receptors = false;
    BuildPair(*testSimulation);
    SetGroupWeights(*testSimulation, 0, 1, Connections::AMPA, {0.1f, 0.7f, 0.95f});
    float AMPA_nS = EffectivePeak_nS(*testSimulation, 0, 1, Connections::AMPA);

    auto Loaded = RoundTripInMode("modelsave-nongrouped-to-grouped", true);
    ASSERT_EQ(Loaded->LIFCReceptorDataVec.size(), 2u);
    EXPECT_NEAR(EffectivePeak_nS(*Loaded, 0, 1, Connections::AMPA), AMPA_nS, 1e-5f);
}

//! The same run before and after a save & load gives the same spikes.
TEST_F(ModelSaveModesTest, test_ModelSaveLoad_SameSpikesGrouped) {
    using namespace BG::NES::Simulator;
    BuildPair(*testSimulation);
    SetGroupWeights(*testSimulation, 0, 1, Connections::AMPA, {0.9f});
    auto Loaded = RoundTripInMode("modelsave-spikes-grouped", true);

    std::vector<float> Before = DriveAndRecord(*testSimulation);
    std::vector<float> After = DriveAndRecord(*Loaded);
    ASSERT_GT(Before.size(), 0u) << "neuron 1 must fire for this test to mean anything";
    EXPECT_EQ(Before, After);
}

TEST_F(ModelSaveModesTest, test_ModelSaveLoad_SameSpikesNonGrouped) {
    using namespace BG::NES::Simulator;
    testSimulation->use_abstracted_LIF_receptors = false;
    BuildPair(*testSimulation);
    SetGroupWeights(*testSimulation, 0, 1, Connections::AMPA, {0.5f, 0.9f, 1.0f});
    auto Loaded = RoundTripInMode("modelsave-spikes-nongrouped", false);

    std::vector<float> Before = DriveAndRecord(*testSimulation);
    std::vector<float> After = DriveAndRecord(*Loaded);
    ASSERT_GT(Before.size(), 0u) << "neuron 1 must fire for this test to mean anything";
    EXPECT_EQ(Before, After);
}

// ---- Saved model format version 1 (Docs/SaveModel.md) ----

namespace {

//! A saved LIFC model file read section by section, as an outside reader
//! (e.g. the realism tester) would read it.
struct RawLIFCModelFile {
    BG::NES::Simulator::ModelFileHeader Header;
    BG::NES::Simulator::SaverInfo Info;
    std::vector<BG::NES::Simulator::NeuronInfoRecord> Records;
    std::vector<int32_t> Parents;
    std::string Strings;
    bool ReadToTheEnd = false;

    std::string String(uint32_t Offset, uint32_t Size) const { return Strings.substr(Offset, Size); }
};

RawLIFCModelFile ReadRawLIFCModelFile(const std::string& Path) {
    using namespace BG::NES::Simulator;
    RawLIFCModelFile F;
    std::ifstream In(Path, std::ios::binary);
    In.read((char*)&F.Header, sizeof(F.Header));
    In.seekg(F.Header.HeaderSize);
    In.read((char*)&F.Info, sizeof(F.Info));
    const SaverInfo& I = F.Info;
    In.seekg(I.SGMapSize*sizeof(SaverGeometry) + I.SphereReferencesSize*sizeof(Geometries::SphereBase)
             + I.CylinderReferencesSize*sizeof(Geometries::CylinderBase) + I.BoxReferencesSize*sizeof(Geometries::BoxBase)
             + I.BSSCCompartmentsSize*sizeof(Compartments::LIFCBaseData) + I.ReceptorsSize*sizeof(Connections::LIFCReceptorBase)
             + I.RegionsSize*sizeof(BrainRegions::RegionBase), std::ios::cur);
    std::vector<uint32_t> NeuronSizes(I.NeuronsSize), CircuitSizes(I.CircuitsSize);
    In.read((char*)NeuronSizes.data(), sizeof(uint32_t)*NeuronSizes.size());
    In.read((char*)CircuitSizes.data(), sizeof(uint32_t)*CircuitSizes.size());
    size_t Skip = 0;
    for (uint32_t n : NeuronSizes) Skip += n;
    for (uint32_t n : CircuitSizes) Skip += n;
    In.seekg(Skip, std::ios::cur);
    F.Records.resize(I.NeuronsSize);
    In.read((char*)F.Records.data(), sizeof(NeuronInfoRecord)*F.Records.size());
    F.Parents.resize(I.BSSCCompartmentsSize);
    In.read((char*)F.Parents.data(), sizeof(int32_t)*F.Parents.size());
    uint64_t StringsSize = 0;
    In.read((char*)&StringsSize, sizeof(StringsSize));
    F.Strings.resize(StringsSize);
    In.read(F.Strings.data(), StringsSize);
    F.ReadToTheEnd = In.good() && (In.peek() == std::ifstream::traits_type::eof());
    return F;
}

} // namespace

struct ModelFileTest : ModelSaveTest {
    //! Three cells; neurons 1 and 2 in region "CA3"; neuron 0 and 1 with a
    //! Netmorph origin; compartment 1 with parent 0.
    void BuildSmallModel() {
        using namespace BG::NES::Simulator;
        int Comp0 = AddLIFCCell(*testSimulation, 0);
        int Comp1 = AddLIFCCell(*testSimulation, 1);
        int Comp2 = AddLIFCCell(*testSimulation, 2);
        AddLIFCReceptor(*testSimulation, Comp0, Comp1, Connections::AMPA, 2.0f, 0.25f);
        AddLIFCReceptor(*testSimulation, Comp2, Comp1, Connections::AMPA, 4.0f, 0.7f);
        BrainRegions::BrainRegion R;
        R.SetName("CA3");
        ASSERT_GE(testSimulation->AddRegion(R), 0);
        testSimulation->NeuralCircuits.at(R.CircuitID)->AddNeuronByID(1);
        testSimulation->NeuralCircuits.at(R.CircuitID)->AddNeuronByID(2);
        testSimulation->SetNeuronOrigin(0, {7, "94011110", "pyramidal"});
        testSimulation->SetNeuronOrigin(1, {8, "94022220", "interneuron"});
        testSimulation->SetCompartmentParent(Comp1, Comp0);
    }
    std::string ModelPath(const std::string& Name) {
        return testSimulation->ResolvePath("Models/" + Name);
    }
    std::unique_ptr<BG::NES::Simulator::Simulation> Load(const std::string& Name) {
        auto Loaded = std::make_unique<BG::NES::Simulator::Simulation>(&Logger);
        Loaded->OwnerUsername = testSimulation->OwnerUsername;
        if (!Loaded->LoadModel(Name)) return nullptr;
        return Loaded;
    }
};

TEST_F(ModelFileTest, test_ModelFile_Version1HeaderAndNeuronRecords) {
    using namespace BG::NES::Simulator;
    BuildSmallModel();
    ASSERT_TRUE(testSimulation->SaveModel("v1"));

    RawLIFCModelFile F = ReadRawLIFCModelFile(ModelPath("v1"));
    EXPECT_EQ(std::string(F.Header.Magic, 4), "NESM");
    EXPECT_EQ(F.Header.Version, 1u);
    EXPECT_EQ(F.Header.HeaderSize, sizeof(ModelFileHeader));
    EXPECT_EQ(F.Header.SimNeuronClass, int32_t(LIFCNEURONS));
    EXPECT_EQ(F.Header.Flags & ModelFileFlagGroupedReceptors, ModelFileFlagGroupedReceptors);
    ASSERT_TRUE(F.ReadToTheEnd);
    ASSERT_EQ(F.Records.size(), 3u);
    EXPECT_EQ(F.Records[0].NetmorphIndex, 7);
    EXPECT_EQ(F.String(F.Records[0].LabelOffset, F.Records[0].LabelSize), "94011110");
    EXPECT_EQ(F.String(F.Records[1].MorphologicalTypeOffset, F.Records[1].MorphologicalTypeSize), "interneuron");
    EXPECT_EQ(F.Records[2].NetmorphIndex, -1);
    EXPECT_EQ(F.Records[2].LabelSize, 0u);
    EXPECT_EQ(F.Records[0].RegionID, -1);
    EXPECT_EQ(F.Records[1].RegionID, 0);
    EXPECT_EQ(F.Records[2].RegionID, 0);
    ASSERT_EQ(F.Parents.size(), 3u);
    EXPECT_EQ(F.Parents, (std::vector<int32_t>{-1, 0, -1}));

    auto Loaded = Load("v1");
    ASSERT_TRUE(Loaded);
    ASSERT_EQ(Loaded->NeuronOrigins.size(), 3u);
    EXPECT_EQ(Loaded->NeuronOrigins[1].NetmorphIndex, 8);
    EXPECT_EQ(Loaded->NeuronOrigins[1].NetmorphLabel, "94022220");
    EXPECT_EQ(Loaded->NeuronOrigins[0].MorphologicalType, "pyramidal");
    EXPECT_EQ(Loaded->NeuronOrigins[2].NetmorphIndex, -1);
    EXPECT_EQ(Loaded->CompartmentParentIDs, (std::vector<int>{-1, 0, -1}));
    EXPECT_EQ(static_cast<LIFCNeuron*>(Loaded->Neurons.at(1).get())->build_data.Name, "test-lifc-1");
    EXPECT_EQ(Loaded->LIFCReceptors.size(), 2u);
}

TEST_F(ModelFileTest, test_ModelFile_NonGroupedReceptorsFlag) {
    using namespace BG::NES::Simulator;
    testSimulation->use_abstracted_LIF_receptors = false;
    BuildSmallModel();
    ASSERT_TRUE(testSimulation->SaveModel("v1-nongrouped"));
    RawLIFCModelFile F = ReadRawLIFCModelFile(ModelPath("v1-nongrouped"));
    EXPECT_EQ(F.Header.Flags & ModelFileFlagGroupedReceptors, 0u);
}

TEST_F(ModelFileTest, test_ModelFile_Version0StillLoads) {
    using namespace BG::NES::Simulator;
    BuildSmallModel();
    ASSERT_TRUE(testSimulation->SaveModel("v0", 0));
    std::ifstream In(ModelPath("v0"), std::ios::binary);
    int32_t Class = -2;
    In.read((char*)&Class, sizeof(Class));
    EXPECT_EQ(Class, int32_t(LIFCNEURONS)); // version 0 starts with the neuron class

    auto Loaded = Load("v0");
    ASSERT_TRUE(Loaded);
    EXPECT_EQ(Loaded->Neurons.size(), 3u);
    EXPECT_EQ(Loaded->LIFCReceptors.size(), 2u);
    EXPECT_EQ(Loaded->Regions.size(), 1u);
    EXPECT_TRUE(Loaded->NeuronOrigins.empty());
    EXPECT_TRUE(Loaded->CompartmentParentIDs.empty());
    EXPECT_NEAR(FindWeight(*Loaded, 2, 1, Connections::AMPA), 0.7f, 1e-6f);
}

TEST_F(ModelFileTest, test_ModelFile_NewerVersionIsRefused) {
    BuildSmallModel();
    ASSERT_TRUE(testSimulation->SaveModel("v99"));
    {
        std::fstream F(ModelPath("v99"), std::ios::in | std::ios::out | std::ios::binary);
        uint32_t Version = 99;
        F.seekp(offsetof(BG::NES::Simulator::ModelFileHeader, Version));
        F.write((char*)&Version, sizeof(Version));
    }
    EXPECT_FALSE(Load("v99"));
}

TEST_F(ModelFileTest, test_ModelFile_TruncatedFileIsRefused) {
    BuildSmallModel();
    ASSERT_TRUE(testSimulation->SaveModel("truncated"));
    std::string Path = ModelPath("truncated");
    std::filesystem::resize_file(Path, std::filesystem::file_size(Path) - 3);
    EXPECT_FALSE(Load("truncated"));
}
