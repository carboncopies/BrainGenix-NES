# Saved model files (ModelSave and ModelLoad)

`Simulation/SaveModel` (Python client: `Sim.ModelSave(Name)`) writes the whole
model of a simulation to one binary file: shapes, compartments, neurons,
receptors, regions and circuits, with all their functional parameters.
`Simulation/LoadModel` (`Sim.ModelLoad(Name)`) reads it into a new simulation.
The file is `Models/<Name>` in the owner's NES storage folder.

Saving again under the same name replaces the file, unless the model is marked
`do_not_delete`: then the save is refused. Several owners can have a model of
the same name: `LoadModel` takes your own, or the one of the user given as
`Owner`, and refuses when it can't tell whose is meant. See `Metadata.md`.

This page describes the file byte by byte, so that other programs can read it.
Two do, and have to follow a change of the format:

| Reader | File | Repository |
|---|---|---|
| Realism tester | `rt/io_nes.py` | BrainEmulationChallenge (`src/components/realism_tester`) |
| Network viewer | `nes_model.py` | BrainGenix-NetworkViewer |

Both refuse a file with a newer version than they know. After installing an NES
that changes the format, run `braingenix-viewer-model --check` on the server: it
lists the stored models that the installed network viewer can't read.

The file is a series of raw dumps of NES's C++ structs, written by
`Saver::Save()` (SC neurons) and `LIFCSaver::Save()` (LIFC neurons) in
`Source/Core/Simulator/Structs/Simulation.cpp`. BS neurons cannot be saved.

**Only x86-64.** Sizes, padding and byte order (little-endian) are those of
NES built with GCC on x86-64 Linux. A file is not portable to another
architecture or compiler with a different struct layout. The unit test
`Source/Core/Simulator/Structs/ModelFormat.test.cpp` pins every size and
offset given below. If a change to a struct makes it fail, the file format
has changed: raise `ModelFileVersion` (`Structs/ModelFile.h`), update this
page and the readers, then update the test.

## Versions

| Version | Written by | File starts with |
|---|---|---|
| 0 | NES before 2026-12 | `int32` neuron class (`SaveLoadPrior`), 4 bytes |
| 1 | NES from 2026-12 (the default) | the 24-byte `ModelFileHeader`, beginning with the bytes `NESM` |

A reader tells them apart by the first four bytes: `NESM` means version 1 or
later; anything else is a version 0 neuron class (1 or 2). Version 1 keeps
every section of version 0 unchanged and adds three sections at the end.

`ModelLoad` reads both versions. It refuses a file with a newer version than
it knows, and a file that ends early. `SaveModel(Name, 0)` (C++ only) still
writes version 0.

## File layout

All counts come from `SaverInfo` (section 2). "Comp", "Rec", "Neu" and so
on below are its fields.

| # | Section | Size in bytes |
|---|---|---|
| 1 | Version 1: `ModelFileHeader`. Version 0: `int32` neuron class | 1: `HeaderSize` (24). 0: 4 |
| 2 | `SaverInfo`: 9 × `uint64` counts | 72 |
| 3 | `SaverGeometry[SG]`: the shape table | 16 × SG |
| 4 | `SphereBase[Sph]` | 40 × Sph |
| 5 | `CylinderBase[Cyl]` | 64 × Cyl |
| 6 | `BoxBase[Box]` | 56 × Box |
| 7 | Compartments: SC `BSBaseData[Comp]`, LIFC `LIFCBaseData[Comp]` | SC 28 × Comp, LIFC 32 × Comp |
| 8 | Receptors: SC `ReceptorBase[Rec]`, LIFC `LIFCReceptorBase[Rec]` | SC 40 × Rec, LIFC 72 × Rec |
| 9 | `RegionBase[Reg]` | 72 × Reg |
| 10 | `uint32` size of each neuron record (section 12) | 4 × Neu |
| 11 | `uint32` size of each circuit record (section 13) | 4 × Circ |
| 12 | Neuron records, one after the other (variable size) | sum of section 10 |
| 13 | Circuit records, one after the other (variable size) | sum of section 11 |
| 14 | Version 1: `NeuronInfoRecord[Neu]` | 24 × Neu |
| 15 | Version 1: `int32` parent compartment ID, one per compartment | 4 × Comp |
| 16 | Version 1: `uint64` string table size S, then S bytes of strings | 8 + S |

There is no padding between sections. A version 0 file ends after
section 13; a version 1 file after section 16.

## Section 1: header

### Version 1: `ModelFileHeader` (24 bytes)

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | `char[4]` | `Magic` | `N`, `E`, `S`, `M` |
| 4 | `uint32` | `Version` | 1 |
| 8 | `uint32` | `HeaderSize` | 24. Section 2 starts at this offset; a reader skips header fields it does not know |
| 12 | `int32` | `SimNeuronClass` | 1 = SC, 2 = LIFC |
| 16 | `uint32` | `Flags` | bit 0: the LIFC receptors were grouped (`LIFCAbstractedFunctional`) when saved |
| 20 | `uint32` | `Reserved` | 0 |

`Flags` only records how the model was simulated. `ModelLoad` does not
change the grouping setting of the simulation that loads the file. The
saved weights (section 8) give the same simulated strength in both modes.

### Version 0: `SaveLoadPrior` (4 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | `int32` | `SimNeuronClass`: 1 = SC, 2 = LIFC |

## Section 2: `SaverInfo` (72 bytes)

Nine `uint64` counts, in this order:

| Offset | Field | Count of |
|---|---|---|
| 0 | `SGMapSize` (SG) | shapes, all kinds (= Sph + Cyl + Box) |
| 8 | `SphereReferencesSize` (Sph) | spheres |
| 16 | `CylinderReferencesSize` (Cyl) | cylinders |
| 24 | `BoxReferencesSize` (Box) | boxes |
| 32 | `BSSCCompartmentsSize` (Comp) | compartments (SC or LIFC, by neuron class) |
| 40 | `ReceptorsSize` (Rec) | receptors |
| 48 | `NeuronsSize` (Neu) | neurons |
| 56 | `RegionsSize` (Reg) | regions |
| 64 | `CircuitsSize` (Circ) | circuits |

## Sections 3 to 6: shapes

A shape ID (the `ShapeID` of a compartment or receptor) is an index into
the shape table of section 3. Its entry gives the kind of shape and the
index within that kind's list (sections 4 to 6).

### `SaverGeometry` (16 bytes)

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | `int32` | `Type` | 1 = sphere, 2 = cylinder, 3 = box |
| 4 | | (padding) | |
| 8 | `uint64` | `Idx` | index in the sphere, cylinder or box list |

### Common start of the shape records (28 bytes)

Shape records are dumps of C++ objects with virtual functions, so they start
with a vtable pointer. Its value has no meaning in the file.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | `uint64` | (vtable pointer) | ignore |
| 8 | `int32` | `ID` | shape ID |
| 12 | `int32` | `GeometryShape` | 1 = sphere, 2 = cylinder, 3 = box |
| 16 | `float32[3]` | `Center_um` | center, µm |

### `SphereBase` (40 bytes)

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0–27 | | common start | |
| 28 | `float32` | `Radius_um` | |
| 32 | `uint64` | `ParentID` | neuron ID + 1 of the neuron the sphere belongs to (0: none; used for segmentation) |

### `CylinderBase` (64 bytes)

| Offset | Type | Field |
|---|---|---|
| 0–27 | | common start |
| 28 | `float32` | `End0Radius_um` |
| 32 | `float32[3]` | `End0Pos_um` |
| 44 | `float32` | `End1Radius_um` |
| 48 | `float32[3]` | `End1Pos_um` |
| 60 | | (padding) |

### `BoxBase` (56 bytes)

| Offset | Type | Field |
|---|---|---|
| 0–27 | | common start |
| 28 | `float32[3]` | `Dims_um` |
| 40 | `float32[3]` | `Rotations_rad` (Euler angles) |
| 52 | | (padding) |

## Section 7: compartments

A compartment ID is the index in this list.

### SC: `BSBaseData` (28 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | `int32` | `ID` |
| 4 | `int32` | `ShapeID` |
| 8 | `float32` | `MembranePotential_mV` |
| 12 | `float32` | `SpikeThreshold_mV` |
| 16 | `float32` | `DecayTime_ms` |
| 20 | `float32` | `RestingPotential_mV` |
| 24 | `float32` | `AfterHyperpolarizationAmplitude_mV` |

### LIFC: `LIFCBaseData` (32 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | `int32` | `ID` |
| 4 | `int32` | `ShapeID` |
| 8 | `float32` | `RestingPotential_mV` |
| 12 | `float32` | `ResetPotential_mV` |
| 16 | `float32` | `SpikeThreshold_mV` |
| 20 | `float32` | `MembraneResistance_MOhm` |
| 24 | `float32` | `MembraneCapacitance_pF` |
| 28 | `float32` | `AfterHyperpolarizationAmplitude_mV` |

LIFC neurons are simulated with the membrane values of the neuron
(section 12), not those of their compartments; see [LIFC.md](LIFC.md).

## Section 8: receptors

### SC: `ReceptorBase` (40 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | `int32` | `ID` |
| 4 | `int32` | `ShapeID` |
| 8 | `int32` | `SourceCompartmentID` (presynaptic) |
| 12 | `int32` | `DestinationCompartmentID` (postsynaptic) |
| 16 | `float32` | `Conductance_nS` |
| 20 | `float32` | `TimeConstantRise_ms` |
| 24 | `float32` | `TimeConstantDecay_ms` |
| 28 | `char[12]` | `Neurotransmitter`, zero-terminated text |

### LIFC: `LIFCReceptorBase` (72 bytes)

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | `int32` | `ID` | |
| 4 | `int32` | `ShapeID` | |
| 8 | `int32` | `SourceCompartmentID` | presynaptic |
| 12 | `int32` | `DestinationCompartmentID` | postsynaptic |
| 16 | `float32` | `ReversalPotential_mV` | |
| 20 | `float32` | `PSPRise_ms` | |
| 24 | `float32` | `PSPDecay_ms` | |
| 28 | `float32` | `PeakConductance_nS` | |
| 32 | `float32` | `Weight` | see below |
| 36 | `float32` | `OnsetDelay_ms` | |
| 40 | `uint8` | `voltage_gated` | 0 or 1 |
| 41 | | (padding) | |
| 44 | `int32` | `STDP_Method` | 0 = none, 1 = Hebbian, 2 = anti-Hebbian |
| 48 | `float32` | `STDP_A_pos` | |
| 52 | `float32` | `STDP_A_neg` | |
| 56 | `float32` | `STDP_Tau_pos` | |
| 60 | `float32` | `STDP_Tau_neg` | |
| 64 | `float32` | `STDP_Shift` | |
| 68 | `int32` | `Neurotransmitter` | 0 = AMPA, 1 = GABA, 2 = NMDA |

`Weight` is the weight the receptor is simulated with when the file is
saved, including changes by STDP and by the strength-setting API calls.
When receptors were grouped, every receptor of a group gets the group's
weight if it was changed, so loading gives the same simulated strength
whether or not the loading simulation groups receptors.

Each Netmorph synapse becomes one receptor. The receptors at one synaptic
site (one Netmorph synapse structure, for example its AMPA and NMDA
receptors) share one box shape.

## Section 9: regions: `RegionBase` (72 bytes)

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | `int32` | `ID` | |
| 4 | `int32` | `CircuitID` | the circuit (section 13) that lists the region's neurons |
| 8 | `char[64]` | `RegionLabel` | zero-terminated text, e.g. the Netmorph region name |

The region's shape (for Netmorph, the volume neurons were placed in) is not
saved yet.

## Section 12: neuron records

Section 10 gives the size of each record. A record starts with a 36-byte
header of nine `uint32`. Offsets in it count from the start of the record.

| Offset | Type | Field |
|---|---|---|
| 0 | `uint32` | `FlatBufSize`: size of the whole record |
| 4 | `uint32` | `NameSize`: bytes of the name, including its terminating zero |
| 8 | `uint32` | `NameOffset` |
| 12 | `uint32` | `SomaCompartmentIDsSize`: number of IDs |
| 16 | `uint32` | `SomaCompartmentIDsOffset` |
| 20 | `uint32` | `DendriteCompartmentIDsSize` |
| 24 | `uint32` | `DendriteCompartmentIDsOffset` |
| 28 | `uint32` | `AxonCompartmentIDsSize` |
| 32 | `uint32` | `AxonCompartmentIDsOffset` |
| 36 | | the neuron's parameters: SC `SCNeuronBase` (36 bytes), LIFC `LIFCNeuronBase` (152 bytes) |

After the parameters come the name and three lists of `int32` compartment
IDs (soma, dendrite, axon), at the offsets given. Each neurite compartment
of a Netmorph neuron is in exactly one of the dendrite and axon lists.

Neurons built from Netmorph are named `<region>-<k>`: the Netmorph region
name and a count from 0 within that region, in Netmorph's order
(`universal-<k>` for neurons outside all regions).

### SC: `SCNeuronBase` (36 bytes, at record offset 36)

| Offset | Type | Field |
|---|---|---|
| 0 | `int32` | `ID` |
| 4 | `float32` | `MembranePotential_mV` |
| 8 | `float32` | `RestingPotential_mV` |
| 12 | `float32` | `SpikeThreshold_mV` |
| 16 | `float32` | `DecayTime_ms` |
| 20 | `float32` | `AfterHyperpolarizationAmplitude_mV` |
| 24 | `float32` | `PostsynapticPotentialRiseTime_ms` |
| 28 | `float32` | `PostsynapticPotentialDecayTime_ms` |
| 32 | `float32` | `PostsynapticPotentialAmplitude_nA` |

### LIFC: `LIFCNeuronBase` (152 bytes, at record offset 36)

38 fields of 4 bytes each, in this order. What they mean: [LIFC.md](LIFC.md).

| Offset | Type | Field |
|---|---|---|
| 0 | `int32` | `ID` |
| 4 | `float32` | `RestingPotential_mV` |
| 8 | `float32` | `ResetPotential_mV` |
| 12 | `float32` | `SpikeThreshold_mV` |
| 16 | `float32` | `MembraneResistance_MOhm` |
| 20 | `float32` | `MembraneCapacitance_pF` |
| 24 | `float32` | `RefractoryPeriod_ms` |
| 28 | `float32` | `SpikeDepolarization_mV` |
| 32 | `int32` | `UpdateMethod`: 0 = ExpEulerCm, 1 = ExpEulerRm, 2 = ForwardEuler, 3 = Classical |
| 36 | `int32` | `ResetMethod`: 0 = ToVm, 1 = Onset, 2 = After |
| 40 | `float32` | `AfterHyperpolarizationReversalPotential_mV` |
| 44 | `float32` | `FastAfterHyperpolarizationRise_ms` |
| 48 | `float32` | `FastAfterHyperpolarizationDecay_ms` |
| 52 | `float32` | `FastAfterHyperpolarizationPeakConductance_nS` |
| 56 | `float32` | `FastAfterHyperpolarizationMaxPeakConductance_nS` |
| 60 | `float32` | `FastAfterHyperpolarizationHalfActConstant` |
| 64 | `float32` | `SlowAfterHyperpolarizationRise_ms` |
| 68 | `float32` | `SlowAfterHyperpolarizationDecay_ms` |
| 72 | `float32` | `SlowAfterHyperpolarizationPeakConductance_nS` |
| 76 | `float32` | `SlowAfterHyperpolarizationMaxPeakConductance_nS` |
| 80 | `float32` | `SlowAfterHyperpolarizationHalfActConstant` |
| 84 | `int32` | `AfterHyperpolarizationSaturationModel`: 0 = clip, 1 = sigmoid |
| 88 | `float32` | `FatigueThreshold` |
| 92 | `float32` | `FatigueRecoveryTime_ms` |
| 96 | `float32` | `AfterDepolarizationReversalPotential_mV` |
| 100 | `float32` | `AfterDepolarizationRise_ms` |
| 104 | `float32` | `AfterDepolarizationDecay_ms` |
| 108 | `float32` | `AfterDepolarizationPeakConductance_nS` |
| 112 | `float32` | `AfterDepolarizationSaturationMultiplier` |
| 116 | `float32` | `AfterDepolarizationRecoveryTime_ms` |
| 120 | `float32` | `AfterDepolarizationDepletion` |
| 124 | `int32` | `AfterDepolarizationSaturationModel`: 0 = clip, 1 = resource |
| 128 | `float32` | `AdaptiveThresholdDiffPerSpike` |
| 132 | `float32` | `AdaptiveTresholdRecoveryTime_ms` |
| 136 | `float32` | `AdaptiveThresholdDiffPotential_mV` |
| 140 | `float32` | `AdaptiveThresholdFloor_mV` |
| 144 | `float32` | `AdaptiveThresholdFloorDeltaPerSpike_mV` |
| 148 | `float32` | `AdaptiveThresholdFloorRecoveryTime_ms` |

## Section 13: circuit records

Section 11 gives the size of each record. A record is a 20-byte header,
then `NeuronIDsSize` × `int32` neuron IDs at `NeuronIDsOffset` (counted
from the start of the record).

| Offset | Type | Field |
|---|---|---|
| 0 | `uint32` | `FlatBufSize`: size of the whole record |
| 4 | `uint32` | `NeuronIDsSize`: number of neuron IDs |
| 8 | `uint32` | `NeuronIDsOffset` |
| 12 | `int32` | `ID` |
| 16 | `int32` | `RegionID` |

## Sections 14 to 16 (version 1)

### Section 14: `NeuronInfoRecord` (24 bytes, one per neuron, in neuron ID order)

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | `int32` | `NetmorphIndex` | the neuron's row in Netmorph's `.neurons` output (-1: not built by Netmorph) |
| 4 | `int32` | `RegionID` | the first region whose circuit lists the neuron (-1: none) |
| 8 | `uint32` | `LabelOffset` | Netmorph label: offset in the string table |
| 12 | `uint32` | `LabelSize` | its length in bytes (0: none) |
| 16 | `uint32` | `MorphologicalTypeOffset` | Netmorph neuron type, e.g. `principal`, `interneuron` |
| 20 | `uint32` | `MorphologicalTypeSize` | |

The Netmorph label is the neuron's identifier in the Netmorph run that
built the model; it links NES neurons to Netmorph's own output files.

### Section 15: parent compartments

One `int32` per compartment, in compartment ID order: the ID of the
compartment it is attached to. For a Netmorph neuron, the first segment of
each dendrite or axon tree has the soma as parent, every other segment the
segment it grows from, and the soma has -1. A parent always has a lower ID
than its child. Compartments not built by Netmorph have -1.

### Section 16: string table

A `uint64` size S, then S bytes. The strings of section 14 are slices of
these bytes (offset and size); they are not zero-terminated.

## Netmorph conversion check

When NES builds a simulation from a Netmorph network, it checks the result
before reporting success: one NES neuron per Netmorph neuron, one neurite
compartment per Netmorph fibre segment, no compartment listed twice, one
receptor per Netmorph synapse, and every receptor from an axon
compartment to a dendrite compartment. If a check fails, the build fails
and the log says which check.

## Notes

- `ModelLoad` keeps the side information of version 1 (sections 14 to 16)
  in the simulation (`Simulation::NeuronOrigins` and
  `Simulation::CompartmentParentIDs`), so a model saved again keeps it.
  There is no API call to read it yet.
- The experimenter's label of a cell type (for example "PN" or "KC")
  is not stored. It is planned as per-model metadata.


---
Randal A. Koene, 2025-07-28; byte layout and version 1, 2026-12-16
