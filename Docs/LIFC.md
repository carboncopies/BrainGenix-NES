# LIFC neurons: model and parameters

The LIFC (LIFCompartmental) neuron class is a conductance-based leaky
integrate-and-fire neuron with synaptic receptors per type (AMPA, NMDA, GABA),
after-hyperpolarization (AHP) and after-depolarization (ADP) currents, an
adaptive spike threshold, an optional firing cap ("fatigue") and STDP. This
page says what each parameter of the LIFC routes means and how NES uses it.
The routes themselves, with their request and response fields, are in
[API.md](API.md#lifc-neurons). The biophysical background and typical values
come from the BrainGenix platform paper draft (Liao, Gatchalian and Koene);
values quoted below as "typical" are from there or from the code comments.

Written 2026-12-16 from the NES source (`LIFCNeuron.cpp`, `Neuron.cpp`,
`ModelRPCInterface.cpp`, `SimulationRPCInterface.cpp`). Where the code and
this page disagree, the code is right and this page needs fixing.

## Building a LIFC model

A simulation simulates one neuron class (set when it is created). For LIFC:

1. Create shapes (`Simulation/Geometry/.../Create`).
2. Create LIFC compartments on those shapes (`Simulation/Compartments/LIFC/Create`).
3. Create LIFC neurons that list their soma, dendrite and axon compartments
   (`Simulation/Neuron/LIFC/Create`).
4. Create receptors from a compartment of the presynaptic neuron to a
   compartment of the postsynaptic neuron (`Simulation/LIFCReceptor/Create`
   or `Simulation/NetmorphLIFCReceptor/Create`). Both neurons must exist
   already: NES finds them through the compartments.

Set the switches in the next section before step 4 where they matter.

The neuron is simulated as one electrical unit. The compartments give the
neuron its shape (for rendering, imaging and receptor locations) and tell NES
which neuron a receptor belongs to; their own membrane parameters are stored
and saved, but the simulation uses the neuron's parameters.

## Simulation switches

| Route | Field | Default | Effect |
| --- | --- | --- | --- |
| `Simulation/LIFCAbstractedFunctional` | `UseAbstractedFunctional` | true | Group receptors, see below. Set it before creating receptors: the groups are formed as receptors are added. |
| `Simulation/LIFCPreciseSpikeTimes` | `UsePreciseSpikeTimes` | false | Interpolate the spike time within a time step where the membrane potential crossed the threshold. Useful with larger `Dt_ms`. |
| `Simulation/SetSTDP` | `DoSTDP` | false | Apply STDP to receptor weights during the run. |
| `Simulation/SetSTDP` | `Mode` (optional) | `Nearest` | `Nearest` or `Legacy`: how spikes are paired, see [STDP](#stdp). Sending `SetSTDP` without `Mode` keeps the current mode. |

### Receptor groups (abstracted functional receptors)

With `UseAbstractedFunctional` true, all receptors of one type from one
presynaptic neuron onto one postsynaptic neuron are simulated as one group:

- peak conductance `g_peak_sum` = the sum of the receptors' `PeakConductance_nS`;
- weight = the receptors' weights averaged with their peak conductances as weights;
- rise, decay, onset delay and STDP parameters = the medians over the receptors.

With it false, each receptor is simulated on its own. Either way, the
simulation and STDP change only the weight of each group (or receptor), and
the strength routes below set it. A model save stores the receptors, with the
weight of their group, so that a save and load keeps the simulated strength
in both modes.

## Strength routes

`Simulation/SetPrePostStrength`, `Simulation/BatchSetPrePostStrength` and
`Simulation/SetAllStrength` set the effective peak conductance
`Conductance_nS` from a presynaptic to a postsynaptic neuron, by changing
group weights: weight = `Conductance_nS` / `g_peak_sum`.

- With `Neurotransmitter` ("AMPA", "GABA" or "NMDA"): only the groups of that
  type are changed. Without receptor grouping, every receptor of that type
  gets the same weight, so the sum of their effective conductances is
  `Conductance_nS`. The request fails if the pair has no receptor of that
  type or `Conductance_nS` is negative.
- Without `Neurotransmitter` (the older behavior): the first AMPA group from
  that presynaptic neuron gets the conductance, and every other group from it
  (NMDA, GABA, further AMPA groups) gets weight 0.

The weight is not limited here, but a receptor's conductance never exceeds
its `g_peak_sum`, and STDP limits the weight to 0..1 when it changes it. In
the platform paper's convention, `PeakConductance_nS` is the largest realistic
conductance of a synapse (after full early LTP) and the weight, 0..1, carries
all of STDP.

## Compartment fields (`Simulation/Compartments/LIFC/Create`)

| Field | Meaning |
| --- | --- |
| `ShapeID` | Shape (sphere, cylinder or box) that this compartment occupies. |
| `RestingPotential_mV`, `ResetPotential_mV`, `SpikeThreshold_mV`, `MembraneResistance_MOhm`, `MembraneCapacitance_pF`, `AfterHyperpolarizationAmplitude_mV` | Stored and saved, not used by the simulation (see above). |
| `Name` | Free text. |

## Neuron fields (`Simulation/Neuron/LIFC/Create`)

### Structure

| Field | Meaning |
| --- | --- |
| `SomaIDs`, `DendriteIDs`, `AxonIDs` | Compartment IDs of the soma, the dendrites and the axon. |
| `Name` | Free text. |

### Membrane and spiking

| Field | Unit | Meaning | Typical |
| --- | --- | --- | --- |
| `RestingPotential_mV` | mV | Leak reversal potential; the membrane potential at the start. | -70 pyramidal, -65 interneuron |
| `ResetPotential_mV` | mV | Potential after a spike (see `ResetMethod`). | -65 to -70 pyramidal, -60 to -65 interneuron |
| `SpikeThreshold_mV` | mV | Spike threshold before adaptation. | -50 to -55 |
| `MembraneResistance_MOhm` | MΩ | Input resistance R_m. Membrane time constant = R_m × C_m. | 100-300 pyramidal, 30-100 interneuron |
| `MembraneCapacitance_pF` | pF | Membrane capacitance C_m. | 100-250 pyramidal, 50-150 interneuron |
| `RefractoryPeriod_ms` | ms | Absolute refractory period: no spike within this time after a spike. | 2 |
| `SpikeDepolarization_mV` | mV | Membrane potential set at spike onset, so that recorded traces show the spike. | +30 to +50 |
| `UpdateMethod` | | Numerical update of the membrane potential: `ExpEulerCm` (exponential Euler from the total conductance and C_m; default and recommended), `ExpEulerRm` (exponential Euler with an effective time constant from R_m), `ForwardEuler`, or `Classical` (forward Euler, the potential held at `ResetPotential_mV` during the refractory period and the reset done at the spike). | `ExpEulerCm` |
| `ResetMethod` | | When and to what the potential is reset (not with `Classical`): `ToVm` resets, after the refractory period, to the potential just before the spike (at most the threshold); `Onset` resets to `ResetPotential_mV` one step after the spike; `After` resets to `ResetPotential_mV` after the refractory period. | `ToVm` |

### After-hyperpolarization (AHP)

Each spike adds a fast and a slow AHP conductance, each a normalized
double-exponential kernel, with a common reversal potential.

| Field | Unit | Meaning | Typical (pyramidal) |
| --- | --- | --- | --- |
| `AfterHyperpolarizationReversalPotential_mV` | mV | E_K of both AHP currents. | -80 to -90 |
| `FastAfterHyperpolarizationRise_ms`, `...Decay_ms` | ms | fAHP kernel rise and decay. Must differ. | 1-5, 20-50 |
| `FastAfterHyperpolarizationPeakConductance_nS` | nS | fAHP peak conductance per spike. | 1-5 |
| `FastAfterHyperpolarizationMaxPeakConductance_nS` | nS | Saturation level of the summed fAHP conductance. | 3-6 |
| `FastAfterHyperpolarizationHalfActConstant` | nS | Half-activation constant of the `sigmoid` saturation. | 1.5-3 |
| `SlowAfterHyperpolarization...` (same five fields) | | The same for the sAHP. | rise 20-50, decay 150-1000, peak 0.5-3, max 0.5-2.5, half-act 0.3-1 |
| `AfterHyperpolarizationSaturationModel` | | `clip`: the summed conductance is cut at the max; `sigmoid`: g = max × g_lin / (g_lin + half-act). | `clip` |

Interneurons typically have only a fast AHP (rise 0.5-1.5 ms, decay 5-10 ms,
peak 0.2-1 nS); set the slow AHP peak to 0 to leave it out.

### After-depolarization (ADP)

Optional; present in some pyramidal neurons. A peak conductance of 0 leaves
it out.

| Field | Unit | Meaning | Typical |
| --- | --- | --- | --- |
| `AfterDepolarizationReversalPotential_mV` | mV | Reversal potential. | -20 |
| `AfterDepolarizationRise_ms`, `...Decay_ms` | ms | Kernel rise and decay. Must differ. | 20-40, 150-300 |
| `AfterDepolarizationPeakConductance_nS` | nS | Peak conductance per spike. | 0.1-0.5 (0 = off) |
| `AfterDepolarizationSaturationModel` | | `clip`: the summed conductance is cut at peak × multiplier; `resource`: each spike uses up a fraction of an available resource, which recovers over time, and the conductance is scaled by what is available. | `clip` |
| `AfterDepolarizationSaturationMultiplier` | | `clip` saturation level as a multiple of the peak. | 2-3 |
| `AfterDepolarizationRecoveryTime_ms` | ms | `resource` model: recovery time of the resource. | 200-600 |
| `AfterDepolarizationDepletion` | | `resource` model: fraction used up per spike. | 0.2-0.4 |

### Firing cap (fatigue)

| Field | Unit | Meaning | Typical |
| --- | --- | --- | --- |
| `FatigueThreshold` | spikes | Each spike adds 1 to a fatigue count, which decays by 1 per recovery time. While the count is above the threshold the neuron cannot fire. 0 = off. | 300 or 0 |
| `FatigueRecoveryTime_ms` | ms | Time for the count to drop by 1. | 1000 |

### Adaptive threshold

Models sodium channel inactivation. A factor h starts at 1; each spike
subtracts `AdaptiveThresholdDiffPerSpike` from it, and it recovers towards 1
with the recovery time. The threshold is
`SpikeThreshold_mV + AdaptiveThresholdDiffPotential_mV × (1 - h)`, but at
least the floor.

| Field | Unit | Meaning | Typical |
| --- | --- | --- | --- |
| `AdaptiveThresholdDiffPerSpike` | | Change of h per spike. 0 = off. | 0.2 |
| `AdaptiveTresholdRecoveryTime_ms` | ms | Recovery time of h. Must be > 0 when the change per spike is not 0 (the request is refused otherwise); not used when it is 0. Note the spelling "Treshold". | 50-200 |
| `AdaptiveThresholdDiffPotential_mV` | mV | Threshold rise at h = 0. | 10 |
| `AdaptiveThresholdFloor_mV` | mV | Lowest threshold. Set it to `SpikeThreshold_mV` for no effect; a floor above the threshold raises the threshold. | = `SpikeThreshold_mV` |
| `AdaptiveThresholdFloorDeltaPerSpike_mV` | mV | Dynamic floor: each spike raises the floor by this much, and it decays back to `SpikeThreshold_mV` with the floor recovery time. 0 = off. | 1 |
| `AdaptiveThresholdFloorRecoveryTime_ms` | ms | Recovery time of the floor. Must be > 0 when the floor rises per spike (the request is refused otherwise). | 500 |

`Simulation/Neuron/LIFC/Edit` can change only the membrane and spiking
fields `RestingPotential_mV` through `SpikeDepolarization_mV`, for a list of
neurons (an empty list means all). It also sets each edited neuron's membrane
potential back to its resting potential.

## Receptor fields (`Simulation/LIFCReceptor/Create`)

A receptor is one receptor type at one synapse. AMPA and NMDA receptors at
the same synapse are two receptors that can share a shape.

| Field | Unit | Meaning | Typical |
| --- | --- | --- | --- |
| `SourceCompartmentID` | | A compartment (usually axon) of the presynaptic neuron. | |
| `DestinationCompartmentID` | | A compartment (usually dendrite) of the postsynaptic neuron. | |
| `Neurotransmitter` | | `AMPA`, `NMDA` or `GABA`. | |
| `ReversalPotential_mV` | mV | Synaptic reversal potential. | 0 AMPA and NMDA, -70 GABA_A |
| `PSPRise_ms`, `PSPDecay_ms` | ms | Rise and decay of the normalized double-exponential conductance kernel. Must differ. | AMPA 0.2-0.5 and 2-5; NMDA 2-5 and 50-100 (fast) or 5-10 and 100-300 (slow); GABA_A 0.3-1 and 5-20 |
| `PeakConductance_nS` | nS | Largest conductance of this receptor (all channels of this type at the synapse open). | AMPA 0.1-1, NMDA 0.2-1.5, GABA_A 0.2-2 |
| `Weight` | | Fraction of the peak, 0..1. The conductance after a presynaptic spike is weight × peak × kernel, summed over spikes and at most the peak. | |
| `OnsetDelay_ms` | ms | Delay from the presynaptic spike to the start of the conductance (conduction plus synaptic delay). | |
| `voltage_gated` | | Apply the Mg²⁺ block of NMDA receptors: the conductance is multiplied by 1 / (1 + 0.33 × exp(-0.062 × V_m)) (1 mM Mg²⁺). | true for NMDA |
| `STDP_Method` | | `Hebbian`, `Anti-Hebbian` or `None`. | AMPA `Hebbian`, NMDA `None`, GABA `None` or `Anti-Hebbian` |
| `STDP_A_pos`, `STDP_A_neg` | | Learning rates for the two signs of Δt*. | 0.001-0.02 |
| `STDP_Tau_pos`, `STDP_Tau_neg` | ms | STDP time constants. | 5-40 |
| `STDP_Shift` | ms | Shift subtracted from the spike-time difference. | |
| `ReceptorMorphology` | | Shape ID of the synapse. | |
| `Name` | | Free text. | |

### STDP

Both modes use the same curve. For a pair of spikes with time difference Δt
(postsynaptic spike minus presynaptic input, in ms), let
Δt* = Δt − shift (`Hebbian`) or −Δt − shift (`Anti-Hebbian`). Then
Δw = A_pos × (Δt*/τ_pos) × exp(−Δt*/τ_pos) for Δt* ≥ 0, and
Δw = A_neg × (Δt*/τ_neg) × exp(Δt*/τ_neg) for Δt* < 0, and the weight is kept
within 0..1. A negative `STDP_Shift` moves the border between strengthening
and weakening to inputs that come just after the postsynaptic spike: with
shift −4 ms, an input up to 4 ms after the spike still strengthens the
synapse. The shift describes the measured curve (Bi & Poo 1998 measured from
EPSP onset); it is not derived from the model's delays.

`Mode` chooses how spikes are paired:

- `Nearest` (the default; Bi & Poo, both sides). The presynaptic input time
  is the arrival at the synapse, t_pre + `OnsetDelay_ms`. A postsynaptic
  spike is paired with the latest input at or before it, which strengthens a
  `Hebbian` synapse. An input is paired with the latest postsynaptic spike
  before it, which weakens a `Hebbian` synapse. An input and a postsynaptic
  spike at the same time are paired once, with Δt = 0. STDP runs after all
  neurons have been updated in a time step, so the result does not depend on
  the order of the neurons. Spikes from while `DoSTDP` was off (or another
  mode was used) are never paired, so activity tests before a training run
  do not change weights. Spikes from before a receptor was added are not
  paired with each other.
- `Legacy` (NES before 2026-12, kept to reproduce older runs). STDP runs
  only when the postsynaptic neuron fires, with the last spike time of the
  presynaptic neuron and without the onset delay: Δt = t_post − t_pre. An
  input after the postsynaptic spike is paired with the next postsynaptic
  spike, so a `Hebbian` synapse with shift ≤ 0 is only strengthened. Neurons
  are updated in ID order, so when two connected neurons fire in the same
  time step the lower ID sees the other's previous spike and the higher ID
  sees the current one.

The model does not yet include a dendritic back-propagation delay: the
postsynaptic spike time is the somatic spike time.

## Netmorph receptor fields (`Simulation/NetmorphLIFCReceptor/Create`)

The same as `Simulation/LIFCReceptor/Create`, except that the peak
conductance and the onset delay are computed from Netmorph-style quantities:

| Field | Unit | Meaning |
| --- | --- | --- |
| `ReceptorPeakConductance_nS` | nS | Conductance of one receptor channel (e.g. 0.01-0.02 AMPA, 0.04-0.05 NMDA, 0.02-0.03 GABA_A). |
| `ReceptorQuantity` | | Number of receptors of this type at the synapse. `PeakConductance_nS` = quantity × channel conductance. |
| `HillocDistance_um` | µm | Axonal path length from the presynaptic axon hillock to the synapse. |
| `Velocity_mps` | m/s | Conduction velocity. Must be > 0. |
| `SynapticDelay_ms` | ms | Synaptic delay. `OnsetDelay_ms` = synaptic delay + distance / velocity. |

`PeakConductance_nS` and `OnsetDelay_ms` are not sent with this route.

### Networks grown by Netmorph

When NES builds a LIFC network from Netmorph, it sets these fields itself.
`HillocDistance_um` is the path along the axon from the soma to the synapse, so
each synapse has its own delay. `Velocity_mps` and `SynapticDelay_ms` depend on
the presynaptic neuron:

| Presynaptic neuron | `Velocity_mps` | `SynapticDelay_ms` |
| --- | --- | --- |
| interneuron | 1.45 | 0.6 |
| all others | 0.37 | 0.6 |

The values are for 33-35 °C. A Netmorph model file can set them by neuron type or
by region, e.g. `conduction_velocity.pyramidal=0.25;` or `synaptic_delay.KC=0.8;`.
Sources and limits are in Netmorph's `Source/doc/axon-delays.md`.

Until NES 1.12, every synapse had 100 µm, 1 m/s and 1 ms, so a delay of 1.1 ms
(1.0001 ms in models built before 2026-12-14). `axon_delay=fixed;` or
`netmorph_compat=2026.11;` in the model file gives that delay. Stored models keep
the delays they were saved with.

With grouped receptors (the default), all receptors of one type between two
neurons act as one, with the median of their delays. Ungrouped receptors each
use their own delay.

## Validation

NES refuses settings that cannot be simulated, and logs why:

- a LIFC neuron whose adaptive threshold changes per spike with a recovery
  time of 0 or less, or whose threshold floor rises per spike with a floor
  recovery time of 0 or less;
- `FatigueThreshold` > 0 with `FatigueRecoveryTime_ms` of 0 or less (the
  firing cap would never apply);
- the ADP `resource` model with `AfterDepolarizationRecoveryTime_ms` of 0 or
  less (the resource would never deplete);
- rise and decay times of the fAHP, sAHP, ADP and receptor PSP kernels that
  are not both > 0, or that are equal (the kernel cannot be normalized);
- a Netmorph receptor with `Velocity_mps` of 0 or less (infinite onset delay).

A refused receptor is not stored: it gets no ID and is not saved.

`Simulation/Neuron/LIFC/Create` also checks the membrane values of the
neuron's compartments. If they differ from the neuron's own values (resting,
reset and threshold potentials, membrane resistance and capacitance, and the
compartment's AHP amplitude against the neuron's AHP reversal potential), the
neuron is created and the response has a `Warning` saying which values
differ, because LIFC neurons do not use the compartment values.
