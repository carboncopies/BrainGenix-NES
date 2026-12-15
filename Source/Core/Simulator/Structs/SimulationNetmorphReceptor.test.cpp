//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
     Description: Unit tests for Simulation::AddNetmorphLIFCReceptor, which
                  derives PeakConductance_nS and OnsetDelay_ms from
                  NetmorphLIFCReceptorRaw data.
     Additional Notes: The conduction delay is HillocDistance_um / Velocity_mps,
                  in um/(m/s) = 1e-6 s = 1e-3 ms. Before Dec 2026 the code used
                  a factor 1e-6, which gave delays 1000x too short.
*/

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <BG/Common/Logger/Logger.h>
#include <Simulator/Structs/Simulation.h>
#include <Simulator/Structs/RecordingElectrode.h>
#include <Simulator/Structs/CalciumImaging.h>
#include <Simulator/LIFCompartmental/LIFCNeuron.h>


struct SimulationNetmorphReceptorTest : testing::Test {
    BG::Common::Logger::LoggingSystem Logger;
    std::unique_ptr<BG::NES::Simulator::Simulation> Sim{};

    void SetUp() {
        using namespace BG::NES::Simulator;
        Sim = std::make_unique<Simulation>(&Logger);
        for (int n = 0; n < 2; n++) {
            Geometries::Box& B = Sim->Collection.AddBox();
            Compartments::LIFC C;
            C.ShapeID = B.ID;
            C.Name = "c" + std::to_string(n);
            ASSERT_GE(Sim->AddLIFCCompartment(C), 0);
            CoreStructs::LIFCNeuronStruct N{};
            N.Name = "n" + std::to_string(n);
            N.SomaCompartmentIDs = {C.ID};
            N.RestingPotential_mV = -70; N.ResetPotential_mV = -70; N.SpikeThreshold_mV = -50;
            N.MembraneResistance_MOhm = 100; N.MembraneCapacitance_pF = 100;
            // Kinetic constants must be valid (rise != decay) for the neuron to be constructed.
            N.FastAfterHyperpolarizationRise_ms = 0.5; N.FastAfterHyperpolarizationDecay_ms = 5.0;
            N.SlowAfterHyperpolarizationRise_ms = 5.0; N.SlowAfterHyperpolarizationDecay_ms = 50.0;
            N.AfterDepolarizationRise_ms = 1.0; N.AfterDepolarizationDecay_ms = 10.0;
            N.FastAfterHyperpolarizationHalfActConstant = 1.0; N.SlowAfterHyperpolarizationHalfActConstant = 1.0;
            N.FatigueRecoveryTime_ms = 100.0; N.AfterDepolarizationRecoveryTime_ms = 100.0;
            N.AdaptiveTresholdRecoveryTime_ms = 100.0; N.AdaptiveThresholdFloorRecoveryTime_ms = 100.0;
            N.RefractoryPeriod_ms = 2.0;
            ASSERT_GE(Sim->AddLIFCNeuron(N), 0);
        }
    }

    // Adds a Netmorph receptor 0 -> 1 and returns the receptor as stored.
    BG::NES::Simulator::Connections::LIFCReceptor Add(float hillock_um, float velocity_mps, float syn_delay_ms,
                                                       int quantity = 49, float g_per_receptor_nS = 0.02f) {
        using namespace BG::NES::Simulator;
        Connections::LIFCReceptor R;
        R.SourceCompartmentID = 0; R.DestinationCompartmentID = 1;
        R.Neurotransmitter = Connections::AMPA; R.Weight = 0.2;
        R.PSPRise_ms = 0.5; R.PSPDecay_ms = 3.0;
        Connections::NetmorphLIFCReceptorRaw Raw;
        Raw.ReceptorPeakConductance_nS = g_per_receptor_nS; Raw.ReceptorQuantity = quantity;
        Raw.HillocDistance_um = hillock_um; Raw.Velocity_mps = velocity_mps; Raw.SynapticDelay_ms = syn_delay_ms;
        EXPECT_GE(Sim->AddNetmorphLIFCReceptor(R, Raw), 0);
        return R;
    }
};

// 1000 um at 1 m/s takes 1 ms.
TEST_F(SimulationNetmorphReceptorTest, ConductionDelayIsInMilliseconds) {
    auto R = Add(1000.0f, 1.0f, 0.0f);
    EXPECT_NEAR(R.OnsetDelay_ms, 1.0f, 1e-5f);
}

// The NES Netmorph build defaults: 100 um at 1 m/s plus 1 ms synaptic delay = 1.1 ms.
TEST_F(SimulationNetmorphReceptorTest, NetmorphBuildDefaults) {
    auto R = Add(100.0f, 1.0f, 1.0f);
    EXPECT_NEAR(R.OnsetDelay_ms, 1.1f, 1e-5f);
}

// 1000 um at 4 m/s plus 0.25 ms synaptic delay = 0.5 ms; 0 um leaves only the synaptic delay.
TEST_F(SimulationNetmorphReceptorTest, VelocityAndSynapticDelay) {
    EXPECT_NEAR(Add(1000.0f, 4.0f, 0.25f).OnsetDelay_ms, 0.5f, 1e-5f);
    EXPECT_NEAR(Add(0.0f, 4.0f, 0.25f).OnsetDelay_ms, 0.25f, 1e-6f);
}

// PeakConductance_nS = ReceptorQuantity x ReceptorPeakConductance_nS (49 x 0.02 nS).
TEST_F(SimulationNetmorphReceptorTest, PeakConductanceFromReceptorCount) {
    EXPECT_NEAR(Add(100.0f, 1.0f, 1.0f).PeakConductance_nS, 0.98f, 1e-5f);
}
