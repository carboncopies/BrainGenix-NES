# BS and SC neurons: model and parameters

BS (ball-and-stick) and SC (SimpleCompartmental) neurons have the same dynamics:
`SCNeuron` inherits them from `BSNeuron`. They differ in shape only. A BS neuron
has one soma and one axon compartment; an SC neuron has lists of soma, dendrite
and axon compartments, so it can carry a detailed morphology, e.g. from Netmorph.

For new models, use [LIFC](LIFC.md). What all neuron classes share (time steps,
stimulation, spontaneous activity, recording) is in [Neurons.md](Neurons.md).
The routes are in [API.md](API.md).

## Dynamic equations

The model has no membrane current or capacitance. At each time step, the
membrane potential is computed anew as a sum of potentials, each a function of
the time since a spike:

```math
V(t) = V_{rest} + V_{spike}(t) + V_{AHP}(t) + V_{PSP}(t)
```

With $`\Delta t`$ the time since the neuron's own latest spike:

```math
V_{spike}(t) = \begin{cases} 60\ \mathrm{mV} & \Delta t \le 1\ \mathrm{ms} \\ 0 & \text{otherwise} \end{cases}
\qquad
V_{AHP}(t) = \begin{cases} 0 & \Delta t \le 1\ \mathrm{ms} \\ A_{AHP}\, e^{-\Delta t/\tau_{AHP}} & \text{otherwise} \end{cases}
```

Both are 0 before the first spike. The 60 mV and the absolute refractory period
of 1 ms are constants in `BSNeuron.h` (`_VSPIKE_ABS_REF_mV`, `_TAU_ABS_ms`).

Each receptor k adds a postsynaptic potential, with $`\Delta t_k`$ the time since
the latest spike of its presynaptic neuron:

```math
V_{PSP}(t) = \sum_k \frac{I_{PSP}}{G_k} \left( e^{-\Delta t_k/\tau_{d,k}} - e^{-\Delta t_k/\tau_{r,k}} \right)
```

Receptors with $`G_k = 0`$, or whose presynaptic neuron has not spiked, are left
out. The neuron spikes when $`V \ge V_{thres}`$ outside the refractory period.

| Symbol | Parameter | Of |
| --- | --- | --- |
| V_rest | `RestingPotential_mV` | neuron |
| V_thres | `SpikeThreshold_mV` | neuron |
| A_AHP | `AfterHyperpolarizationAmplitude_mV` | neuron |
| τ_AHP | `DecayTime_ms` | neuron |
| I_PSP | `PostsynapticPotentialAmplitude_nA` | postsynaptic neuron |
| G_k | `Conductance_nS` | receptor |
| τ_r,k and τ_d,k | `TimeConstantRise_ms`, `TimeConstantDecay_ms` | receptor |

### What to look out for

- **A larger conductance gives a weaker synapse.** The amplitude of the PSP is
  I_PSP / G. To make a synapse w times as strong, divide its conductance by w, as
  the model scripts do. A conductance of 0 turns the synapse off.
- **Inhibition is a negative conductance.** The `Neurotransmitter` of a receptor
  sets the type of the presynaptic neuron (principal or interneuron), not the
  sign of its effect.
- **The units don't add up literally.** The value of I_PSP / G is used as mV,
  while nA / nS would be V. Read `PostsynapticPotentialAmplitude_nA` as a scale
  factor (or as pA).
- **The double exponential is not normalized.** With the usual 5 and 25 ms, its
  peak is 0.535, at 10 ms after the spike. The usual 870 / 40 thus gives a PSP of
  11.6 mV, just enough to cross a threshold 10 mV above rest.
- **PSPs from one presynaptic neuron don't add up over time.** Only its latest
  spike counts, so a new spike restarts the PSP from 0. PSPs of different
  receptors do add up.
- **There is no conduction or synaptic delay.**
- **The neuron has no memory of earlier spikes.** AHP does not accumulate either,
  and a potential that stays above the threshold gives a new spike as soon as
  the refractory period is over.
- **Keep `Dt_ms` at 1 ms or less.** With a larger step the 1 ms refractory period
  falls between two steps, so there is no refractory period and the spike does
  not show in the recording.

There is no plasticity in these classes: `Simulation/SetSTDP` has no effect.

## Neuron fields

`Simulation/Neuron/BS/Create` and `Simulation/Neuron/SC/Create`. The usual
values are those that NES gives to SC networks grown by Netmorph, and that the
XOR models use.

| Field | Unit | Meaning | Usual value |
| --- | --- | --- | --- |
| `SomaID`, `AxonID` | | BS only: compartment IDs of the soma and the axon. | |
| `SomaIDs`, `DendriteIDs`, `AxonIDs` | | SC only: lists of compartment IDs. At least one soma compartment. | |
| `RestingPotential_mV` | mV | Potential without any input. | -60 |
| `SpikeThreshold_mV` | mV | Spike threshold. | -50 |
| `AfterHyperpolarizationAmplitude_mV` | mV | AHP relative to rest, negative: the size it would have at the time of the spike. | -20 |
| `DecayTime_ms` | ms | Decay time of the AHP. | 30 |
| `PostsynapticPotentialAmplitude_nA` | (see above) | Scale of all PSPs that the neuron receives. | 870 |
| `MembranePotential_mV` | mV | Stored and saved. Overwritten at the first time step, so it has no effect. | -60 |
| `PostsynapticPotentialRiseTime_ms`, `PostsynapticPotentialDecayTime_ms` | ms | Stored and saved, not used: the receptor's own times are used. | 5 and 25 |
| `Name` | | Free text. | |

`Simulation/Neuron/SC/Edit` can change `MembranePotential_mV`,
`RestingPotential_mV`, `SpikeThreshold_mV`, `DecayTime_ms` and
`AfterHyperpolarizationAmplitude_mV`, for a list of neurons (an empty list means
all). BS neurons have no such route.

## Compartment fields

`Simulation/Compartments/BS/Create` and `Simulation/Compartments/SC/Create` take
the same fields. `ShapeID` is the shape that the compartment occupies. The
membrane fields (`MembranePotential_mV`, `RestingPotential_mV`,
`SpikeThreshold_mV`, `DecayTime_ms`, `AfterHyperpolarizationAmplitude_mV`) are
stored and saved, but the simulation uses those of the neuron.

## Receptor fields

`Simulation/Receptor/Create`, for both classes:

| Field | Unit | Meaning | Usual value |
| --- | --- | --- | --- |
| `SourceCompartmentID` | | A compartment of the presynaptic neuron. | |
| `DestinationCompartmentID` | | A compartment of the postsynaptic neuron. | |
| `Conductance_nS` | nS | Inverse strength, negative for inhibition (see above). | 40 AMPA, 60 NMDA, -40 GABA, divided by the weight |
| `TimeConstantRise_ms`, `TimeConstantDecay_ms` | ms | Rise and decay of the PSP. If they are equal the PSP is 0. | 5 and 25 |
| `Neurotransmitter` | | `AMPA`, `NMDA` or `GABA`. Used to label the connection and the neuron type only. An NMDA receptor here has no voltage dependence. | |
| `ReceptorMorphology` | | Shape ID of the synapse. | |
| `Name` | | Free text. | |

`Simulation/SetPrePostStrength` and the other strength routes set the last
receptor between the two neurons to the given conductance and all others to 0.
The value is the same inverse strength: a larger one gives a weaker connection.
