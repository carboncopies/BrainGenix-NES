//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
     Description: Unit tests for the soma size of SC neurons.
     Additional Notes: None
     Date Created: 2027-01-01
*/

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <unistd.h>

#include <gtest/gtest.h>

#include <BG/Common/Logger/Logger.h>
#include <Simulator/Structs/Simulation.h>
#include <Simulator/SimpleCompartmental/SCNeuron.h>
#include <Simulator/Structs/RecordingElectrode.h>
#include <Simulator/Structs/CalciumImaging.h>
#include <Util/StoragePaths.h>

using namespace BG::NES::Simulator;

struct SCNeuronTest : testing::Test {
    BG::Common::Logger::LoggingSystem Logger;
    std::unique_ptr<Simulation> Sim{};
    // One folder per process: ctest runs each test as its own process, in parallel.
    std::string TestRoot = "/tmp/nes-sc-neuron-unit-test-" + std::to_string(::getpid());
    std::string PreviousOutputBase{};

    void SetUp() override {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
        Sim = std::make_unique<Simulation>(&Logger);
        Sim->OwnerUsername = "sc-neuron-test";
    }

    void TearDown() override {
        std::error_code Error;
        std::filesystem::remove_all(TestRoot, Error);
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
    }

    //! SC neuron with one spherical soma compartment of this radius at each x.
    int AddCell(const std::vector<float> & SomaX_um, float Radius_um) {
        CoreStructs::SCNeuronStruct N{};
        N.Name = "test-sc";
        for (float X : SomaX_um) {
            auto & S = Sim->Collection.AddSphere(Geometries::Vec3D(X, 0.0f, 0.0f), Radius_um);
            Compartments::BS C{};
            C.ShapeID = S.ID;
            EXPECT_GE(Sim->AddSCCompartment(C, SCNEURONS), 0);
            N.SomaCompartmentIDs.push_back(C.ID);
        }
        return Sim->AddSCNeuron(N);
    }
};

// The radius used to come from the (empty) list of LIFC compartments.
TEST_F(SCNeuronTest, test_SomaRadiusOfOneSphere) {
    ASSERT_EQ(AddCell({10.0f}, 5.0f), 0);
    ASSERT_EQ(AddCell({50.0f}, 3.0f), 1);
    EXPECT_NEAR(Sim->Neurons.at(0)->GetSomaRadius(), 5.0f, 1e-4f);
    EXPECT_NEAR(Sim->Neurons.at(1)->GetSomaRadius(), 3.0f, 1e-4f);
    auto Positions = Sim->GetSomaPositionsJSON();
    EXPECT_NEAR(Positions["SomaRadius"][1].get<float>(), 3.0f, 1e-4f);
}

TEST_F(SCNeuronTest, test_SomaRadiusOfSeveralSpheres) {
    ASSERT_EQ(AddCell({0.0f, 6.0f}, 5.0f), 0); // from -5 to 11 um: half of 16 um
    EXPECT_NEAR(Sim->Neurons.at(0)->GetSomaRadius(), 8.0f, 1e-4f);
}

// Only the first corner used to be set, the second kept what was in memory.
TEST(BoundingBoxTest, test_SingularityHasNoSize) {
    BoundingBox BB;
    for (int i = 0; i < 3; i++) BB.bb_point1[i] = BB.bb_point2[i] = 7.0f;
    BB.Singularity();
    EXPECT_EQ(BB.LargestDim(), 0.0f);
    for (float Dim : BB.Dims()) EXPECT_EQ(Dim, 0.0f);
}
