//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
     Description: Unit tests for the LIFC neuron's adaptive threshold settings and
                  the parameter checks of LIFC neurons and receptors.
     Additional Notes: None
     Date Created: 2026-12-16
*/

#include <algorithm>
#include <cmath>
#include <filesystem>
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

// ---- Parameter checks (2026-12-16) ----

namespace {

//! Parameters that pass all checks: kernels set, fatigue and ADP resource on.
CoreStructs::LIFCNeuronBase ValidParameters() {
    CoreStructs::LIFCNeuronBase N = AdaptiveOn();
    N.FastAfterHyperpolarizationRise_ms = 2.5f;
    N.FastAfterHyperpolarizationDecay_ms = 30.0f;
    N.SlowAfterHyperpolarizationRise_ms = 30.0f;
    N.SlowAfterHyperpolarizationDecay_ms = 300.0f;
    N.AfterDepolarizationRise_ms = 20.0f;
    N.AfterDepolarizationDecay_ms = 200.0f;
    N.FatigueThreshold = 300.0f;
    N.FatigueRecoveryTime_ms = 1000.0f;
    N.AfterDepolarizationSaturationModel = CoreStructs::ADPRESOURCE;
    N.AfterDepolarizationRecoveryTime_ms = 300.0f;
    return N;
}

} // namespace

TEST(LIFCNeuronParameters, test_ValidParametersPass) {
    EXPECT_EQ(ValidParameters().ParameterError(), "");
}

TEST(LIFCNeuronParameters, test_IncludesAdaptiveThresholdCheck) {
    auto N = ValidParameters();
    N.AdaptiveTresholdRecoveryTime_ms = 0.0f;
    EXPECT_NE(N.ParameterError(), "");
}

TEST(LIFCNeuronParameters, test_FatigueCapNeedsRecoveryTime) {
    auto N = ValidParameters();
    N.FatigueRecoveryTime_ms = 0.0f;
    EXPECT_NE(N.ParameterError(), "");
    N.FatigueThreshold = 0.0f; // cap off: the recovery time is not used
    EXPECT_EQ(N.ParameterError(), "");
}

TEST(LIFCNeuronParameters, test_ADPResourceModelNeedsRecoveryTime) {
    auto N = ValidParameters();
    N.AfterDepolarizationRecoveryTime_ms = 0.0f;
    EXPECT_NE(N.ParameterError(), "");
    N.AfterDepolarizationSaturationModel = CoreStructs::ADPCLIP; // not used by the clip model
    EXPECT_EQ(N.ParameterError(), "");
}

TEST(LIFCNeuronParameters, test_KernelTimesMustBePositiveAndDiffer) {
    auto N = ValidParameters();
    N.FastAfterHyperpolarizationDecay_ms = N.FastAfterHyperpolarizationRise_ms;
    EXPECT_NE(N.ParameterError(), "");
    N = ValidParameters();
    N.SlowAfterHyperpolarizationRise_ms = 0.0f;
    EXPECT_NE(N.ParameterError(), "");
    N = ValidParameters();
    N.AfterDepolarizationDecay_ms = NAN;
    EXPECT_NE(N.ParameterError(), "");
}

TEST_F(LIFCAdaptiveThresholdSimTest, test_NeuronWithEqualKernelTimesIsRefusedWithoutException) {
    auto Bad = ValidParameters();
    auto & S = Sim->Collection.AddSphere(Geometries::Vec3D(0.0f, 0.0f, 0.0f), 5.0f);
    Compartments::LIFC C;
    C.ShapeID = S.ID;
    ASSERT_GE(Sim->AddLIFCCompartment(C), 0);
    CoreStructs::LIFCNeuronStruct N{};
    static_cast<CoreStructs::LIFCNeuronBase&>(N) = Bad;
    N.AfterDepolarizationDecay_ms = N.AfterDepolarizationRise_ms;
    N.SomaCompartmentIDs.push_back(C.ID);
    EXPECT_EQ(Sim->AddLIFCNeuron(N), -1);
    EXPECT_TRUE(Sim->Neurons.empty());
}

struct LIFCReceptorCheckTest : LIFCAdaptiveThresholdSimTest {
    Connections::LIFCReceptor Receptor(int Src, int Dst) {
        Connections::LIFCReceptor R;
        R.SourceCompartmentID = Src;
        R.DestinationCompartmentID = Dst;
        R.Neurotransmitter = Connections::AMPA;
        R.PeakConductance_nS = 1.0f;
        R.Weight = 0.5f;
        R.PSPRise_ms = 1.0f;
        R.PSPDecay_ms = 5.0f;
        return R;
    }
};

TEST_F(LIFCReceptorCheckTest, test_RefusedReceptorLeavesNoRecord) {
    int Comp0 = AddCell(0, AdaptiveOn());
    int Comp1 = AddCell(1, AdaptiveOn());
    auto Bad = Receptor(Comp0, 999); // no neuron has compartment 999
    EXPECT_EQ(Sim->AddLIFCReceptor(Bad), -1);
    EXPECT_TRUE(Sim->LIFCReceptors.empty());
    EXPECT_TRUE(Sim->LIFCReceptorDataVec.empty());
    auto Good = Receptor(Comp0, Comp1);
    EXPECT_EQ(Sim->AddLIFCReceptor(Good), 0); // IDs stay contiguous
    EXPECT_EQ(Sim->LIFCReceptors.size(), 1u);
}

TEST_F(LIFCReceptorCheckTest, test_EqualPSPTimesRefusedInBothModes) {
    for (bool Grouped : {true, false}) {
        Sim = std::make_unique<Simulation>(&Logger);
        Sim->OwnerUsername = "lifc-neuron-test";
        Sim->use_abstracted_LIF_receptors = Grouped;
        int Comp0 = AddCell(0, AdaptiveOn());
        int Comp1 = AddCell(1, AdaptiveOn());
        auto Bad = Receptor(Comp0, Comp1);
        Bad.PSPDecay_ms = Bad.PSPRise_ms;
        EXPECT_EQ(Sim->AddLIFCReceptor(Bad), -1) << "grouped " << Grouped;
        EXPECT_TRUE(Sim->LIFCReceptors.empty()) << "grouped " << Grouped;
    }
}

TEST_F(LIFCReceptorCheckTest, test_NetmorphReceptorNeedsVelocity) {
    int Comp0 = AddCell(0, AdaptiveOn());
    int Comp1 = AddCell(1, AdaptiveOn());
    auto R = Receptor(Comp0, Comp1);
    Connections::NetmorphLIFCReceptorRaw Raw{};
    Raw.ReceptorPeakConductance_nS = 0.02f;
    Raw.ReceptorQuantity = 50;
    Raw.HillocDistance_um = 100.0f;
    Raw.SynapticDelay_ms = 0.5f;
    Raw.Velocity_mps = 0.0f;
    EXPECT_EQ(Sim->AddNetmorphLIFCReceptor(R, Raw), -1);
    EXPECT_TRUE(Sim->LIFCReceptors.empty());
    Raw.Velocity_mps = 1.0f;
    EXPECT_EQ(Sim->AddNetmorphLIFCReceptor(R, Raw), 0);
    EXPECT_NEAR(Sim->LIFCReceptors.at(0)->OnsetDelay_ms, 0.5f + 0.1f, 1e-6f); // 100 um at 1 m/s = 0.1 ms
}

TEST_F(LIFCAdaptiveThresholdSimTest, test_CompartmentMismatchIsReported) {
    int Comp0 = AddCell(0, AdaptiveOn()); // compartment values equal the neuron's
    CoreStructs::LIFCNeuronStruct N = static_cast<LIFCNeuron*>(Sim->Neurons.at(0).get())->build_data;
    N.AfterHyperpolarizationReversalPotential_mV = -90.0f; // AddCell sets the compartment's AHP amplitude to -90
    EXPECT_EQ(Sim->LIFCCompartmentMismatch(N), "");
    Sim->LIFCCompartments.at(Comp0).MembraneCapacitance_pF = 250.0f;
    std::string Warning = Sim->LIFCCompartmentMismatch(N);
    EXPECT_NE(Warning.find("MembraneCapacitance_pF"), std::string::npos) << Warning;
    EXPECT_EQ(Warning.find("RestingPotential_mV"), std::string::npos) << Warning;
}

// ---- Spontaneous activity (2027-01-01) ----

// The first spontaneous spike comes one random interval after the start. All
// cells used to fire together in the first time step.
TEST_F(LIFCAdaptiveThresholdSimTest, test_SpontaneousActivityDoesNotStartWithASpike) {
    for (int i = 0; i < 5; i++) {
        AddCell(i, AdaptiveOn());
        Sim->Neurons.at(i)->SetSpontaneousActivity(100.0f, 10.0f, i + 1);
    }
    Sim->RunFor(500.0f);
    std::vector<float> First;
    for (const auto & Neuron : Sim->Neurons) {
        ASSERT_GE(Neuron->TAct_ms.size(), 3u);
        EXPECT_GT(Neuron->TAct_ms.front(), 40.0f); // mean - 6 standard deviations
        First.push_back(Neuron->TAct_ms.front());
    }
    EXPECT_NE(*std::min_element(First.begin(), First.end()), *std::max_element(First.begin(), First.end()));
}

// Turned off and on again, it starts with a new interval, not with the spike
// that was scheduled before it was turned off.
TEST_F(LIFCAdaptiveThresholdSimTest, test_SpontaneousActivityTurnedOnAgainStartsWithAnInterval) {
    AddCell(0, AdaptiveOn());
    auto & Neuron = *Sim->Neurons.at(0);
    Neuron.SetSpontaneousActivity(100.0f, 10.0f, 1);
    Sim->RunFor(300.0f);
    Neuron.SetSpontaneousActivity(100.0f, 0.0f, 1); // off
    const size_t Before = Neuron.TAct_ms.size();
    Sim->RunFor(1000.0f);
    ASSERT_EQ(Neuron.TAct_ms.size(), Before);
    Neuron.SetSpontaneousActivity(100.0f, 10.0f, 2);
    Sim->RunFor(40.0f);
    EXPECT_EQ(Neuron.TAct_ms.size(), Before);
    Sim->RunFor(160.0f);
    EXPECT_GT(Neuron.TAct_ms.size(), Before);
}
