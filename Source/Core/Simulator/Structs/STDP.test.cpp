//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
     Description: Unit tests for LIFC STDP, in the "Legacy" and "Nearest" modes.
     Additional Notes: Spikes are forced (AddSpecificAPTime) and the receptors
                       are too weak to make the postsynaptic cell fire.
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

using namespace BG::NES::Simulator;

namespace {

constexpr float A_pos = 0.027f, A_neg = 0.02f, Tau = 7.0f, W0 = 0.5f;

//! Expected weight change for the interval dt = t_post - t_arrival (Hebbian).
float ExpectedDw(float dt, float shift) {
    float x = (dt - shift) / Tau;
    return (x >= 0) ? A_pos * x * std::exp(-x) : A_neg * x * std::exp(x);
}

struct Synapse {
    size_t Pre, Post;
    float OnsetDelay_ms = 0.0f;
    float Shift_ms = 0.0f;
    Connections::LIFCSTDPMethodEnum Method = Connections::STDPHEBBIAN;
};

} // namespace

struct STDPTest : testing::Test {
    BG::Common::Logger::LoggingSystem Logger;
    std::unique_ptr<Simulation> Sim{};
    std::string TestRoot = "/tmp/nes-stdp-unit-test-" + std::to_string(::getpid());
    std::string PreviousOutputBase{};
    std::vector<int> Comps{};

    void SetUp() override {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
        Sim = std::make_unique<Simulation>(&Logger);
        Sim->OwnerUsername = "stdp-test";
        Sim->STDP = true;
    }

    void TearDown() override {
        std::error_code Error;
        std::filesystem::remove_all(TestRoot, Error);
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
    }

    void AddCells(size_t N) {
        for (size_t Index = 0; Index < N; Index++) {
            auto & S = Sim->Collection.AddSphere(Geometries::Vec3D(Index * 20.0f, 0.0f, 0.0f), 5.0f);
            Compartments::LIFC C;
            C.ShapeID = S.ID;
            C.RestingPotential_mV = -70.0f; C.ResetPotential_mV = -55.0f; C.SpikeThreshold_mV = -50.0f;
            C.MembraneResistance_MOhm = 100.0f; C.MembraneCapacitance_pF = 100.0f; C.AfterHyperpolarizationAmplitude_mV = -90.0f;
            EXPECT_GE(Sim->AddLIFCCompartment(C), 0);
            Comps.push_back(C.ID);

            CoreStructs::LIFCNeuronStruct Nrn{};
            Nrn.Name = "stdp-" + std::to_string(Index);
            Nrn.RestingPotential_mV = -70.0f; Nrn.ResetPotential_mV = -55.0f; Nrn.SpikeThreshold_mV = -50.0f;
            Nrn.MembraneResistance_MOhm = 100.0f; Nrn.MembraneCapacitance_pF = 100.0f;
            Nrn.RefractoryPeriod_ms = 2.0f; Nrn.SpikeDepolarization_mV = 30.0f;
            Nrn.UpdateMethod = CoreStructs::EXPEULER_CM; Nrn.ResetMethod = CoreStructs::TOVM;
            Nrn.FastAfterHyperpolarizationRise_ms = 2.5f; Nrn.FastAfterHyperpolarizationDecay_ms = 30.0f;
            Nrn.SlowAfterHyperpolarizationRise_ms = 30.0f; Nrn.SlowAfterHyperpolarizationDecay_ms = 300.0f;
            Nrn.AfterDepolarizationRise_ms = 20.0f; Nrn.AfterDepolarizationDecay_ms = 200.0f;
            Nrn.AdaptiveTresholdRecoveryTime_ms = 50.0f; Nrn.AdaptiveThresholdFloor_mV = -50.0f;
            Nrn.AdaptiveThresholdFloorRecoveryTime_ms = 100.0f;
            Nrn.SomaCompartmentIDs.push_back(C.ID);
            EXPECT_GE(Sim->AddLIFCNeuron(Nrn), 0);
        }
    }

    void AddSynapse(const Synapse & Syn) {
        Connections::LIFCReceptor R;
        R.SourceCompartmentID = Comps.at(Syn.Pre);
        R.DestinationCompartmentID = Comps.at(Syn.Post);
        R.Neurotransmitter = Connections::AMPA;
        R.PeakConductance_nS = 0.5f; // far too weak to make a cell fire
        R.Weight = W0;
        R.PSPRise_ms = 0.5f; R.PSPDecay_ms = 3.0f;
        R.OnsetDelay_ms = Syn.OnsetDelay_ms;
        R.STDP_Method = Syn.Method;
        R.STDP_A_pos = A_pos; R.STDP_A_neg = A_neg;
        R.STDP_Tau_pos = Tau; R.STDP_Tau_neg = Tau;
        R.STDP_Shift = Syn.Shift_ms;
        EXPECT_GE(Sim->AddLIFCReceptor(R), 0);
    }

    void Fire(size_t Cell, std::vector<float> Times) {
        for (float t : Times) Sim->Neurons.at(Cell)->AddSpecificAPTime(t);
    }

    float Weight(size_t Pre, size_t Post) {
        for (auto & RData : Sim->LIFCReceptorDataVec) {
            if ((RData->SrcNeuronID == int(Pre)) && (RData->DstNeuronID == int(Post))) return RData->weight;
        }
        return -1.0f;
    }

    //! One synapse 0 -> 1; cell 0 fires at PreTimes, cell 1 at PostTimes.
    float Pairing(int Mode, std::vector<float> PreTimes, std::vector<float> PostTimes, Synapse Syn = {0, 1}) {
        Sim->STDPMode = Mode;
        AddCells(2);
        AddSynapse(Syn);
        Fire(Syn.Pre, PreTimes);
        Fire(Syn.Post, PostTimes);
        Sim->RunFor(60.0f);
        EXPECT_EQ(Sim->Neurons.at(Syn.Post)->TAct_ms.size(), PostTimes.size()) << "the receptor made the cell fire";
        return Weight(Syn.Pre, Syn.Post);
    }
};

// Legacy mode: as before 2026-12. Only pre-before-post pairings change the weight.
TEST_F(STDPTest, test_Legacy_PreBeforePostStrengthens) {
    EXPECT_NEAR(Pairing(Simulation::STDP_LEGACY, {10}, {15}), W0 + ExpectedDw(5, 0), 1e-6f);
}

TEST_F(STDPTest, test_Legacy_PostBeforePreIgnored) {
    EXPECT_NEAR(Pairing(Simulation::STDP_LEGACY, {15}, {10}), W0, 1e-6f);
}

TEST_F(STDPTest, test_Nearest_PreBeforePostStrengthens) {
    EXPECT_NEAR(Pairing(Simulation::STDP_NEAREST, {10}, {15}), W0 + ExpectedDw(5, 0), 1e-6f);
}

TEST_F(STDPTest, test_Nearest_PostBeforePreWeakens) {
    float w = Pairing(Simulation::STDP_NEAREST, {15}, {10});
    EXPECT_LT(w, W0);
    EXPECT_NEAR(w, W0 + ExpectedDw(-5, 0), 1e-6f);
}

TEST_F(STDPTest, test_Nearest_AntiHebbianIsTheMirrorImage) {
    Synapse Anti{0, 1};
    Anti.Method = Connections::STDPANTIHEBBIAN;
    // Anti-Hebbian uses -dt: pre before post weakens, post before pre strengthens.
    EXPECT_NEAR(Pairing(Simulation::STDP_NEAREST, {10}, {15}, Anti), W0 + ExpectedDw(-5, 0), 1e-6f);
}

TEST_F(STDPTest, test_Nearest_AntiHebbianPostBeforePreStrengthens) {
    Synapse Anti{0, 1};
    Anti.Method = Connections::STDPANTIHEBBIAN;
    EXPECT_NEAR(Pairing(Simulation::STDP_NEAREST, {15}, {10}, Anti), W0 + ExpectedDw(5, 0), 1e-6f);
}

// The presynaptic spike counts when it arrives at the synapse: fired at 10 ms
// with a 3 ms delay, it arrives at 13 ms, after the postsynaptic spike at 12 ms.
TEST_F(STDPTest, test_Nearest_UsesArrivalTimeAtSynapse) {
    Synapse Delayed{0, 1};
    Delayed.OnsetDelay_ms = 3.0f;
    EXPECT_NEAR(Pairing(Simulation::STDP_NEAREST, {10}, {12}, Delayed), W0 + ExpectedDw(-1, 0), 1e-6f);
}

// The shift moves the border: with -4 ms, a postsynaptic spike 2 ms before
// the arrival still strengthens (measured STDP curves cross zero after 0).
TEST_F(STDPTest, test_Nearest_ShiftMovesTheBorder) {
    Synapse Shifted{0, 1};
    Shifted.Shift_ms = -4.0f;
    float w = Pairing(Simulation::STDP_NEAREST, {12}, {10}, Shifted);
    EXPECT_GT(w, W0);
    EXPECT_NEAR(w, W0 + ExpectedDw(-2, -4), 1e-6f);
}

// Each spike is paired with the nearest earlier spike of the other cell:
// pre 5, post 10, pre 15 gives one strengthening (5 -> 10) and one weakening (10 -> 15).
TEST_F(STDPTest, test_Nearest_PairsWithNearestSpikeOnEachSide) {
    float w = Pairing(Simulation::STDP_NEAREST, {5, 15}, {10});
    EXPECT_NEAR(w, W0 + ExpectedDw(5, 0) + ExpectedDw(-5, 0), 1e-6f);
}

// Same-step spikes: cells 0 and 1 connected both ways and forced to fire at
// the same time. Both directions must change equally, whatever the indices.
TEST_F(STDPTest, test_Nearest_SameStepSpikesIndependentOfNeuronOrder) {
    Sim->STDPMode = Simulation::STDP_NEAREST;
    AddCells(2);
    Synapse Fwd{0, 1}, Bwd{1, 0};
    Fwd.Shift_ms = Bwd.Shift_ms = -4.0f;
    AddSynapse(Fwd);
    AddSynapse(Bwd);
    Fire(0, {10, 30});
    Fire(1, {10, 30});
    Sim->RunFor(60.0f);
    float w01 = Weight(0, 1), w10 = Weight(1, 0);
    EXPECT_GT(w01, W0);
    EXPECT_NEAR(w01, w10, 1e-6f);
}

// For comparison, legacy mode: the lower-index cell's spike is seen by the
// higher-index cell in the same step, not the other way round.
TEST_F(STDPTest, test_Legacy_SameStepSpikesDependOnNeuronOrder) {
    Sim->STDPMode = Simulation::STDP_LEGACY;
    AddCells(2);
    Synapse Fwd{0, 1}, Bwd{1, 0};
    Fwd.Shift_ms = Bwd.Shift_ms = -4.0f;
    AddSynapse(Fwd);
    AddSynapse(Bwd);
    Fire(0, {10});
    Fire(1, {10});
    Sim->RunFor(60.0f);
    EXPECT_GT(Weight(0, 1), Weight(1, 0));
}

// Without receptor grouping, each receptor's own STDP parameters are used
// (they used to stay 0, which made the weight NaN and then 1).
TEST_F(STDPTest, test_UngroupedReceptorsUseTheirStdpParameters) {
    Sim->use_abstracted_LIF_receptors = false;
    EXPECT_NEAR(Pairing(Simulation::STDP_LEGACY, {10}, {15}), W0 + ExpectedDw(5, 0), 1e-6f);
}

// While STDP is off nothing changes; after it is turned on, a new spike is
// paired with the nearest earlier spike of the other cell, as in legacy mode.
TEST_F(STDPTest, test_Nearest_TurningStdpOnLater) {
    Sim->STDPMode = Simulation::STDP_NEAREST;
    Sim->STDP = false;
    AddCells(2);
    AddSynapse({0, 1});
    Fire(0, {10});
    Sim->RunFor(20.0f);
    EXPECT_NEAR(Weight(0, 1), W0, 1e-6f);
    Sim->STDP = true;
    Fire(1, {25});
    Sim->RunFor(20.0f);
    EXPECT_NEAR(Weight(0, 1), W0, 1e-6f); // pre 10 came while STDP was off
    Fire(0, {50});
    Fire(1, {55});
    Sim->RunFor(20.0f);
    // arrival 50 pairs with post 25 (weakens), post 55 with arrival 50 (strengthens)
    EXPECT_NEAR(Weight(0, 1), W0 + ExpectedDw(-25, 0) + ExpectedDw(5, 0), 1e-6f);
}

TEST_F(STDPTest, test_SwitchingToNearestLaterDoesNotReplayEarlierSpikes) {
    Sim->STDPMode = Simulation::STDP_LEGACY;
    Sim->STDP = false;
    AddCells(2);
    AddSynapse({0, 1});
    Fire(0, {10});
    Fire(1, {15});
    Sim->RunFor(20.0f);
    EXPECT_NEAR(Weight(0, 1), W0, 1e-6f);
    Sim->STDPMode = Simulation::STDP_NEAREST;
    Sim->STDP = true;
    Sim->RunFor(20.0f);
    EXPECT_NEAR(Weight(0, 1), W0, 1e-6f); // the pair 10/15 came before the switch
    Fire(1, {45});
    Sim->RunFor(20.0f);
    EXPECT_NEAR(Weight(0, 1), W0, 1e-6f); // pre 10 came before the switch
}

TEST_F(STDPTest, test_NearestIsTheDefault) {
    EXPECT_EQ(Sim->STDPMode, int(Simulation::STDP_NEAREST));
}

TEST_F(STDPTest, test_Nearest_PairsWhileStdpWasOffAreNotApplied) {
    Sim->STDPMode = Simulation::STDP_NEAREST;
    Sim->STDP = false;
    AddCells(2);
    AddSynapse({0, 1});
    Fire(0, {10});
    Fire(1, {15});
    Sim->RunFor(20.0f);
    Sim->STDP = true;
    Sim->RunFor(20.0f);
    EXPECT_NEAR(Weight(0, 1), W0, 1e-6f);
}

TEST_F(STDPTest, test_Nearest_ReceptorAddedLaterDoesNotPairEarlierSpikes) {
    Sim->STDPMode = Simulation::STDP_NEAREST;
    AddCells(2);
    Fire(0, {10});
    Fire(1, {15});
    Sim->RunFor(20.0f);
    AddSynapse({0, 1});
    Sim->RunFor(20.0f);
    EXPECT_NEAR(Weight(0, 1), W0, 1e-6f);
}
