//=================================//
// This file is part of BrainGenix //
//=================================//


// Standard Libraries (BG convention: use <> instead of "")
#include <algorithm>
#include <cmath>
#include <vector>
#include <memory>
#include <cstring>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <Include/Netmorph.h>
#include <Include/Embeddable.h>
#include <global.hh>
#include <network.hh>
#include <synapse_structure.hh>
#include <synapse_formation_model.hh>
#include <fibre_structure.hh>
//#include <diagnostic.hh>
//#include <Sampled_Output.hh>
//#include <Txt_Object.hh>
//#include <prepost_structure.hh>
//#include <synapse.hh>
//#include <synapse_formation_model.hh>
//#include <axon_direction_model.hh>
//#include <environment_physics.hh>
//#include <slice.hh>
//#include <event.hh>

// Internal Libraries (BG convention: use <> instead of "")
#include <Netmorph/NetmorphManagerThread.h>
#include <Util/Metadata.h>

#include <chrono>
#include <filesystem>
#include <Simulator/Geometries/Sphere.h>
#include <Simulator/Structs/BS.h>
#include <Simulator/Structs/Neuron.h>
#include <Simulator/Structs/Simulation.h>
#include <Simulator/SimpleCompartmental/SCNeuron.h>
#include <Simulator/LIFCompartmental/LIFCNeuron.h>


namespace BG {
namespace NES {
namespace Simulator {

class Nm2NESLogging: public Netmorph2NESLogging {
protected:
    BG::Common::Logger::LoggingSystem& logger;
public:
    Nm2NESLogging(BG::Common::Logger::LoggingSystem& _logger): logger(_logger) {}

    virtual void error(const std::string & msg) {
        error_str += msg;
        num_errors++;
        logger.Log(msg, 7);
    }
    virtual void warning(const std::string & msg) {
        logger.Log(msg, 6);
    }
    virtual void report(const std::string & msg) {
        logger.Log(msg, 3);
    }
    virtual void progress(const std::string & msg) {
        logger.Log(msg, 5);
    }
};

#define NETMORPH_PARAMS_FAIL(msg) { \
        _Params.Sim->Logger_->Log(msg, 7); \
        _Params.Result.Status = false; \
        _Params.Progress_percent = 100; \
    }

#define NETMORPH_PARAMS_SUCCESS(msg) { \
        _Params.Sim->Logger_->Log(msg, 5); \
        _Params.Result.Status = true; \
        _Params.Progress_percent = 100; \
    }

/**
 * @brief Set the end radii of a neurite cylinder from Netmorph's fibre diameters.
 * Segments without a diameter (no neurite_diameter_model) get a radius of 1 um.
 */
static void SetNeuriteRadii(Geometries::Cylinder& S, fibre_segment* fs) {
    S.End1Radius_um = fs->Diameter() <= 0.0 ? 1.0 : 0.5*fs->Diameter();
    S.End0Radius_um = S.End1Radius_um;
    if (fs->Parent() && (fs->Parent()->Diameter() > 0.0)) S.End0Radius_um = 0.5*fs->Parent()->Diameter();
}

/**
 * @brief Recursively reach from the a root node at the soma down to the growth cones
 * at the ends of terminal segments, while building NES neurite segment components
 * along the branching tree.
 * 
 * Notes:
 * 1. The Netmorph fiber structure class `solid_fibre_segment` is not yet
 *    acively integrated for use in model growth. Consequently, Netmorph
 *    does not provide its R0 and R1 dual segment radii. Instead, we have
 *    to make do with the single `diameter` parameter of `fibre_segment`
 *    that is optionally calculated using the "neurite_diameter_model"
 *    settings. To make that work, we apply the following protocol:
 *    a) If a segment is a root segment then R0=R1=diameter/2.
 *    b) Otherwise, R0=parent->diameter/2, R1=diameter/2.
 */
class NeuriteBuild: public fibre_tree_op {
public:
    bool IsAxon;
    NetmorphParameters& _Params;
    CoreStructs::SCNeuronStruct& N;
    size_t num_errors = 0;
    NeuriteBuild(bool _IsAxon, NetmorphParameters& Params, CoreStructs::SCNeuronStruct& _N): IsAxon(_IsAxon), _Params(Params), N(_N) {
        // neuron::tree_op() traverses the dendrite trees if do_dendrites and
        // the axon trees if do_axons, and both default to true. Without this
        // restriction each of the two builds (dendrites_build, axons_build)
        // visits every neurite of the neuron, so every cylinder was stored
        // twice, once per compartment list, and the axon/dendrite label of
        // a segment was lost (the second, "axon" pass also overwrote
        // fs->cache.i, which the receptors then referenced).
        // Same pattern as Neurites2Obj in Netmorph's add_neuron_neurites().
        do_dendrites = !_IsAxon;
        do_axons = _IsAxon;
    }
    virtual void op(fibre_segment* fs) {
        //*** MAYBE FIX REPEATED NAMES

        // Build neurite cylinder.
        Geometries::Cylinder S;
        SetNeuriteRadii(S, fs);
        S.End0Pos_um.x = fs->P0.X();
        S.End0Pos_um.y = fs->P0.Y();
        S.End0Pos_um.z = fs->P0.Z();
        S.End1Pos_um.x = fs->P1.X();
        S.End1Pos_um.y = fs->P1.Y();
        S.End1Pos_um.z = fs->P1.Z();
        S.Name = "cyl-"+N.Name;

        S.ID = _Params.Sim->AddCylinder(S);

        // Build neurite compartment.
        Compartments::BS C;
        C.ShapeID = S.ID;
        C.MembranePotential_mV = N.MembranePotential_mV;
        C.RestingPotential_mV = N.RestingPotential_mV;
        C.SpikeThreshold_mV = N.SpikeThreshold_mV;
        C.AfterHyperpolarizationAmplitude_mV = N.AfterHyperpolarizationAmplitude_mV;
        C.DecayTime_ms = N.DecayTime_ms;
        if (IsAxon) {
            C.Name = "axon-"+N.Name;
        } else {
            C.Name = "dendrite-"+N.Name;
        }
        if (_Params.Sim->AddSCCompartment(C, SCNEURONS)<0) { // invalid C.ID
            num_errors++;
            NETMORPH_PARAMS_FAIL("RecursiveDendriteBuild failed: Missing Cylinder for neurite compartment build.");
        } else { // valid C.ID
            if (IsAxon) {
                N.AxonCompartmentIDs.emplace_back(C.ID);
            } else {
                N.DendriteCompartmentIDs.emplace_back(C.ID);
            }
            fs->cache.i = C.ID;
            // Segments are visited parent first; a root segment's parent is the soma.
            int ParentID = fs->Parent() ? fs->Parent()->cache.i : (N.SomaCompartmentIDs.empty() ? -1 : N.SomaCompartmentIDs.front());
            _Params.Sim->SetCompartmentParent(C.ID, ParentID);
        }

    }
    void logerrors() const {
        if (num_errors>0) {
            _Params.Sim->Logger_->Log("NeuriteBuild: Number of errors: "+std::to_string(num_errors), 7);
        }
    }
};

/**
 * Path length along the axon from the soma to the far end of each axon
 * segment, by compartment ID. Filled while the axons are built (parents
 * first), and used for the conduction delay of each synapse.
 */
class AxonPathLengths {
protected:
    std::vector<float> End_um;
public:
    void Add(int CompartmentID, int ParentCompartmentID, double Length_um) {
        if (size_t(CompartmentID) >= End_um.size()) End_um.resize(CompartmentID + 1, 0.0f);
        // The parent of a root segment is the soma, where the path is 0.
        End_um[CompartmentID] = float((ParentCompartmentID < 0 ? 0.0 : End_um[ParentCompartmentID]) + Length_um);
    }
    //! From the soma to the point of the axon segment that is closest to the synapse.
    double ToSynapse_um(synapse_structure* s) const {
        fibre_segment* fs = s->AxonSegment();
        spatial Along(fs->P1); Along -= fs->P0;
        spatial To(s->P0); To -= fs->P0; // P0 of the synapse is on the axon
        double Length2 = Along.X()*Along.X() + Along.Y()*Along.Y() + Along.Z()*Along.Z();
        double Fraction = (Length2 > 0.0) ? (To.X()*Along.X() + To.Y()*Along.Y() + To.Z()*Along.Z()) / Length2 : 0.0;
        Fraction = std::min(1.0, std::max(0.0, Fraction));
        return End_um.at(fs->cache.i) - (1.0 - Fraction)*std::sqrt(Length2);
    }
};

class LIFCNeuriteBuild: public NeuriteBuild {
public:
    CoreStructs::SCNeuronStruct DummyN;
    CoreStructs::LIFCNeuronStruct& N;
    AxonPathLengths& AxonPaths;
    LIFCNeuriteBuild(bool _IsAxon, NetmorphParameters& Params, CoreStructs::LIFCNeuronStruct& _N, AxonPathLengths& _AxonPaths):
        NeuriteBuild(_IsAxon, Params, DummyN), N(_N), AxonPaths(_AxonPaths) {}
    virtual void op(fibre_segment* fs) {
        //*** MAYBE FIX REPEATED NAMES

        // Build neurite cylinder.
        Geometries::Cylinder S;
        SetNeuriteRadii(S, fs);
        S.End0Pos_um.x = fs->P0.X();
        S.End0Pos_um.y = fs->P0.Y();
        S.End0Pos_um.z = fs->P0.Z();
        S.End1Pos_um.x = fs->P1.X();
        S.End1Pos_um.y = fs->P1.Y();
        S.End1Pos_um.z = fs->P1.Z();
        S.Name = "cyl-"+N.Name;

        S.ID = _Params.Sim->AddCylinder(S);

        // Build neurite compartment.
        Compartments::LIFC C;
        C.ShapeID = S.ID;
        C.RestingPotential_mV = N.RestingPotential_mV;
        C.ResetPotential_mV = N.ResetPotential_mV;
        C.SpikeThreshold_mV = N.SpikeThreshold_mV;
        C.MembraneResistance_MOhm = N.MembraneResistance_MOhm;
        C.MembraneCapacitance_pF = N.MembraneCapacitance_pF;
        C.AfterHyperpolarizationAmplitude_mV = N.AfterHyperpolarizationReversalPotential_mV;
        if (IsAxon) {
            C.Name = "axon-"+N.Name;
        } else {
            C.Name = "dendrite-"+N.Name;
        }
        if (_Params.Sim->AddLIFCCompartment(C)<0) { // invalid C.ID
            num_errors++;
            NETMORPH_PARAMS_FAIL("RecursiveDendriteBuild failed: Missing Cylinder for neurite compartment build.");
        } else { // valid C.ID
            if (IsAxon) {
                N.AxonCompartmentIDs.emplace_back(C.ID);
            } else {
                N.DendriteCompartmentIDs.emplace_back(C.ID);
            }
            fs->cache.i = C.ID;
            // Segments are visited parent first; a root segment's parent is the soma.
            int ParentID = fs->Parent() ? fs->Parent()->cache.i : (N.SomaCompartmentIDs.empty() ? -1 : N.SomaCompartmentIDs.front());
            _Params.Sim->SetCompartmentParent(C.ID, ParentID);
            if (IsAxon) AxonPaths.Add(C.ID, fs->Parent() ? ParentID : -1, fs->Length());
        }

    }
};

const std::map<synapse_type, float> conductances_nS = {
    { syntype_AMPAR, 40.0 },
    { syntype_NMDAR, 60.0 },
    { syntype_GABAR, -40.0 },
    { syntype_candidate, 0.0 },
    { syntype_GluR, 40.0 },
    { syntype_iGluR, 40.0 },
    { syntype_mGluR, 40.0 },
};

// *** We may want to obtain these from somewhere else:
struct DynamicPars {
    float neuron_Vm_mV = -60.0;
    float neuron_Vrest_mV = -60.0;
    float neuron_Vact_mV = -50.0;
    float neuron_Vahp_mV = -20.0;
    float neuron_tau_AHP_ms = 30.0;
    float neuron_IPSP = 870.0; // nA
};

struct PSPTiming {
    float neuron_tau_PSPr = 5.0;
    float neuron_tau_PSPd = 25.0;
};

/**
 * In Netmorph, after growth, candidate synapse identification, synapse selectin, and
 * receptor type specification, a logical connection between two neurons ('connection')
 * has a linked list of synapses ('synapse'). The 'connection' specifies the
 * 'PreSynaptic()' and 'PostSynaptic()' neurons. Each 'synapse' stores a 'synapse_type',
 * as well as morphological information in a 'synapse_structure'.
 */
class SynapseBuild: public synapse_tree_op {
public:
    NetmorphParameters& _Params;
    const PSPTiming& psp_timing;
    size_t num_errors = 0;
    SynapseBuild(NetmorphParameters& Params, const PSPTiming& _psp_timing): _Params(Params), psp_timing(_psp_timing) {}
    virtual void op(synapse* s) {
        // Morphology shape: one box per Netmorph synapse structure, shared by
        // the receptors (e.g. AMPA and NMDA) of that synapse.
        int shape_id = s->Structure()->cache.i;
        if (shape_id < 0) {
            Geometries::Box S;
            // *** This needs better detailing to take what are clearly pre-
            //     and postsynaptic locations and to transform them into a
            //     morphology for synapses, with spines, terminals and receptors.

            auto center = (s->Structure()->P0 + s->Structure()->P1)/2.0;
            double x_absdiff = fabs(s->Structure()->P0.X() - s->Structure()->P1.X());
            double y_absdiff = fabs(s->Structure()->P0.Y() - s->Structure()->P1.Y());
            double z_absdiff = fabs(s->Structure()->P0.Z() - s->Structure()->P1.Z());
            S.Center_um.x = center.X();
            S.Center_um.y = center.Y();
            S.Center_um.z = center.Z();
            S.Dims_um.x = x_absdiff;
            S.Dims_um.y = y_absdiff;
            S.Dims_um.z = z_absdiff;
            // S.Rotations_rad = ...;
            S.Name = "synbox";

            S.ID = _Params.Sim->AddBox(S);
            s->Structure()->cache.i = S.ID;
            shape_id = S.ID;
        }

        // Morphology compartment.
        Connections::Receptor C;
        C.SourceCompartmentID = s->Structure()->AxonSegment()->cache.i;
        C.DestinationCompartmentID = s->Structure()->DendriteSegment()->cache.i;
        if (C.SourceCompartmentID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("SynapsesBuild failed: Presynaptic neurite segment not found.");
            return;
        }
        if (C.DestinationCompartmentID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("SynapsesBuild failed: Postsynaptic neurite segment not found.");
            return;
        }

        C.ShapeID = shape_id;

        // Dynamics compartment.
        // *** This should probably set in accordance with receptor types and
        //     tuning.
        float connection_data_weight = 1.0; // *** E.g. right here!

        // *** We may have to do a mapping from Netmorph types to NES types so
        //     that the Neuron::UpdateType() function works correctly, and
        //     so that GetConnectionType() works correctly.
        C.safeset_Neurotransmitter(synapse_type_name[s->type_ID()]);

        float conductance = conductances_nS.at(s->type_ID());
        float receptor_conductance = conductance / connection_data_weight; // Divided by weight to avoid counter-intuitive weight interpretation.
        C.Conductance_nS = receptor_conductance;

        C.TimeConstantRise_ms = psp_timing.neuron_tau_PSPr;
        C.TimeConstantDecay_ms = psp_timing.neuron_tau_PSPd;

        C.Name = "synapse";

        C.ID = _Params.Sim->AddReceptor(C);
        if (C.ID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("SynapsesBuild failed: Source neuron or destination neuron not found.");
            return;
        }

    }
    void logerrors() const {
        if (num_errors>0) {
            _Params.Sim->Logger_->Log("SynapseBuild: Number of errors: "+std::to_string(num_errors), 7);
        }
    }
};

const std::map<synapse_type, Connections::NeurotransmitterType> synapse_typeToNeurotransmitterType = {
    { syntype_AMPAR, Connections::AMPA },
    { syntype_NMDAR, Connections::NMDA },
    { syntype_GABAR, Connections::GABA },
    { syntype_candidate, Connections::NUMNeurotransmitterType },
};

struct LIFCReceptorPars {
    Connections::LIFCReceptorBase ampa;
    Connections::LIFCReceptorBase nmda;
    Connections::LIFCReceptorBase gaba;

    Connections::NetmorphLIFCReceptorRaw ampa_raw;
    Connections::NetmorphLIFCReceptorRaw nmda_raw;
    Connections::NetmorphLIFCReceptorRaw gaba_raw;

    LIFCReceptorPars() {
        ampa.ReversalPotential_mV = 0;
        ampa.PSPRise_ms = 0.5;
        ampa.PSPDecay_ms = 3.0;
        ampa.voltage_gated = false;
        ampa.STDP_Method = Connections::STDPHEBBIAN;
        ampa.STDP_A_pos = 0.027;
        ampa.STDP_A_neg = 0.02;
        ampa.STDP_Tau_pos = 7.0;
        ampa.STDP_Tau_neg = 7.0;
        ampa.STDP_Shift = -4.0;
        nmda = ampa;
        nmda.PSPRise_ms = 2.0;
        nmda.PSPDecay_ms = 100;
        nmda.voltage_gated = true;
        nmda.STDP_Method = Connections::STDPNONE;
        nmda.STDP_A_pos = 0;
        nmda.STDP_A_neg = 0;
        nmda.STDP_Tau_pos = 0;
        nmda.STDP_Tau_neg = 0;
        nmda.STDP_Shift = 0;
        nmda.Neurotransmitter = Connections::NMDA;
        gaba = nmda;
        gaba.PSPRise_ms = 0.5;
        gaba.PSPDecay_ms = 10;
        gaba.ReversalPotential_mV = -70;
        gaba.voltage_gated = false;
        gaba.Neurotransmitter = Connections::GABA;

        ampa_raw.ReceptorPeakConductance_nS = 20e-3;
        ampa_raw.ReceptorQuantity = 49;
        // The same delay for every synapse: only with axon_delay=fixed or
        // netmorph_compat=2026.11 in the model file (see LIFCSynapseBuild).
        ampa_raw.HillocDistance_um = 100;
        ampa_raw.Velocity_mps = 1.0;
        ampa_raw.SynapticDelay_ms = 1.0;
        nmda_raw = ampa_raw;
        nmda_raw.ReceptorPeakConductance_nS = 50e-3;
        nmda_raw.ReceptorQuantity = 11;
        gaba_raw = nmda_raw;
        gaba_raw.ReceptorPeakConductance_nS = 80e-3;
        gaba_raw.ReceptorQuantity = 10;
    }
};

//#define SPINES_TEST // Diagnostic only. Not thread-safe (global data shared by concurrent Netmorph jobs); enable for spine development.
#ifdef SPINES_TEST
struct spines_test_data {
    std::vector<synapse_morphology> collected;
    std::vector<synapse_morphology*> morphologies_built;
    size_t duplicates() {
        std::vector<bool> is_duplicate(collected.size(), false);
        size_t count = 0;
        for (size_t i = 0; i<collected.size(); i++) {
            if (!is_duplicate[i]) {
                for (size_t j = 0; j<collected.size(); j++) {
                    if (i != j) {
                        if ((collected[i].presyn_terminal_pos == collected[j].presyn_terminal_pos) && (collected[i].postsyn_pos == collected[j].postsyn_pos)) {
                            is_duplicate[j] = true;
                            count++;
                        }
                    }
                }
            }
        }
        return count;
    }
    size_t need_spines() {
        size_t count = 0;
        for (auto& morph: collected) {
            if (morph.requires_dendritic_spine) count++;
        }
        return count;
    }
};
spines_test_data spines_test;
#endif

/**
 * Note: While Netmorph produces individual synpases (e.g. AMPA_receptors) for each
 *       receptor type at a synaptic site, these reuse the same synapse_structure
 *       objects. This makes it clear which ones occur together on one morphological
 *       synapse.
 *       E.g. s->Structure()->AxonSegment()->cache.i is already set to point to
 *       the same SourceCompartmentID for each colocated receptor type.
 */
class LIFCSynapseBuild: public SynapseBuild {
public:
    size_t ampa_found = 0;
    size_t nmda_found = 0;
    size_t gaba_found = 0;
    const PSPTiming Dummypsptiming;
    const LIFCReceptorPars& LIFCreceptorpars;
    const AxonPathLengths& AxonPaths;
    const axon_delay_settings& AxonDelay;
    double Velocity_mps = 1.0;     // of the axon of the current presynaptic neuron
    double SynapticDelay_ms = 1.0;
    LIFCSynapseBuild(NetmorphParameters& Params, const LIFCReceptorPars& _LIFCreceptorpars, const AxonPathLengths& _AxonPaths):
        SynapseBuild(Params, Dummypsptiming), LIFCreceptorpars(_LIFCreceptorpars), AxonPaths(_AxonPaths),
        AxonDelay(Params.Result.base->sfm->axon_delay) {}
    //! Called for each presynaptic neuron, before its synapses.
    virtual void neuron_op(neuron* n) {
        regionslist& Regions = _Params.Result.net->Regions();
        int r = Regions.find(*n);
        String RegionName((r >= 0) ? Regions.el(r)->Name() : String("universal"));
        Velocity_mps = AxonDelay.Conduction_Velocity(n->TypeID(), RegionName);
        SynapticDelay_ms = AxonDelay.Synaptic_Delay(n->TypeID(), RegionName);
    }
    virtual void op(synapse* s) {
        #ifdef SPINES_TEST
        synapse_morphology morphology = s->Structure()->get_morphology();
        spines_test.collected.emplace_back(morphology);
        #endif
        int shape_id = s->Structure()->cache.i; // Did we already encounter a receptor on the same morphological synapse?
        if (shape_id < 0) {
            // Morphology shape.
            Geometries::Box S;
            // *** This needs better detailing to take what are clearly pre-
            //     and postsynaptic locations and to transform them into a
            //     morphology for synapses, with spines, terminals and receptors.

            auto center = (s->Structure()->P0 + s->Structure()->P1)/2.0;
            double x_absdiff = fabs(s->Structure()->P0.X() - s->Structure()->P1.X());
            double y_absdiff = fabs(s->Structure()->P0.Y() - s->Structure()->P1.Y());
            double z_absdiff = fabs(s->Structure()->P0.Z() - s->Structure()->P1.Z());
            S.Center_um.x = center.X();
            S.Center_um.y = center.Y();
            S.Center_um.z = center.Z();
            S.Dims_um.x = x_absdiff;
            S.Dims_um.y = y_absdiff;
            S.Dims_um.z = z_absdiff;
            // S.Rotations_rad = ...;
            S.Name = "synbox";

            S.ID = _Params.Sim->AddBox(S); // One box for all receptors of this synapse structure.
            s->Structure()->cache.i = S.ID;
            shape_id = S.ID;
            #ifdef SPINES_TEST
            spines_test.morphologies_built.emplace_back(&(spines_test.collected.back()));
            #endif
        }

        // Synaptic receptor.
        Connections::LIFCReceptor R;
        Connections::NetmorphLIFCReceptorRaw RawData;

        R.Neurotransmitter = synapse_typeToNeurotransmitterType.at(s->type_ID());
        if (R.Neurotransmitter ==  Connections::AMPA) {
            static_cast<Connections::LIFCReceptorBase&>(R) = LIFCreceptorpars.ampa;
        } else if (R.Neurotransmitter ==  Connections::NMDA) {
            static_cast<Connections::LIFCReceptorBase&>(R) = LIFCreceptorpars.nmda;
        } else {
            static_cast<Connections::LIFCReceptorBase&>(R) = LIFCreceptorpars.gaba;
        }

        R.Name = "synapse";
        R.SourceCompartmentID = s->Structure()->AxonSegment()->cache.i;
        R.DestinationCompartmentID = s->Structure()->DendriteSegment()->cache.i;
        if (R.SourceCompartmentID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("SynapsesBuild failed: Presynaptic neurite segment not found.");
            return;
        }
        if (R.DestinationCompartmentID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("SynapsesBuild failed: Postsynaptic neurite segment not found.");
            return;
        }

        R.ShapeID = shape_id;

        /**
         * *** TODO: Structure-to-function improvements:
         * - ReceptorQuantity = int(AMPAChannelsProportion*Synapse_Area_um2/0.0086)
         * - Weight specified
         */
        if (R.Neurotransmitter ==  Connections::AMPA) {
            RawData = LIFCreceptorpars.ampa_raw;
            ampa_found++;
        } else if (R.Neurotransmitter ==  Connections::NMDA) {
            RawData = LIFCreceptorpars.nmda_raw;
            nmda_found++;
        } else {
            RawData = LIFCreceptorpars.gaba_raw;
            gaba_found++;
        }

        if (AxonDelay.along_axon) {
            RawData.HillocDistance_um = AxonPaths.ToSynapse_um(s->Structure());
            RawData.Velocity_mps = Velocity_mps;
            RawData.SynapticDelay_ms = SynapticDelay_ms;
        }

        R.Weight = 0.2;

        R.ID = _Params.Sim->AddNetmorphLIFCReceptor(R, RawData);
        if (R.ID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("SynapsesBuild failed: Source neuron or destination neuron not found.");
            return;
        }

    }
};

class FindUnParsedSegments: public fibre_tree_op {
public:
    NetmorphParameters& _Params;
    FindUnParsedSegments(NetmorphParameters& Params): _Params(Params) {}
    virtual void op(fibre_segment* fs) {
        if (fs->cache.i<0) {
            _Params.Sim->Logger_->Log("Unparsed segment: "+std::to_string(uint64_t(fs)), 7);
        }
    }
};

class CountUnParsedSegments: public fibre_tree_op {
public:
    NetmorphParameters& _Params;
    size_t num_unparsed = 0;
    CountUnParsedSegments(NetmorphParameters& Params): _Params(Params) {}
    virtual void op(fibre_segment* fs) {
        if (fs->cache.i<0) {
            num_unparsed++;
        }
    }
    void log() const {
        if (num_unparsed>0) {
            _Params.Sim->Logger_->Log("Number of unparsed segments: "+std::to_string(num_unparsed), 7);
        }
    }
};

class CountSegments: public fibre_tree_op {
public:
    size_t num_segments = 0;
    virtual void op(fibre_segment* fs) { num_segments++; }
};

class CountSynapses: public synapse_tree_op {
public:
    size_t num_synapses = 0;
    virtual void op(synapse* s) { num_synapses++; }
};

/**
 * Checks a finished conversion against the Netmorph network: one NES
 * neuron per Netmorph neuron, one neurite compartment per fibre segment,
 * each compartment in exactly one list of one neuron, one receptor per
 * Netmorph synapse, and each receptor from an axon compartment to a
 * dendrite compartment. Returns false (and logs why) on any mismatch.
 */
template <class NeuronT, class ReceptorVec>
bool CheckConversion(NetmorphParameters& _Params, network& Net, size_t NeuronsBefore, size_t NumCompartments, const ReceptorVec& Receptors, size_t ReceptorsBefore) {
    Simulation* Sim = _Params.Sim;
    auto Log = [Sim](const std::string& _Msg, int _Level) { Sim->Logger_->Log("Conversion check: " + _Msg, _Level); };
    size_t num_errors = 0;

    CountSegments segments;
    Net.tree_op(segments);
    CountSynapses synapses;
    Net.synapse_op(synapses);
    size_t netmorph_neurons = Net.PLLRoot<neuron>::length();

    enum { SOMA = 0, DENDRITE = 1, AXON = 2 };
    std::vector<int> owner(NumCompartments, -1), kind(NumCompartments, -1), seen(NumCompartments, 0);
    size_t neurons = 0, neurites = 0, out_of_range = 0;
    for (size_t i = NeuronsBefore; i < Sim->Neurons.size(); i++) {
        NeuronT* NPtr = dynamic_cast<NeuronT*>(Sim->Neurons[i].get());
        if (!NPtr) continue;
        neurons++;
        auto mark = [&](const std::vector<int>& _IDs, int _Kind) {
            for (int c : _IDs) {
                if ((c < 0) || (size_t(c) >= NumCompartments)) { out_of_range++; continue; }
                seen[c]++;
                owner[c] = int(i);
                kind[c] = _Kind;
            }
        };
        mark(NPtr->build_data.SomaCompartmentIDs, SOMA);
        mark(NPtr->build_data.DendriteCompartmentIDs, DENDRITE);
        mark(NPtr->build_data.AxonCompartmentIDs, AXON);
        neurites += NPtr->build_data.DendriteCompartmentIDs.size() + NPtr->build_data.AxonCompartmentIDs.size();
    }
    size_t in_two_lists = 0;
    for (int n : seen) if (n > 1) in_two_lists++;

    if (neurons != netmorph_neurons) {
        num_errors++;
        Log(std::to_string(netmorph_neurons) + " Netmorph neurons, but " + std::to_string(neurons) + " NES neurons built.", 7);
    }
    if (neurites != segments.num_segments) {
        num_errors++;
        Log(std::to_string(segments.num_segments) + " Netmorph fibre segments, but " + std::to_string(neurites) + " neurite compartments.", 7);
    }
    if (in_two_lists > 0) {
        num_errors++;
        Log(std::to_string(in_two_lists) + " compartments are listed more than once.", 7);
    }
    if (out_of_range > 0) {
        num_errors++;
        Log(std::to_string(out_of_range) + " compartment IDs in neuron lists are not valid.", 7);
    }

    size_t receptors = Receptors.size() - ReceptorsBefore;
    size_t bad_source = 0, bad_destination = 0;
    for (size_t r = ReceptorsBefore; r < Receptors.size(); r++) {
        int src = Receptors[r]->SourceCompartmentID;
        int dst = Receptors[r]->DestinationCompartmentID;
        if ((src < 0) || (size_t(src) >= NumCompartments) || (kind[src] != AXON)) bad_source++;
        if ((dst < 0) || (size_t(dst) >= NumCompartments) || (kind[dst] != DENDRITE)) bad_destination++;
    }
    if (receptors != synapses.num_synapses) {
        num_errors++;
        Log(std::to_string(synapses.num_synapses) + " Netmorph synapses, but " + std::to_string(receptors) + " receptors.", 7);
    }
    if (bad_source > 0) {
        num_errors++;
        Log(std::to_string(bad_source) + " receptors do not start on an axon compartment.", 7);
    }
    if (bad_destination > 0) {
        num_errors++;
        Log(std::to_string(bad_destination) + " receptors do not end on a dendrite compartment.", 7);
    }

    if (num_errors == 0) {
        Log(std::to_string(neurons) + " neurons, " + std::to_string(neurites) + " neurite compartments, " + std::to_string(receptors) + " receptors: all match Netmorph.", 5);
    }
    return num_errors == 0;
}

class NeuronBuild: public neuron_list_op {
public:
    NetmorphParameters& _Params;
    const DynamicPars& dynpars;
    const PSPTiming& psp_timing;
    size_t num_errors = 0;
    std::map<long, int> NetmorphNeuronID2NESNeuronIDMap;
    long netmorph_index = -1; // Row of the neuron being built in Netmorph's .neurons list
    std::map<std::string, int> neurons_in_region;
    NeuronBuild(NetmorphParameters& Params, const DynamicPars& _dynpars, const PSPTiming& _psp_timing): _Params(Params), dynpars(_dynpars), psp_timing(_psp_timing) {}

    //! Called first for each neuron: readable name <region>-<k>, with k
    //! counting the neurons of that region in Netmorph's order (the order of
    //! its .neurons list). Netmorph calls neurons outside regions "universal".
    std::string next_neuron_name(neuron* n) {
        netmorph_index++;
        network& Net = *(_Params.Result.net);
        int regnum = Net.Regions().find(*n);
        std::string region_name = "universal";
        if (regnum >= 0) {
            region* r = Net.Regions().el(regnum);
            if (r) region_name = r->Name().chars();
        }
        int k = neurons_in_region[region_name]++;
        return region_name + "-" + std::to_string(k);
    }
    //! Called after the NES neuron was added.
    void store_origin(neuron* n, int NESNeuronID) {
        NeuronOrigin O;
        O.NetmorphIndex = int(netmorph_index);
        O.NetmorphLabel = n->label().chars();
        O.MorphologicalType = n->TypeChars();
        _Params.Sim->SetNeuronOrigin(NESNeuronID, O);
        NetmorphNeuronID2NESNeuronIDMap[n->numerical_ID()] = NESNeuronID;
    }
    virtual void op(neuron* n) {

        // 0. Prepare neuron scaffold with lists.
        CoreStructs::SCNeuronStruct N;
        N.Name = next_neuron_name(n);
        N.MembranePotential_mV = dynpars.neuron_Vm_mV;
        N.RestingPotential_mV = dynpars.neuron_Vrest_mV;
        N.SpikeThreshold_mV = dynpars.neuron_Vact_mV;
        N.DecayTime_ms = dynpars.neuron_tau_AHP_ms;
        N.AfterHyperpolarizationAmplitude_mV = dynpars.neuron_Vahp_mV;
        N.PostsynapticPotentialRiseTime_ms = psp_timing.neuron_tau_PSPr;
        N.PostsynapticPotentialDecayTime_ms = psp_timing.neuron_tau_PSPd;
        N.PostsynapticPotentialAmplitude_nA = dynpars.neuron_IPSP;

        // 1. Build soma spheres.
        Geometries::Sphere S;
        S.Radius_um = n->Radius();
        S.Center_um.x = n->Pos().X();
        S.Center_um.y = n->Pos().Y();
        S.Center_um.z = n->Pos().Z();
        S.Name = "sphere-"+N.Name;
        _Params.Sim->AddSphere(S);

        // 2. Build soma compartments.
        Compartments::BS C;
        C.ShapeID = S.ID;
        C.MembranePotential_mV = N.MembranePotential_mV;
        C.RestingPotential_mV = N.RestingPotential_mV;
        C.SpikeThreshold_mV = N.SpikeThreshold_mV;
        C.AfterHyperpolarizationAmplitude_mV = N.AfterHyperpolarizationAmplitude_mV;
        C.DecayTime_ms = N.DecayTime_ms;
        C.Name = "somacomp-"+N.Name;
        if (_Params.Sim->AddSCCompartment(C, SCNEURONS)<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("NeuronBuild failed: Missing Sphere for soma compartment build.");
            return;
        }

        N.SomaCompartmentIDs.emplace_back(C.ID);

        // 3. Build dendrites.
        //    *** Note: Because Netmorph almost makes all the nodes available
        //        we could quite easily also store information about the
        //        parentage dependencies of compartments, wherer there are
        //        terminal segments (and growth cones), etc.
        _Params.Result.base->fs->parsing_fs_type = dendrite_fs;
        //glb_fs->parsing_fs_type = dendrite_fs;
        NeuriteBuild dendrites_build(false, _Params, N);
        n->tree_op(dendrites_build);
        dendrites_build.logerrors();

        // 4. Build axons.
        _Params.Result.base->fs->parsing_fs_type = axon_fs;
        //glb_fs->parsing_fs_type = axon_fs;
        NeuriteBuild axons_build(true, _Params, N);
        n->tree_op(axons_build);
        axons_build.logerrors();

        // 5. Build neurons.
        if (_Params.Sim->AddSCNeuron(N)<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("NeuronBuild failed: Missing soma compartment for neuron build.");
            return;
        }

        // Store NES Neuron ID and Netmorph numerical ID pair for later use.
        store_origin(n, N.ID);

    }
    void logerrors() const {
        if (num_errors>0) {
            _Params.Sim->Logger_->Log("BuildFromNetmorphNetwork: Number of errors: "+std::to_string(num_errors), 7);
        }
    }
    int get_mapped_id(long numID) const {
        auto it = NetmorphNeuronID2NESNeuronIDMap.find(numID);
        if (it==NetmorphNeuronID2NESNeuronIDMap.end()) return -1;
        return it->second;
    }
    int get_mapped_id_by_ptr(neuron* n) const {
        return get_mapped_id(n->numerical_ID());
    }
};

// Defaults
struct LIFCNeuronPars {
    CoreStructs::LIFCNeuronBase principal;
    CoreStructs::LIFCNeuronBase interneuron;
    LIFCNeuronPars() {
        principal.RestingPotential_mV = -70;
        principal.ResetPotential_mV = -55;
        principal.SpikeThreshold_mV = -50;
        principal.MembraneResistance_MOhm = 100;
        principal.MembraneCapacitance_pF = 100;
        principal.RefractoryPeriod_ms = 2;
        principal.SpikeDepolarization_mV = 30;

        principal.UpdateMethod = CoreStructs::EXPEULER_CM;
        principal.ResetMethod = CoreStructs::TOVM;

        principal.AfterHyperpolarizationReversalPotential_mV = -90;

        principal.FastAfterHyperpolarizationRise_ms = 2.5;
        principal.FastAfterHyperpolarizationDecay_ms = 30;
        principal.FastAfterHyperpolarizationPeakConductance_nS = 3.0;
        principal.FastAfterHyperpolarizationMaxPeakConductance_nS = 5.0;
        principal.FastAfterHyperpolarizationHalfActConstant = 1.5;

        principal.SlowAfterHyperpolarizationRise_ms = 30;
        principal.SlowAfterHyperpolarizationDecay_ms = 300;
        principal.SlowAfterHyperpolarizationPeakConductance_nS = 1.0;
        principal.SlowAfterHyperpolarizationMaxPeakConductance_nS = 2.0;
        principal.SlowAfterHyperpolarizationHalfActConstant = 0.3;

        principal.AfterHyperpolarizationSaturationModel = CoreStructs::AHPCLIP;

        principal.FatigueThreshold = 300;
        principal.FatigueRecoveryTime_ms = 1000;

        principal.AfterDepolarizationReversalPotential_mV = -20;
        principal.AfterDepolarizationRise_ms = 20;
        principal.AfterDepolarizationDecay_ms = 200;
        principal.AfterDepolarizationPeakConductance_nS = 0.3;
        principal.AfterDepolarizationSaturationMultiplier = 2;
        principal.AfterDepolarizationRecoveryTime_ms = 300;
        principal.AfterDepolarizationDepletion = 0.3;
        principal.AfterDepolarizationSaturationModel = CoreStructs::ADPCLIP;

        principal.AdaptiveThresholdDiffPerSpike = 0.2;
        principal.AdaptiveTresholdRecoveryTime_ms = 50;
        principal.AdaptiveThresholdDiffPotential_mV = 10;
        principal.AdaptiveThresholdFloor_mV = principal.SpikeThreshold_mV;
        principal.AdaptiveThresholdFloorDeltaPerSpike_mV = 1.0;
        principal.AdaptiveThresholdFloorRecoveryTime_ms = 500;

        interneuron = principal;
        interneuron.SlowAfterHyperpolarizationPeakConductance_nS = 0;
        interneuron.SlowAfterHyperpolarizationMaxPeakConductance_nS = 0;
        interneuron.AfterDepolarizationPeakConductance_nS = 0;
    }
};

/**
 * *** TODO: There should be relationships between morphology and function,
 *           some of which have not yet been implemented:
 *           - Correlations between Type and functional dynamics.
 *           - Correlations between Shape and functional dynamics.
 */
class LIFCNeuronBuild: public NeuronBuild {
public:
    const DynamicPars Dummydynpars;
    const PSPTiming Dummypsptiming;
    const LIFCNeuronPars& LIFCpars;
    AxonPathLengths& AxonPaths;
    LIFCNeuronBuild(NetmorphParameters& Params, const LIFCNeuronPars& _LIFCpars, AxonPathLengths& _AxonPaths):
        NeuronBuild(Params, Dummydynpars, Dummypsptiming), LIFCpars(_LIFCpars), AxonPaths(_AxonPaths) {}

    virtual void op(neuron* n) {

        // 0. Prepare neuron scaffold with lists.
        CoreStructs::LIFCNeuronStruct N;

        if (n->TypeID() == INTERNEURON) {
            static_cast<CoreStructs::LIFCNeuronBase&>(N) = LIFCpars.interneuron;
        } else {
            static_cast<CoreStructs::LIFCNeuronBase&>(N) = LIFCpars.principal;
        }

        N.Name = next_neuron_name(n);

        // 1. Build soma spheres.
        Geometries::Sphere S;
        S.Radius_um = n->Radius();
        S.Center_um.x = n->Pos().X();
        S.Center_um.y = n->Pos().Y();
        S.Center_um.z = n->Pos().Z();
        S.Name = "sphere-"+N.Name;
        _Params.Sim->AddSphere(S);

        // 2. Build soma compartments.
        Compartments::LIFC C;
        C.ShapeID = S.ID;
        C.RestingPotential_mV = N.RestingPotential_mV;
        C.ResetPotential_mV = N.ResetPotential_mV;
        C.SpikeThreshold_mV = N.SpikeThreshold_mV;
        C.MembraneResistance_MOhm = N.MembraneResistance_MOhm;
        C.MembraneCapacitance_pF = N.MembraneCapacitance_pF;
        C.AfterHyperpolarizationAmplitude_mV = N.AfterHyperpolarizationReversalPotential_mV;
        C.Name = "somacomp-"+N.Name;
        if (_Params.Sim->AddLIFCCompartment(C)<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("NeuronBuild failed: Missing Sphere for soma compartment build.");
            return;
        }

        N.SomaCompartmentIDs.emplace_back(C.ID);

        // 3. Build dendrites.
        //    *** Note: Because Netmorph almost makes all the nodes available
        //        we could quite easily also store information about the
        //        parentage dependencies of compartments, wherer there are
        //        terminal segments (and growth cones), etc.
        _Params.Result.base->fs->parsing_fs_type = dendrite_fs;
        //glb_fs->parsing_fs_type = dendrite_fs;
        LIFCNeuriteBuild dendrites_build(false, _Params, N, AxonPaths);
        n->tree_op(dendrites_build);
        dendrites_build.logerrors();

        // 4. Build axons.
        _Params.Result.base->fs->parsing_fs_type = axon_fs;
        //glb_fs->parsing_fs_type = axon_fs;
        LIFCNeuriteBuild axons_build(true, _Params, N, AxonPaths);
        n->tree_op(axons_build);
        axons_build.logerrors();

        // 5. Build neurons.
        if (_Params.Sim->AddLIFCNeuron(N)<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("NeuronBuild failed: Missing soma compartment for neuron build.");
            return;
        }

        // Store NES Neuron ID and Netmorph numerical ID pair for later use.
        store_origin(n, N.ID);

    }
};

/**
 * For each region:
 * - Create a corresponding region and neural circuit in the NES simulation.
 * - Add to each region the neurons that were created that correspond with the neurons
 *   in those regions in Netmorph.
 */
class RegionBuild: public region_list_op {
public:
    NetmorphParameters& _Params;
    NeuronBuild& neuron_build;
    int CurrentCircuitID = -1;
    size_t num_errors = 0;
    RegionBuild(NetmorphParameters& Params, NeuronBuild& _neuronbuild): _Params(Params), neuron_build(_neuronbuild) { }
    virtual void neuron_op(neuron* n) {
        // Find the corresponding NES neuron.
        int NeuronID = neuron_build.get_mapped_id_by_ptr(n);
        if (NeuronID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("RegionBuild error: Unrecognized neuron in region.");
            return;
        }
        // Add that neuron to the current region.
        if (CurrentCircuitID<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("RegionBuild error: No current circuit.");
            return;
        }
        if (CurrentCircuitID>=_Params.Sim->NeuralCircuits.size()) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("RegionBuild error: CurrentCircuitID exceeds number of circuits.");
            return;
        }
        auto CircuitPtr = _Params.Sim->NeuralCircuits.at(CurrentCircuitID).get();
        if (!CircuitPtr) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("RegionBuild error: Circuit pointer is null pointer.");
            return;
        }
        CircuitPtr->AddNeuronByID(NeuronID);
    }
    virtual void op(region* r) {
        BrainRegions::BrainRegion R;
        R.SetName(r->Name().chars());
        if (_Params.Sim->AddRegion(R)<0) {
            num_errors++;
            NETMORPH_PARAMS_FAIL("RegionBuild failed: Missing data for region build.");
            return;
        }
        CurrentCircuitID = R.CircuitID;
    }
    void logerrors() const {
        if (num_errors>0) {
            _Params.Sim->Logger_->Log("RegionBuild: Number of errors: "+std::to_string(num_errors), 7);
        }
    }
};

// If NetmorphParams.Status==true then the NetmorphParams.net unique_ptr now owns the
// generated Netmorph network object. We can now use this to build our model in the
// simulation referenced by Handle.Sim().
bool BuildFromNetmorphNetwork(NetmorphParameters& _Params) {
    assert(_Params.Sim != nullptr);

    DynamicPars dynpars;
    PSPTiming psp_timing;

    network& Net = *(_Params.Result.net);
    const size_t NeuronsBefore = _Params.Sim->Neurons.size();
    const size_t ReceptorsBefore = _Params.Sim->Receptors.size();

    // Make sure the common cache integer values of all fiber segments are
    // initialized to -1.
    set_cache_int op;
    op.value = -1;
    Net.tree_op(op);

    CountUnParsedSegments unparsed_pre(_Params);
    Net.tree_op(unparsed_pre);
    unparsed_pre.log();

    NeuronBuild neuron_build(_Params, dynpars, psp_timing);
    Net.neuron_op(neuron_build);
    neuron_build.logerrors();

    CountUnParsedSegments unparsed_post(_Params);
    Net.tree_op(unparsed_post);
    unparsed_post.log();

    // FindUnParsedSegments findunparsed(_Params);
    // Net.tree_op(findunparsed);

    // Make sure the common cache integer values of all synapse_structure segments
    // are initialized to -1 (Netmorph leaves them uninitialized).
    set_synstruc_cache_int synop;
    synop.value = -1;
    Net.synapse_op(synop);

    // Synapses need to be processed after all segments have received IDs.
    SynapseBuild synapse_build(_Params, psp_timing);
    Net.synapse_op(synapse_build);
    synapse_build.logerrors();

    RegionBuild region_build(_Params, neuron_build);
    Net.region_op(region_build);
    region_build.logerrors();
    _Params.RegionNeuronCounts = neuron_build.neurons_in_region;

    if (!CheckConversion<SCNeuron>(_Params, Net, NeuronsBefore, _Params.Sim->BSCompartments.size(), _Params.Sim->Receptors, ReceptorsBefore)) {
        NETMORPH_PARAMS_FAIL("Build NES model based on Netmorph output: the conversion check failed (see the errors above).");
        return false;
    }

    NETMORPH_PARAMS_SUCCESS("Build NES model based on Netmorph output.");
    return true;
}

bool BuildLIFCFromNetmorphNetwork(NetmorphParameters& _Params) {
    assert(_Params.Sim != nullptr);

    LIFCNeuronPars LIFCpars;
    LIFCReceptorPars LIFCreceptorpars;

    network& Net = *(_Params.Result.net);

    // Make sure the common cache integer values of all fiber segments are
    // initialized to -1.
    set_cache_int op;
    op.value = -1;
    Net.tree_op(op);

    CountUnParsedSegments unparsed_pre(_Params);
    Net.tree_op(unparsed_pre);
    unparsed_pre.log();

    const size_t NeuronsBefore = _Params.Sim->Neurons.size();
    const size_t ReceptorsBefore = _Params.Sim->LIFCReceptors.size();

    AxonPathLengths AxonPaths;
    LIFCNeuronBuild neuron_build(_Params, LIFCpars, AxonPaths);
    Net.neuron_op(neuron_build);
    neuron_build.logerrors();

    CountUnParsedSegments unparsed_post(_Params);
    Net.tree_op(unparsed_post);
    unparsed_post.log();

    // FindUnParsedSegments findunparsed(_Params);
    // Net.tree_op(findunparsed);

    // Make sure the common cache integer values of all synapse_structure segments
    // are initialized to -1.
    set_synstruc_cache_int synop;
    synop.value = -1;
    Net.synapse_op(synop);

    // Synapses need to be processed after all segments have received IDs.
    LIFCSynapseBuild synapse_build(_Params, LIFCreceptorpars, AxonPaths);
    Net.synapse_op(synapse_build);
    synapse_build.logerrors();
    _Params.Sim->Logger_->Log("AMPA synapses found: "+std::to_string(synapse_build.ampa_found), 6);
    _Params.Sim->Logger_->Log("NMDA synapses found: "+std::to_string(synapse_build.nmda_found), 6);
    _Params.Sim->Logger_->Log("GABA synapses found: "+std::to_string(synapse_build.gaba_found), 6);

    RegionBuild region_build(_Params, neuron_build);
    Net.region_op(region_build);
    region_build.logerrors();
    _Params.RegionNeuronCounts = neuron_build.neurons_in_region;

    if (!CheckConversion<LIFCNeuron>(_Params, Net, NeuronsBefore, _Params.Sim->LIFCCompartments.size(), _Params.Sim->LIFCReceptors, ReceptorsBefore)) {
        NETMORPH_PARAMS_FAIL("Build NES model based on Netmorph output: the conversion check failed (see the errors above).");
        return false;
    }

    NETMORPH_PARAMS_SUCCESS("Build NES model based on Netmorph output.");
    return true;
}
// ---

Netmorph NetmorphRun(int* _StatusPercent, const std::string& _Modelfile, Netmorph2NESLogging* _embedlog, const std::string& _OverrideOutputDir, const std::string& _BlenderExecPath) {

  Netmorph res(_embedlog, _StatusPercent);
  // The model text comes from a client: it may not read server files
  // (include=) or choose the program run for .blend output (blender_exec_path).
  res.embedder_restricts_model = true;
  res.embedder_blender_exec_path = _BlenderExecPath;
  res.embedded_run(_Modelfile, _OverrideOutputDir);

  return res;
}

// Completes the output's metadata (Docs/Metadata.md) once the run has ended.
void FinishNetmorphMetadata(BG::Common::Logger::LoggingSystem* _Logger, NetmorphParameters& _Params) {
    double RunTime_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - _Params.StartedAt).count();
    nlohmann::json CellTypes;
    if (_Params.CellTypesFromRegions && _Params.Result.Status && !_Params.RegionNeuronCounts.empty()) {
        CellTypes["by"] = "region";
        CellTypes["map"] = nlohmann::json::object();
        for (const auto& Region : _Params.RegionNeuronCounts) {
            CellTypes["map"][Region.first] = Region.first;
        }
    }
    bool OK = Util::Metadata::Update(_Params.MetadataPath, [&](nlohmann::json& _Doc) {
        std::filesystem::path Dir(_Params.OutputDirectory);
        if (Dir.filename().empty()) {
            Dir = Dir.parent_path(); // trailing separator
        }
        std::string ID = Dir.filename().string();
        Util::Metadata::EnsureSections(_Doc, Util::Metadata::Kind::NetmorphOutput, ID, "");
        nlohmann::json& Nes = _Doc["nes"];
        Nes["finished"] = Util::Metadata::NowUTC();
        Nes["outcome"] = _Params.Result.Status ? "Done" : "Failed";
        Nes["run_time_s"] = std::round(RunTime_s * 10.0) / 10.0;
        if (!_Params.RegionNeuronCounts.empty()) {
            Nes["regions"] = _Params.RegionNeuronCounts;
        }
        Util::Metadata::SetFileList(Nes, _Params.OutputDirectory, true);
        if (!CellTypes.is_null() && !_Doc["user"].contains("cell_types")) {
            _Doc["user"]["cell_types"] = CellTypes;
        }
        return true;
    });
    if (!OK) {
        _Logger->Log("Netmorph run: could not complete " + _Params.MetadataPath, 7);
    }
    if (!CellTypes.is_null() && _Params.Sim != nullptr) {
        std::lock_guard<std::mutex> Lock(_Params.Sim->MetadataMtx);
        if (_Params.Sim->CellTypes.is_null()) {
            _Params.Sim->CellTypes = CellTypes;
        }
    }
}

int ExecuteNetmorphOperation(BG::Common::Logger::LoggingSystem* _Logger, NetmorphParameters* _Params) {

    // Create link to redirect messaging from Netmorph to the NES Logger.
    std::unique_ptr<Nm2NESLogging> _embedlog = std::make_unique<Nm2NESLogging>(*_Logger);

    // This runs on its own std::thread: an exception escaping it would terminate
    // NES, so a failure is logged and reported as a failed run instead.
    try {
        _Logger->Log("Starting Netmorph Simulation", 5);
        _Params->Result = NetmorphRun(&_Params->Progress_percent, _Params->ModelContent, _embedlog.release(), _Params->OutputDirectory, _Params->BlenderExecPath);

        _Logger->Log("Netmorph Simulation Finished", 5);

        if (_Params->Result.Status) {
            if (_Params->Sim->SimNeuronClass == LIFCNEURONS) {
                BuildLIFCFromNetmorphNetwork(*_Params);
            } else {
                BuildFromNetmorphNetwork(*_Params);
            }
        }

        _Params->Result.postop();
    } catch (const std::exception& e) {
        _Logger->Log(std::string("Netmorph run failed with exception: ") + e.what(), 8);
        _Params->Result.Status = false;
    } catch (...) {
        _Logger->Log("Netmorph run failed with an unknown exception", 8);
        _Params->Result.Status = false;
    }
    if (!_Params->MetadataPath.empty()) {
        try {
            FinishNetmorphMetadata(_Logger, *_Params);
        } catch (const std::exception& e) {
            _Logger->Log(std::string("Netmorph run: metadata not completed: ") + e.what(), 7);
        }
    }
    _Params->State = Netmorph_DONE; // Last: status requests read Result once they see DONE.

    #ifdef SPINES_TEST
    _Logger->Log("SPINES_TEST:\nNumber of synaptic receptors collected: "+std::to_string(spines_test.collected.size()), 5);
    _Logger->Log("Number of morphologies built: "+std::to_string(spines_test.morphologies_built.size()), 5);
    _Logger->Log("Number of synapses needing spines: "+std::to_string(spines_test.need_spines()), 5);
    #endif

    return 0;
}


}; // Close Namespace Logger
}; // Close Namespace Common
}; // Close Namespace BG
