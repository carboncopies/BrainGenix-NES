//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Unit tests for the Netmorph -> NES (LIFC, and SC) conversion: every
                 neurite segment is stored once, with its axon/dendrite label,
                 receptors connect axon to dendrite compartments, colocated
                 receptors share one synapse shape, and ModelSave/ModelLoad
                 keep all of that.
    Additional Notes: Grows a small network (3 regions of 3 cells) with
                 Netmorph, which takes a few seconds.
    Date Created: 2026-12-15
*/

#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <unistd.h>

#include <gtest/gtest.h>

#include <BG/Common/Logger/Logger.h>
#include <Netmorph/NetmorphManagerThread.h>
#include <Netmorph/NetmorphParameters.h>
#include <synapse_structure.hh>
#include <Simulator/LIFCompartmental/LIFCNeuron.h>
#include <Simulator/SimpleCompartmental/SCNeuron.h>
#include <Simulator/Structs/Simulation.h>
#include <Simulator/Structs/RecordingElectrode.h>
#include <Simulator/Structs/CalciumImaging.h>
#include <Util/StoragePaths.h>

namespace {

// Reduced from BrainEmulationChallenge src/models/xor_lifcnm/nesvbp-xor-res-sep-targets:
// three regions of three cells (PyrIn -> Int, PyrMid; Int -> PyrMid).
const char* SmallLIFCModel = R"(
days=20;
dt=100;
randomseed=20240728;
enable_completion_requirements=false;
pia_attraction_repulsion_hypothesis=true;
use_specified_basal_direction=true;
specified_basal_direction_relx=0.001;
specified_basal_direction_rely=0;
specified_basal_direction_relz=-1;
pyramidal.min_basal=4;
pyramidal.max_basal=8;
pyramidal.basal.minangle=0;
pyramidal.basal.maxangle=1.5;
pyramidal.basal.force_model=surface_division;
all_axons.L0=15,25;
shape=regions;
regions=PyrIn Int PyrMid;
inputs=PyrIn;
PyrIn.shape=disc;
PyrIn.neurons=0;
PyrIn.pyramidal=3;
PyrIn.interneuron=0;
PyrIn.minneuronseparation=10;
PyrIn.centerX=0;
PyrIn.centerZ=-300;
PyrIn.shape.radius=60;
PyrIn.shape.thickness=20;
Int.shape=disc;
Int.neurons=0;
Int.pyramidal=0;
Int.interneuron=3;
Int.minneuronseparation=10;
Int.centerX=150;
Int.centerZ=-500;
Int.shape.radius=60;
Int.shape.thickness=20;
PyrMid.shape=disc;
PyrMid.neurons=0;
PyrMid.pyramidal=3;
PyrMid.interneuron=0;
PyrMid.minneuronseparation=10;
PyrMid.centerX=0;
PyrMid.centerZ=-700;
PyrMid.shape.radius=60;
PyrMid.shape.thickness=20;
environment_physics=pia;
pia.physical_boundary=spherical;
pia.spherical_center=0,0,-50000;
pia.spherical_radius=50000;
pia.spherical_maxrange=100;
pia.spherical_c_repulse=0.2;
arbor_elongation_model=van_Pelt;
growth_F=0.39;
growth_nu0=0.00013889;
F_competes_with=same_arbor;
terminal_segment_elongation_model=BESTL;
tsem.PDF=delta;
elongation_rate_initialization_model=length_distribution;
branching_model=van_Pelt;
min_node_interval=2.0;
branch_angle_model=Balanced_Forces;
TSTM=linear_rate;
turn_separation=5.0;
direction_model=segment_history_tension;
veeranglemin=0.0;
veeranglemax=0.75;
dirhistory_selection=none;
all_axons.direction_model=segment_history_tension;
all_axons.dm_label=axondm;
all_axons.axondm.dm_weight=0.4;
all_axons.axondm.direction_model=cell_attraction;
all_axons.axondm.neuron_specific_attraction_switch=true;
all_axons.axondm.single_attractor_per_growthcone=true;
detailed_chemical_factors=true;
soma_attraction_weight=0.0;
Int.attractors=NGF_Int;
PyrMid.attractors=NGF_PyrMid;
PyrIn.attractedto=NGF_PyrMid NGF_Int;
Int.attractedto=NGF_PyrMid;
all_axons.arbor_elongation_model=van_Pelt;
all_axons.growth_nu0=0.0005208333;
all_axons.growth_F=0.16;
all_axons.F_competes_with=same_arbor;
all_axons.elongation_rate_initialization_model=nonnorm_BESTL_length_distribution;
all_axons.eri.PDF=normal;
all_axons.eri.PDF.mean=0.00021367265496506256;
all_axons.eri.PDF.std=0.0003978;
all_axons.branching_model=van_Pelt;
all_axons.B_inf=13.21658;
all_axons.E_competes_with=same_arbor;
all_axons.E=0.319251;
all_axons.tau=1681541;
all_axons.TSBM=van_Pelt;
all_axons.S=-0.20538;
all_dendrites.terminal_segment_elongation_model=nonnorm_BESTL;
all_dendrites.tsem.PDF=delta;
all_dendrites.tsem.PDF.value=0;
all_dendrites.tsem.branch.PDF=normal;
all_dendrites.tsem.branch.PDF.mean=6;
all_dendrites.tsem.branch.PDF.std=5;
all_dendrites.elongation_rate_initialization_model=nonnorm_BESTL_length_distribution;
all_dendrites.eri.PDF=normal;
all_dendrites.eri.PDF.mean=0.0000914464;
all_dendrites.eri.PDF.std=0.0000365786;
all_dendrites.branching_model=van_Pelt;
all_dendrites.B_inf=5.0;
all_dendrites.tau=259680;
all_dendrites.E_competes_with=same_arbor;
all_dendrites.E=0.73;
all_dendrites.TSBM=van_Pelt;
D_synmax.pyramidal.pyramidal=2.0;
D_synmax.pyramidal.interneuron=2.0;
D_synmax.interneuron.pyramidal=2.0;
fibreswithturns=true;
branchatinitlength=false;
branchinsegment=true;
Abranchesatturns=false;
Dbranchesatturns=false;
candidate_synapses=true;
fibrediameter=true;
neurite_diameter_model=rall;
ndm.d_max=10.0;
sample_dt=4320;
statsattr_collect_statistics=false;
outattr_show_progress=false;
outattr_make_full_Txt=true;
outattr_Txt_sequence=false;
outattr_Txt_separate_files=true;
outattr_track_synaptogenesis=true;
outattr_track_nodegenesis=true;
outattr_show_stats=false;
NES_output=true;
outattr_show_figure=false;
figattr_make_full_Fig=false;
figuresequence=false;
)";

//! Counts the dendrite or the axon segments of one Netmorph neuron.
class CountSegments: public fibre_tree_op {
public:
    size_t Count = 0;
    explicit CountSegments(bool Axons) { do_dendrites = !Axons; do_axons = Axons; }
    void op(fibre_segment*) override { Count++; }
};

//! Collects Netmorph's synapses: their structures (morphological synapses) and types.
class CollectSynapses: public synapse_tree_op {
public:
    std::set<const void*> Structures;
    std::map<int, size_t> CountByType;
    void op(synapse* s) override {
        Structures.insert(s->Structure());
        CountByType[s->type_ID()]++;
    }
};

//! Compares the cylinder of each neurite segment with Netmorph's diameters.
template <class CompartmentVec>
class CheckCylinderRadii: public fibre_tree_op {
public:
    BG::NES::Simulator::Simulation& Sim;
    const CompartmentVec& Compartments;
    size_t Count = 0, Mismatches = 0, WithoutDiameter = 0;
    CheckCylinderRadii(BG::NES::Simulator::Simulation& _Sim, const CompartmentVec& _Compartments): Sim(_Sim), Compartments(_Compartments) {}
    void op(fibre_segment* fs) override {
        Count++;
        if (fs->Diameter() <= 0.0) { WithoutDiameter++; return; }
        auto& C = Sim.Collection.GetCylinder(Compartments.at(fs->cache.i).ShapeID);
        // End 0 has the parent's diameter; a root segment has its own at both ends.
        double Diameter0 = fs->Parent() ? fs->Parent()->Diameter() : fs->Diameter();
        if ((std::abs(2.0*C.End1Radius_um - fs->Diameter()) > 1.0e-4) || (std::abs(2.0*C.End0Radius_um - Diameter0) > 1.0e-4)) Mismatches++;
    }
};

//! Expected onset delay of each synapse, in the order in which NES makes the
//! receptors. The path is found by walking back from the synapse to the soma.
class ExpectedOnsetDelays: public synapse_tree_op {
public:
    struct Speed { double Velocity_mps, SynapticDelay_ms; };
    std::map<std::string, Speed> ByRegion;
    regionslist& Regions;
    std::vector<double> Delay_ms, Path_um;
    ExpectedOnsetDelays(network& Net, std::map<std::string, Speed> _ByRegion): ByRegion(_ByRegion), Regions(Net.Regions()) {}
    void op(synapse* s) override {
        fibre_segment* fs = s->Structure()->AxonSegment();
        // The synapse is on its axon segment, so the first part is a straight line.
        spatial First(s->Structure()->P0); First -= fs->P0;
        double Path = std::sqrt(First.X()*First.X() + First.Y()*First.Y() + First.Z()*First.Z());
        while ((fs = fs->Parent())) Path += fs->Length();
        const Speed& S = ByRegion.at(Regions.el(Regions.find(*(s->Presynaptic_Neuron())))->Name().chars());
        Path_um.push_back(Path);
        Delay_ms.push_back(S.SynapticDelay_ms + 1.0e-3*Path/S.Velocity_mps); // um/(m/s) = 1e-3 ms
    }
};

//! Per-neuron compartment lists, from the LIFC neurons' build data.
struct NeuronLists {
    std::vector<int> Soma, Dendrites, Axons;
};

std::vector<NeuronLists> GetLists(BG::NES::Simulator::Simulation& Sim) {
    std::vector<NeuronLists> Lists;
    for (auto& N : Sim.Neurons) {
        auto* L = static_cast<BG::NES::Simulator::LIFCNeuron*>(N.get());
        Lists.push_back({L->build_data.SomaCompartmentIDs, L->build_data.DendriteCompartmentIDs, L->build_data.AxonCompartmentIDs});
    }
    return Lists;
}

} // namespace

//! The network is grown and converted once for all tests of this suite.
struct NetmorphConversionTest : testing::Test {
    static inline BG::Common::Logger::LoggingSystem* Logger_ = nullptr;
    static inline std::unique_ptr<BG::NES::Simulator::Simulation> Sim_{};
    static inline std::unique_ptr<BG::NES::Simulator::NetmorphParameters> Params_{};
    static inline std::string PreviousOutputBase{};
    // One folder per process: ctest runs each test as its own process, in parallel.
    static inline const std::string TestRoot = "/tmp/nes-netmorph-conversion-unit-test-" + std::to_string(::getpid());

    BG::Common::Logger::LoggingSystem& Logger = *Logger_;
    std::unique_ptr<BG::NES::Simulator::Simulation>& Sim = Sim_;
    std::unique_ptr<BG::NES::Simulator::NetmorphParameters>& Params = Params_;

    static void SetUpTestSuite() {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
        Logger_ = new BG::Common::Logger::LoggingSystem;
        Sim_ = std::make_unique<BG::NES::Simulator::Simulation>(Logger_);
        Sim_->OwnerUsername = "netmorph-conversion-test";
        Sim_->SimNeuronClass = BG::NES::Simulator::LIFCNEURONS;

        std::filesystem::create_directories(TestRoot + "/netmorph");
        Params_ = std::make_unique<BG::NES::Simulator::NetmorphParameters>();
        Params_->Sim = Sim_.get();
        Params_->ModelContent = SmallLIFCModel;
        Params_->OutputDirectory = TestRoot + "/netmorph/";
        Params_->BlenderExecPath = "";
        Params_->Progress_percent = 0;
        BG::NES::Simulator::ExecuteNetmorphOperation(Logger_, Params_.get());
    }

    static void TearDownTestSuite() {
        Params_.reset(); // Netmorph network before the simulation that refers to it
        Sim_.reset();
        delete Logger_;
        Logger_ = nullptr;
        std::error_code Error;
        std::filesystem::remove_all(TestRoot, Error);
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
    }
};

TEST_F(NetmorphConversionTest, test_EachNeuriteSegmentOnceWithItsLabel) {
    ASSERT_TRUE(Params->Result.Status);
    network& Net = *(Params->Result.net);
    std::vector<NeuronLists> Lists = GetLists(*Sim);
    ASSERT_EQ(Lists.size(), 9u);

    // NES builds its neurons in Netmorph's neuron list order.
    size_t k = 0;
    size_t TotalSegments = 0;
    PLL_LOOP_FORWARD(neuron, Net.PLLRoot<neuron>::head(), 1) {
        ASSERT_LT(k, Lists.size());
        CountSegments Dendrites(false), Axons(true);
        e->tree_op(Dendrites);
        e->tree_op(Axons);
        EXPECT_EQ(Lists[k].Dendrites.size(), Dendrites.Count) << "neuron " << k;
        EXPECT_EQ(Lists[k].Axons.size(), Axons.Count) << "neuron " << k;
        EXPECT_GT(Axons.Count, 0u) << "neuron " << k;
        TotalSegments += Dendrites.Count + Axons.Count;
        k++;
    }
    EXPECT_EQ(k, Lists.size());

    // No compartment is listed twice, in one neuron or across neurons.
    std::set<int> Seen;
    for (auto& L : Lists) {
        for (auto* V : {&L.Soma, &L.Dendrites, &L.Axons}) {
            for (int ID : *V) EXPECT_TRUE(Seen.insert(ID).second) << "compartment " << ID << " listed twice";
        }
    }
    EXPECT_EQ(Sim->LIFCCompartments.size(), Lists.size() + TotalSegments);
}

TEST_F(NetmorphConversionTest, test_ReceptorsConnectAxonToDendriteAndShareSynapseShapes) {
    ASSERT_TRUE(Params->Result.Status);
    std::vector<NeuronLists> Lists = GetLists(*Sim);
    std::set<int> AxonComps, DendriteComps;
    for (auto& L : Lists) {
        AxonComps.insert(L.Axons.begin(), L.Axons.end());
        DendriteComps.insert(L.Dendrites.begin(), L.Dendrites.end());
    }

    CollectSynapses Synapses;
    Params->Result.net->synapse_op(Synapses);
    ASSERT_GT(Sim->LIFCReceptors.size(), 0u) << "the test network must form synapses";

    std::set<std::pair<int, int>> ShapeAndType; // a receptor type occurs once per synapse shape
    std::set<int> Shapes;
    for (auto& R : Sim->LIFCReceptors) {
        EXPECT_TRUE(AxonComps.count(R->SourceCompartmentID)) << "receptor " << R->ID << " source is not an axon compartment";
        EXPECT_TRUE(DendriteComps.count(R->DestinationCompartmentID)) << "receptor " << R->ID << " target is not a dendrite compartment";
        EXPECT_TRUE(ShapeAndType.insert({R->ShapeID, int(R->Neurotransmitter)}).second)
            << "receptor type " << R->Neurotransmitter << " repeated at synapse shape " << R->ShapeID;
        Shapes.insert(R->ShapeID);
    }
    // One shape per morphological synapse (Netmorph synapse_structure), shared by its receptors.
    EXPECT_EQ(Shapes.size(), Synapses.Structures.size());
    EXPECT_EQ(Sim->LIFCReceptors.size(), [&]{ size_t n = 0; for (auto& [t, c] : Synapses.CountByType) n += c; return n; }());
}

TEST_F(NetmorphConversionTest, test_OnsetDelayFollowsTheAxon) {
    ASSERT_TRUE(Params->Result.Status);
    ExpectedOnsetDelays Expected(*(Params->Result.net), {{"PyrIn", {0.37, 0.6}}, {"PyrMid", {0.37, 0.6}}, {"Int", {1.45, 0.6}}});
    Params->Result.net->synapse_op(Expected);
    ASSERT_GT(Expected.Delay_ms.size(), 0u);
    ASSERT_EQ(Expected.Delay_ms.size(), Sim->LIFCReceptors.size());
    std::set<float> Distinct;
    std::map<int, float> DelayOfShape;
    for (size_t i = 0; i < Expected.Delay_ms.size(); i++) {
        const auto& R = *(Sim->LIFCReceptors[i]);
        EXPECT_NEAR(R.OnsetDelay_ms, Expected.Delay_ms[i], 1.0e-3) << "receptor " << i << ", path " << Expected.Path_um[i] << " um";
        Distinct.insert(R.OnsetDelay_ms);
        // Receptors of one synapse (AMPA and NMDA) have the same delay.
        auto It = DelayOfShape.emplace(R.ShapeID, R.OnsetDelay_ms).first;
        EXPECT_FLOAT_EQ(It->second, R.OnsetDelay_ms);
    }
    EXPECT_GT(Distinct.size(), DelayOfShape.size()/2);
}

namespace {

//! Grows the small network with extra lines in the model file, and hands the result to _Check.
template <class CheckFunction>
void GrowWith(BG::Common::Logger::LoggingSystem& Logger, const std::string& TestRoot, const std::string& ExtraLines, CheckFunction _Check) {
    BG::NES::Simulator::Simulation Sim(&Logger);
    Sim.OwnerUsername = "netmorph-conversion-test";
    Sim.SimNeuronClass = BG::NES::Simulator::LIFCNEURONS;
    BG::NES::Simulator::NetmorphParameters Params;
    Params.Sim = &Sim;
    Params.ModelContent = std::string(SmallLIFCModel) + ExtraLines;
    Params.OutputDirectory = TestRoot + "/netmorph-extra/";
    std::filesystem::create_directories(Params.OutputDirectory);
    Params.Progress_percent = 0;
    BG::NES::Simulator::ExecuteNetmorphOperation(&Logger, &Params);
    ASSERT_TRUE(Params.Result.Status);
    ASSERT_GT(Sim.LIFCReceptors.size(), 0u);
    _Check(Sim, *(Params.Result.net));
}

} // namespace

// A region goes before a type. Values that make no sense are ignored.
TEST_F(NetmorphConversionTest, test_OnsetDelaySettingsByTypeAndRegion) {
    GrowWith(Logger, TestRoot, "conduction_velocity.pyramidal=0.25;\nconduction_velocity.PyrMid=0.5;\nsynaptic_delay.Int=0.0;\n"
                               "synaptic_delay.pyramidal=1.0;\nconduction_velocity.interneuron=0;\nconduction_velocity.NoSuchRegion=3;\n",
        [](BG::NES::Simulator::Simulation& S, network& Net) {
            ExpectedOnsetDelays Expected(Net, {{"PyrIn", {0.25, 1.0}}, {"PyrMid", {0.5, 1.0}}, {"Int", {1.45, 0.0}}});
            Net.synapse_op(Expected);
            ASSERT_EQ(Expected.Delay_ms.size(), S.LIFCReceptors.size());
            for (size_t i = 0; i < Expected.Delay_ms.size(); i++) EXPECT_NEAR(S.LIFCReceptors[i]->OnsetDelay_ms, Expected.Delay_ms[i], 1.0e-3);
        });
}

// The delay of NES until 1.12 for every synapse: 1 ms + 100 um at 1 m/s.
TEST_F(NetmorphConversionTest, test_OnsetDelayFixed) {
    for (std::string Line : {"axon_delay=fixed;\n", "netmorph_compat=2026.11;\n"}) {
        GrowWith(Logger, TestRoot, Line, [&](BG::NES::Simulator::Simulation& S, network&) {
            for (auto& R : S.LIFCReceptors) EXPECT_NEAR(R->OnsetDelay_ms, 1.1f, 1.0e-5f) << Line;
        });
    }
}

TEST_F(NetmorphConversionTest, test_ModelSaveLoadKeepsLabelsAndReceptors) {
    ASSERT_TRUE(Params->Result.Status);
    std::vector<NeuronLists> Before = GetLists(*Sim);

    ASSERT_TRUE(Sim->SaveModel("netmorph-conversion-roundtrip"));
    auto Loaded = std::make_unique<BG::NES::Simulator::Simulation>(&Logger);
    Loaded->OwnerUsername = Sim->OwnerUsername;
    ASSERT_TRUE(Loaded->LoadModel("netmorph-conversion-roundtrip"));

    std::vector<NeuronLists> After = GetLists(*Loaded);
    ASSERT_EQ(After.size(), Before.size());
    for (size_t k = 0; k < Before.size(); k++) {
        EXPECT_EQ(After[k].Soma, Before[k].Soma) << "neuron " << k;
        EXPECT_EQ(After[k].Dendrites, Before[k].Dendrites) << "neuron " << k;
        EXPECT_EQ(After[k].Axons, Before[k].Axons) << "neuron " << k;
    }
    ASSERT_EQ(Loaded->LIFCReceptors.size(), Sim->LIFCReceptors.size());
    for (size_t i = 0; i < Sim->LIFCReceptors.size(); i++) {
        EXPECT_EQ(Loaded->LIFCReceptors[i]->SourceCompartmentID, Sim->LIFCReceptors[i]->SourceCompartmentID);
        EXPECT_EQ(Loaded->LIFCReceptors[i]->DestinationCompartmentID, Sim->LIFCReceptors[i]->DestinationCompartmentID);
        EXPECT_EQ(Loaded->LIFCReceptors[i]->ShapeID, Sim->LIFCReceptors[i]->ShapeID);
        EXPECT_EQ(Loaded->LIFCReceptors[i]->Neurotransmitter, Sim->LIFCReceptors[i]->Neurotransmitter);
        EXPECT_FLOAT_EQ(Loaded->LIFCReceptors[i]->Weight, Sim->LIFCReceptors[i]->Weight);
        EXPECT_FLOAT_EQ(Loaded->LIFCReceptors[i]->PeakConductance_nS, Sim->LIFCReceptors[i]->PeakConductance_nS);
    }
    EXPECT_EQ(Loaded->LIFCCompartments.size(), Sim->LIFCCompartments.size());
    EXPECT_EQ(Loaded->Regions.size(), Sim->Regions.size());

    // Version 1: names, Netmorph origins and compartment parents.
    ASSERT_EQ(Loaded->NeuronOrigins.size(), Sim->Neurons.size());
    for (size_t k = 0; k < Sim->Neurons.size(); k++) {
        auto* B = static_cast<BG::NES::Simulator::LIFCNeuron*>(Sim->Neurons[k].get());
        auto* A = static_cast<BG::NES::Simulator::LIFCNeuron*>(Loaded->Neurons[k].get());
        EXPECT_EQ(A->build_data.Name, B->build_data.Name);
        EXPECT_EQ(Loaded->NeuronOrigins[k].NetmorphIndex, Sim->NeuronOrigins[k].NetmorphIndex);
        EXPECT_EQ(Loaded->NeuronOrigins[k].NetmorphLabel, Sim->NeuronOrigins[k].NetmorphLabel);
        EXPECT_EQ(Loaded->NeuronOrigins[k].MorphologicalType, Sim->NeuronOrigins[k].MorphologicalType);
    }
    std::vector<int> ParentsBefore = Sim->CompartmentParentIDs;
    ParentsBefore.resize(Sim->LIFCCompartments.size(), -1);
    EXPECT_EQ(Loaded->CompartmentParentIDs, ParentsBefore);
}

TEST_F(NetmorphConversionTest, test_ReadableNamesAndNetmorphOrigins) {
    ASSERT_TRUE(Params->Result.Status);
    network& Net = *(Params->Result.net);
    ASSERT_EQ(Sim->NeuronOrigins.size(), Sim->Neurons.size());
    std::map<std::string, int> InRegion;
    std::set<std::string> Names;
    size_t k = 0;
    PLL_LOOP_FORWARD(neuron, Net.PLLRoot<neuron>::head(), 1) {
        ASSERT_LT(k, Sim->Neurons.size());
        int r = Net.Regions().find(*e);
        std::string Region = (r >= 0) ? std::string(Net.Regions().el(r)->Name().chars()) : "universal";
        std::string Expected = Region + "-" + std::to_string(InRegion[Region]++);
        auto* N = static_cast<BG::NES::Simulator::LIFCNeuron*>(Sim->Neurons[k].get());
        EXPECT_EQ(N->build_data.Name, Expected) << "neuron " << k;
        Names.insert(N->build_data.Name);
        EXPECT_EQ(Sim->NeuronOrigins[k].NetmorphIndex, int(k));
        EXPECT_EQ(Sim->NeuronOrigins[k].NetmorphLabel, std::string(e->label().chars()));
        EXPECT_EQ(Sim->NeuronOrigins[k].MorphologicalType, std::string(e->TypeChars()));
        k++;
    }
    EXPECT_EQ(Names, (std::set<std::string>{"PyrIn-0", "PyrIn-1", "PyrIn-2", "Int-0", "Int-1", "Int-2", "PyrMid-0", "PyrMid-1", "PyrMid-2"}));
}

TEST_F(NetmorphConversionTest, test_CompartmentParentsFollowTheNeuriteTrees) {
    ASSERT_TRUE(Params->Result.Status);
    network& Net = *(Params->Result.net);
    std::vector<NeuronLists> Lists = GetLists(*Sim);
    auto Parent = [&](int c) { return (size_t(c) < Sim->CompartmentParentIDs.size()) ? Sim->CompartmentParentIDs[c] : -1; };
    size_t k = 0;
    PLL_LOOP_FORWARD(neuron, Net.PLLRoot<neuron>::head(), 1) {
        ASSERT_LT(k, Lists.size());
        const NeuronLists& L = Lists[k];
        ASSERT_EQ(L.Soma.size(), 1u);
        int Soma = L.Soma[0];
        EXPECT_EQ(Parent(Soma), -1);
        for (auto [List, Trees] : {std::make_pair(&L.Dendrites, e->InputStructure()->length()),
                                   std::make_pair(&L.Axons, e->OutputStructure()->length())}) {
            std::set<int> Same(List->begin(), List->end());
            size_t Roots = 0;
            for (int c : *List) {
                int p = Parent(c);
                if (p == Soma) { Roots++; continue; }
                EXPECT_TRUE(Same.count(p)) << "compartment " << c << " has parent " << p << " outside its tree";
                EXPECT_LT(p, c) << "parents are built before their branches";
            }
            EXPECT_EQ(Roots, size_t(Trees)) << "neuron " << k << ": one root segment per tree";
        }
        k++;
    }
}

TEST_F(NetmorphConversionTest, test_CylinderRadiiAreHalfTheNetmorphDiameters) {
    ASSERT_TRUE(Params->Result.Status);
    CheckCylinderRadii Check(*Sim, Sim->LIFCCompartments);
    Params->Result.net->tree_op(Check);
    EXPECT_GT(Check.Count, 0u);
    EXPECT_EQ(Check.WithoutDiameter, 0u);
    EXPECT_EQ(Check.Mismatches, 0u) << "of " << Check.Count << " segments";
}

//! The same network, converted to SC neurons.
struct NetmorphSCConversionTest : testing::Test {
    static inline BG::Common::Logger::LoggingSystem* Logger_ = nullptr;
    static inline std::unique_ptr<BG::NES::Simulator::Simulation> Sim_{};
    static inline std::unique_ptr<BG::NES::Simulator::NetmorphParameters> Params_{};
    static inline std::string PreviousOutputBase{};
    static inline const std::string TestRoot = "/tmp/nes-netmorph-sc-conversion-unit-test-" + std::to_string(::getpid());

    std::unique_ptr<BG::NES::Simulator::Simulation>& Sim = Sim_;
    std::unique_ptr<BG::NES::Simulator::NetmorphParameters>& Params = Params_;

    static void SetUpTestSuite() {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
        Logger_ = new BG::Common::Logger::LoggingSystem;
        Sim_ = std::make_unique<BG::NES::Simulator::Simulation>(Logger_);
        Sim_->OwnerUsername = "netmorph-sc-conversion-test";
        Sim_->SimNeuronClass = BG::NES::Simulator::SCNEURONS;
        std::filesystem::create_directories(TestRoot + "/netmorph");
        Params_ = std::make_unique<BG::NES::Simulator::NetmorphParameters>();
        Params_->Sim = Sim_.get();
        Params_->ModelContent = SmallLIFCModel;
        Params_->OutputDirectory = TestRoot + "/netmorph/";
        Params_->BlenderExecPath = "";
        Params_->Progress_percent = 0;
        BG::NES::Simulator::ExecuteNetmorphOperation(Logger_, Params_.get());
    }

    static void TearDownTestSuite() {
        Params_.reset();
        Sim_.reset();
        delete Logger_;
        Logger_ = nullptr;
        std::error_code Error;
        std::filesystem::remove_all(TestRoot, Error);
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
    }
};

TEST_F(NetmorphSCConversionTest, test_ConversionCheckPassesAndSynapseShapesAreShared) {
    ASSERT_TRUE(Params->Result.Status); // includes the conversion check
    ASSERT_EQ(Sim->Neurons.size(), 9u);
    CollectSynapses Synapses;
    Params->Result.net->synapse_op(Synapses);
    ASSERT_GT(Sim->Receptors.size(), 0u);
    std::set<int> Shapes;
    for (auto& R : Sim->Receptors) Shapes.insert(R->ShapeID);
    EXPECT_EQ(Shapes.size(), Synapses.Structures.size()); // one box per morphological synapse
    auto* N = static_cast<BG::NES::Simulator::SCNeuron*>(Sim->Neurons[0].get());
    EXPECT_NE(N->build_data.Name.find('-'), std::string::npos) << N->build_data.Name;
    EXPECT_EQ(Sim->NeuronOrigins.size(), 9u);
}

TEST_F(NetmorphSCConversionTest, test_CylinderRadiiAreHalfTheNetmorphDiameters) {
    ASSERT_TRUE(Params->Result.Status);
    CheckCylinderRadii Check(*Sim, Sim->BSCompartments);
    Params->Result.net->tree_op(Check);
    EXPECT_GT(Check.Count, 0u);
    EXPECT_EQ(Check.WithoutDiameter, 0u);
    EXPECT_EQ(Check.Mismatches, 0u) << "of " << Check.Count << " segments";
}
