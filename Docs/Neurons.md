# Neuron classes in NES

NES has three neuron classes that can be simulated. A simulation uses one of
them, set by the first compartment or neuron that is created in it.

| Class | Source | Shape | Dynamics | Documentation |
| --- | --- | --- | --- | --- |
| BS (`BSNeuron`, ball-and-stick) | `Source/Core/Simulator/BallAndStick` | one soma and one axon compartment | sum of potentials, no currents | [BS-SC.md](BS-SC.md) |
| SC (`SCNeuron`, SimpleCompartmental) | `Source/Core/Simulator/SimpleCompartmental` | any number of soma, dendrite and axon compartments | the same as BS | [BS-SC.md](BS-SC.md) |
| LIFC (`LIFCNeuron`, LIFCompartmental) | `Source/Core/Simulator/LIFCompartmental` | as SC | conductance-based leaky integrate-and-fire, with AMPA, NMDA and GABA receptors, AHP, ADP, adaptive threshold, firing cap and STDP | [LIFC.md](LIFC.md) |

Use LIFC for new models. BS and SC remain for older models that were tuned with
them, such as the Spiking XOR examples (`xor_bs`, `xor_sc`, `xor_scnm`).

In all three, the neuron is one electrical unit: the compartments give it its
shape, and are not simulated separately. NES has no multi-compartment (cable)
or Hodgkin-Huxley neuron yet.

`SCNeuron` and `LIFCNeuron` are both derived from `BSNeuron`, which is derived
from `CoreStructs::Neuron`. What they inherit is in the next section.

## What all classes share

### Time steps

`Simulation::RunFor` updates every neuron once per time step `Dt_ms` (default
1 ms), in the order of their IDs, and then, for LIFC, applies STDP. A neuron
reads the spike times of its presynaptic neurons directly (`TAct_ms`); there is
no queue of spike events.

### Stimulation at given times

`Simulation/SetSpecificAPTimes` makes a neuron spike at given times, whatever
its membrane potential is. At most one of these spikes is processed per time
step, and the time requested is recorded as the spike time. LIFC neurons
process them only outside the refractory period: a spike requested during it is
carried out at the first step after it, but still recorded with the requested
time.

### Spontaneous activity

`Simulation/SetSpontaneousActivity` adds spikes at random intervals, drawn from
a normal distribution with mean `SpikeIntervalMean_ms` and standard deviation
`SpikeIntervalStDev_ms`, limited to 0 to 2 × mean. A standard deviation of 0
turns spontaneous activity off; it does not give regular intervals. The first
spike comes one random interval after the activity is turned on, also when it was
on before.

Up to NES 1.14.0, LIFC neurons all had an extra spike at the first time step, and
neurons of any class could all spike at once when spontaneous activity was turned
on again after a pause.

### Recording

With `Simulation/RecordAll`, each neuron stores its membrane potential after
every update. For calcium imaging, the neuron also keeps a short history of how
far its potential is below rest: max(0, V_rest − V), divided by the size of the
AHP (`AfterHyperpolarizationAmplitude_mV`) for BS and SC, and by 20 mV for LIFC.
The LIFC scaling is a placeholder.

### Neuron type

A neuron becomes a principal neuron or an interneuron with its first output
receptor: AMPA or NMDA makes it principal, GABA an interneuron. The type is for
reporting (e.g. `Simulation/GetSomaPositions`) and does not change the dynamics.

## Known issues

- **Soma radius:** the `SomaRadius` from `Simulation/GetSomaPositions` is half the
  largest dimension of the soma's bounding box. Cylinders have no bounding box yet
  (`CylinderBase::GetBoundingBox`), so an SC or LIFC soma made of a cylinder gets
  radius 0. Spheres, as in networks grown by Netmorph, are right. Up to NES 1.14.0,
  the radius was meaningless for all SC neurons.

## Keeping these pages right

The code is the reference. When you change the dynamics of a neuron class or
add a parameter, change its page in the same merge request. The equations of all
three classes were checked on 2027-01-01 against NES 1.13.0: a separate Python
version written from the equations gave the same spikes, and the same membrane
potentials to within 0.001 mV, in 43 small test runs covering every update
method, reset method and saturation model.
