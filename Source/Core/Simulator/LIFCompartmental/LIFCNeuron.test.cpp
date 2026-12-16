//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
     Description: Unit tests for the LIFC neuron's adaptive threshold settings.
     Additional Notes: None
     Date Created: 2026-12-16
*/

#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <unistd.h>

#include <gtest/gtest.h>

#include <BG/Common/Logger/Logger.h>
#include <Simulator/Structs/Simulation.h>
#include <Simulator/Structs/RecordingElectrode.h>
#include <Simulator/Structs/CalciumImaging.h>
#include <Util/StoragePaths.h>

namespace {

using namespace BG::NES::Simulator;

//! Adaptive threshold that changes per spike, with a floor that rises per spike.
CoreStructs::LIFCNeuronBase AdaptiveOn() {
    CoreStructs::LIFCNeuronBase N{};
    N.AdaptiveThresholdDiffPerSpike = 0.2f;
    N.AdaptiveTresholdRecoveryTime_ms = 50.0f;
    N.AdaptiveThresholdDiffPotential_mV = 10.0f;
    N.AdaptiveThresholdFloor_mV = -50.0f;
    N.AdaptiveThresholdFloorDeltaPerSpike_mV = 1.0f;
    N.AdaptiveThresholdFloorRecoveryTime_ms = 500.0f;
    return N;
}

} // namespace

TEST(LIFCNeuronAdaptiveThreshold, test_AcceptsRecoveryTimesAboveZero) {
    EXPECT_EQ(AdaptiveOn().AdaptiveThresholdError(), "");
}

TEST(LIFCNeuronAdaptiveThreshold, test_RefusesZeroRecoveryTimeWhenOn) {
    auto N = AdaptiveOn();
    N.AdaptiveTresholdRecoveryTime_ms = 0.0f;
    EXPECT_NE(N.AdaptiveThresholdError(), "");
    N.AdaptiveTresholdRecoveryTime_ms = -10.0f;
    EXPECT_NE(N.AdaptiveThresholdError(), "");
    N.AdaptiveTresholdRecoveryTime_ms = std::nanf("");
    EXPECT_NE(N.AdaptiveThresholdError(), "");
    N.AdaptiveTresholdRecoveryTime_ms = 50.0f;
    N.AdaptiveThresholdDiffPerSpike = -0.2f; // a threshold that drops per spike also recovers
    EXPECT_EQ(N.AdaptiveThresholdError(), "");
}

TEST(LIFCNeuronAdaptiveThreshold, test_AcceptsZeroRecoveryTimeWhenOff) {
    auto N = AdaptiveOn();
    N.AdaptiveThresholdDiffPerSpike = 0.0f;
    N.AdaptiveTresholdRecoveryTime_ms = 0.0f;
    EXPECT_EQ(N.AdaptiveThresholdError(), "");
}

TEST(LIFCNeuronAdaptiveThreshold, test_FloorRiseNeedsRecoveryTime) {
    auto N = AdaptiveOn();
    N.AdaptiveThresholdFloorRecoveryTime_ms = 0.0f;
    EXPECT_NE(N.AdaptiveThresholdError(), "");
    N.AdaptiveThresholdFloorDeltaPerSpike_mV = 0.0f; // floor fixed: the recovery time is not used
    EXPECT_EQ(N.AdaptiveThresholdError(), "");
}

/**
 * Two LIFC cells, 0 -> 1 through AMPA receptors. Cell 0 is made to fire;
 * cell 1 must fire in response with the adaptive threshold settings given.
 */
struct LIFCAdaptiveThresholdSimTest : testing::Test {
    BG::Common::Logger::LoggingSystem Logger;
    std::unique_ptr<Simulation> Sim{};
    // One folder per process: ctest runs each test as its own process, in parallel.
    std::string TestRoot = "/tmp/nes-lifc-neuron-unit-test-" + std::to_string(::getpid());
    std::string PreviousOutputBase{};

    void SetUp() override {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
        Sim = std::make_unique<Simulation>(&Logger);
        Sim->OwnerUsername = "lifc-neuron-test";
    }

    void TearDown() override {
        std::error_code Error;
        std::filesystem::remove_all(TestRoot, Error);
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
    }

    int AddCell(size_t Index, const CoreStructs::LIFCNeuronBase & Threshold) {
        auto & S = Sim->Collection.AddSphere(Geometries::Vec3D(Index * 20.0f, 0.0f, 0.0f), 5.0f);

        Compartments::LIFC C;
        C.ShapeID = S.ID;
        C.RestingPotential_mV = -70.0f;
        C.ResetPotential_mV = -55.0f;
        C.SpikeThreshold_mV = -50.0f;
        C.MembraneResistance_MOhm = 100.0f;
        C.MembraneCapacitance_pF = 100.0f;
        C.AfterHyperpolarizationAmplitude_mV = -90.0f;
        EXPECT_GE(Sim->AddLIFCCompartment(C), 0);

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
        N.AdaptiveThresholdDiffPerSpike = Threshold.AdaptiveThresholdDiffPerSpike;
        N.AdaptiveTresholdRecoveryTime_ms = Threshold.AdaptiveTresholdRecoveryTime_ms;
        N.AdaptiveThresholdDiffPotential_mV = Threshold.AdaptiveThresholdDiffPotential_mV;
        N.AdaptiveThresholdFloor_mV = Threshold.AdaptiveThresholdFloor_mV;
        N.AdaptiveThresholdFloorDeltaPerSpike_mV = Threshold.AdaptiveThresholdFloorDeltaPerSpike_mV;
        N.AdaptiveThresholdFloorRecoveryTime_ms = Threshold.AdaptiveThresholdFloorRecoveryTime_ms;
        N.SomaCompartmentIDs.push_back(C.ID);
        EXPECT_GE(Sim->AddLIFCNeuron(N), 0);
        return C.ID;
    }

    //! Spike times of cell 1 after 80 ms, while cell 0 fires every 2 ms from 1 to 59 ms.
    std::vector<float> Cell1Spikes(const CoreStructs::LIFCNeuronBase & Threshold) {
        int Comp0 = AddCell(0, Threshold);
        int Comp1 = AddCell(1, Threshold);
        for (float g_nS : {2.0f, 3.0f, 5.0f}) {
            Connections::LIFCReceptor R;
            R.SourceCompartmentID = Comp0;
            R.DestinationCompartmentID = Comp1;
            R.Neurotransmitter = Connections::AMPA;
            R.PeakConductance_nS = g_nS;
            R.Weight = 1.0f;
            R.PSPRise_ms = 1.0f;
            R.PSPDecay_ms = 5.0f;
            EXPECT_GE(Sim->AddLIFCReceptor(R), 0);
        }
        for (float t = 1.0f; t < 60.0f; t += 2.0f) Sim->Neurons.at(0)->AddSpecificAPTime(t);
        Sim->RunFor(80.0f);
        return Sim->Neurons.at(1)->TAct_ms;
    }
};

TEST_F(LIFCAdaptiveThresholdSimTest, test_FiresWithAdaptiveThresholdOn) {
    EXPECT_FALSE(Cell1Spikes(AdaptiveOn()).empty());
}

// The adaptive threshold is off when it does not change per spike. Its
// recovery time is then not used, so 0 must not stop the cell from firing
// (it used to make the threshold NaN).
TEST_F(LIFCAdaptiveThresholdSimTest, test_FiresWithAdaptiveThresholdOffAndZeroRecoveryTimes) {
    auto Off = AdaptiveOn();
    Off.AdaptiveThresholdDiffPerSpike = 0.0f;
    Off.AdaptiveTresholdRecoveryTime_ms = 0.0f;
    Off.AdaptiveThresholdFloorDeltaPerSpike_mV = 0.0f;
    Off.AdaptiveThresholdFloorRecoveryTime_ms = 0.0f;
    ASSERT_EQ(Off.AdaptiveThresholdError(), "");
    EXPECT_FALSE(Cell1Spikes(Off).empty());
}
