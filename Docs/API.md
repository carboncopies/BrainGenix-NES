# NES API Documentation

This document outlines the standard that is used to define the NES POST API.

We use JSON requests, so the route and example requests are listed below:

### Server behavior that clients may notice

- **Errors instead of crashes.** A malformed request (invalid JSON, wrong
  parameter types, unknown route) gets an error status code; an exception in a
  handler fails only that request. Within one `NES` request array, each
  request is answered separately.
- **One request at a time per simulation.** Requests on the same simulation
  are handled one after another; requests on different simulations still run
  in parallel.
- **Managed task results expire.** A task's result (e.g. from
  `Simulation/GetConnectome`) stays available through `ManTaskStatus` for 120 s
  after its final status was first delivered, or 1 hour after the task finished
  if nobody asked for it. After that, `ManTaskStatus` reports invalid parameters.
- **Deleting.** After `Simulation/DeleteResidentByID` is accepted, further
  requests on that simulation are refused, including a second delete. If the
  delete task cannot complete (its managed tasks still run after 10 minutes),
  it reports failure and the simulation can be used, or deleted, again.
- **Netmorph runs.** `Netmorph/StartSimulation` and `Netmorph/SetModelfile` on
  a simulation whose Netmorph run is still in progress are refused with status
  `BGStatusSimulationBusy` (`NetmorphStatus` 3). A new run may be started after
  the previous one finished.
- **Owner.** A simulation belongs to the API user who created (or loaded) it;
  later requests from another user don't change its owner. Its output files are
  written under that owner's storage folder.
- **Who may do what.** Any user may read any simulation (routes named
  `.../Get...` or `.../List...`) and any stored data, e.g. load another user's
  saved simulation or fetch their Netmorph output. Only the owner, or a user
  with the API role `admin`, may change, run, save or delete a simulation;
  other users get status 4 (`BGStatusUnauthorizedInvalidNoToken`). Loading a
  saved simulation makes a new simulation owned by the loader.
- **Paths stay in the storage area.** File handles and names sent by clients
  (image handles, saved simulation and model names) are resolved inside NES's
  storage area only. Absolute paths elsewhere, `..` that leads outside it,
  symlinks out of it, and files relative to NES's working directory are
  refused. Writes go only to the owner's own folder.
- **Saved request history.** Requests to routes named `.../Get...` or
  `.../List...` only read state and are not stored in a simulation's request
  history (used by `Simulation/Save`).


### Simulation - Create
 - Name: `Simulation/Create`  
 - Query: 
```json
    [
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        SimulationID: int,
        SimulationUUID: str     (NES 1.9.1: the simulation's permanent ID, see Metadata.md)
    ]
```

### Simulation - Reset
 - Name: `Simulation/Reset`  
 - Query: 
```json
    [
        SimulationID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - RunFor
 - Name: `Simulation/RunFor`  
 - Query: 
```json
    [
        SimulationID: int,
        Runtime_ms: float
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - RecordAll
 - Name: `Simulation/RecordAll`  
 - Query: 
```json
    [
        SimulationID: int,
        MaxRecordTime_ms: float
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - GetRecording
 - Name: `Simulation/GetRecording`  
 - Query: 
```json
    [
        SimulationID: int,
        Packed: bool            (optional, default false)
    ]
```
 - Response: a TaskID. This is a managed task: `ManTaskStatus` gives the result when it is done.
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        Recording: {"t_ms": [...], "neurons": {"<NeuronID>": {"Vm_mV": [...]}}}
    ]
```
With `Packed`, each list of numbers is replaced by
`{"Encoding": "f32-shuffle-zlib-base64", "Length": N, "Data": "..."}`. The values are exact, in
about a sixth of the space. To read one: decode base64, decompress with zlib to 4*N bytes, and
take value i from the bytes i, N+i, 2*N+i and 3*N+i (a little-endian 32-bit float). PythonClient's
`GetRecording` does this. A NES without this option ignores it and sends lists.


### Simulation - GetStatus
 - Name: `Simulation/GetStatus`  
 - Query: 
```json
    [
        SimulationID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        IsSimulating: bool,
        RealWorldTimeRemaining_ms: float,
        RealWorldTimeElapsed_ms: float,
        InSimulationTime_ms: float,
        InSimulationTimeRemaining: float,
        PercentComplete: float
    ]
```


### Simulation - Save
 - Name: `Simulation/Save`  
 - Query: 
```json
    [
        SimulationID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### Simulation - Get Save
 - Name: `Simulation/GetSave`  
 - Query: 
```json
    [
        SaveHandle: `str`
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        SaveData: Base64EncodedString
    ]
```

### Simulation - Load
 - Name: `Simulation/Load`  
 - Query: 
```json
    [
        SavedSimName: `str`,
        Owner: `str` (optional, NES 1.12.0: whose save; default: your own, else the only one there is)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        TaskID: int,
        Owner: str     (NES 1.12.0: whose save it is)
    ]
```
`Simulation/LoadModel` takes the same optional `Owner`, and `Simulation/SaveModel` refuses to replace a model marked do-not-delete. These, and the `Storage/…` routes for stored items and their metadata, are described in [Metadata.md](Metadata.md).


### Simulation - Geometry - Sphere - Create
 - Name: `Simulation/Geometry/Sphere/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        Radius_um: float,
        CenterPosX_um: float,
        CenterPosY_um: float,
        CenterPosZ_um: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ShapeID: int
    ]
```

### Simulation - Geometry - Cylinder - Create
 - Name: `Simulation/Geometry/Cylinder/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        Point1Radius_um: float,
        Point1PosX_um: float,
        Point1PosY_um: float,
        Point1PosZ_um: float,
        Point2Radius_um: float,
        Point2PosX_um: float,
        Point2PosY_um: float,
        Point2PosZ_um: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ShapeID: int
    ]
```

### Simulation - Geometry - Box - Create
 - Name: `Simulation/Geometry/Box/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        CenterPosX_um: float,
        CenterPosY_um: float,
        CenterPosZ_um: float,
        ScaleX_um: float,
        ScaleY_um: float,
        ScaleZ_um: float,
        RotationX_um: float,
        RotationY_um: float,
        RotationZ_um: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ShapeID: int
    ]
```

The neuron classes, their equations and parameters are described in
[Neurons.md](Neurons.md).

### Simulation - Compartments - BS - Create
 - Name: `Simulation/Compartments/BS/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        ShapeID: int,
        MembranePotential_mV: float,
        SpikeThreshold_mV: float,
        DecayTime_ms: float,
        RestingPotential_mV: float,
        AfterHyperpolarizationAmplitude_mV: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        CompartmentID: int
    ]
```

### Simulation - Compartments - SC - Create
 - Name: `Simulation/Compartments/SC/Create`  
 - Query and response: as `Simulation/Compartments/BS/Create`.

### Simulation - Staple - Create
 - Name: `Simulation/Staple/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        SourceCompartmentID: int,
        DestinationCompartmentID: int,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        StapleID: int
    ]
```

### Simulation - Receptor - Create
 - Name: `Simulation/Receptor/Create`  
 - For BS and SC neurons. `Conductance_nS` is an inverse strength, see [BS-SC.md](BS-SC.md).
 - Query: 
```json
    [
        SimulationID: int,
        SourceCompartmentID: int,
        DestinationCompartmentID: int,
        Conductance_nS: float,
        TimeConstantRise_ms: float,
        TimeConstantDecay_ms: float,
        Neurotransmitter: str,
        ReceptorMorphology: int,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ReceptorID: int
    ]
```

### Simulation - Neuron - BS - Create
 - Name: `Simulation/Neuron/BS/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        SomaID: int,
        AxonID: int,
        MembranePotential_mV: float,
        RestingPotential_mV: float,
        SpikeThreshold_mV: float,
        DecayTime_ms: float,
        AfterHyperpolarizationAmplitude_mV: float,
        PostsynapticPotentialRiseTime_ms: float,
        PostsynapticPotentialDecayTime_ms: float,
        PostsynapticPotentialAmplitude_nA: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        NeuronID: int
    ]
```
### Simulation - Neuron - SC - Create
 - Name: `Simulation/Neuron/SC/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        SomaIDs: list,
        AxonIDs: list,
        DendriteIDs: list,
        MembranePotential_mV: float,
        RestingPotential_mV: float,
        SpikeThreshold_mV: float,
        DecayTime_ms: float,
        AfterHyperpolarizationAmplitude_mV: float,
        PostsynapticPotentialRiseTime_ms: float,
        PostsynapticPotentialDecayTime_ms: float,
        PostsynapticPotentialAmplitude_nA: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        NeuronID: int
    ]
```

### Simulation - Neuron - SC - Edit
 - Name: `Simulation/Neuron/SC/Edit`  
 - An empty list of neuron IDs means all neurons. Only the fields that are given are changed.
 - Query: 
```json
    [
        SimulationID: int,
        NeuronIDs: list,
        MembranePotential_mV: float (optional),
        RestingPotential_mV: float (optional),
        SpikeThreshold_mV: float (optional),
        DecayTime_ms: float (optional),
        AfterHyperpolarizationAmplitude_mV: float (optional)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### LIFC neurons

The routes for LIFC (LIFCompartmental) neurons. What each field means, the
units, typical values and the order in which to build a model are in
[LIFC.md](LIFC.md). All fields are required unless marked optional.

### Simulation - Compartments - LIFC - Create
 - Name: `Simulation/Compartments/LIFC/Create`  
 - A compartment on a shape. Its membrane fields are stored but not simulated: the neuron's fields are.
 - Query: 
```json
    [
        SimulationID: int,
        ShapeID: int,
        RestingPotential_mV: float,
        ResetPotential_mV: float,
        SpikeThreshold_mV: float,
        MembraneResistance_MOhm: float,
        MembraneCapacitance_pF: float,
        AfterHyperpolarizationAmplitude_mV: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        CompartmentID: int
    ]
```

### Simulation - Neuron - LIFC - Create
 - Name: `Simulation/Neuron/LIFC/Create`  
 - Refused (status `BGStatusInvalidParametersPassed`) for settings that cannot be simulated: see [LIFC.md](LIFC.md#validation) (adaptive threshold, fatigue and ADP recovery times; AHP and ADP rise and decay times). `Warning` is present when the compartments' membrane values differ from the neuron's, which LIFC neurons do not use.
 - Query: 
```json
    [
        SimulationID: int,
        SomaIDs: list<int>,
        DendriteIDs: list<int>,
        AxonIDs: list<int>,
        RestingPotential_mV: float,
        ResetPotential_mV: float,
        SpikeThreshold_mV: float,
        MembraneResistance_MOhm: float,
        MembraneCapacitance_pF: float,
        RefractoryPeriod_ms: float,
        SpikeDepolarization_mV: float,
        UpdateMethod: str ("ExpEulerCm" | "ExpEulerRm" | "ForwardEuler" | "Classical"),
        ResetMethod: str ("ToVm" | "Onset" | "After"),
        AfterHyperpolarizationReversalPotential_mV: float,
        FastAfterHyperpolarizationRise_ms: float,
        FastAfterHyperpolarizationDecay_ms: float,
        FastAfterHyperpolarizationPeakConductance_nS: float,
        FastAfterHyperpolarizationMaxPeakConductance_nS: float,
        FastAfterHyperpolarizationHalfActConstant: float,
        SlowAfterHyperpolarizationRise_ms: float,
        SlowAfterHyperpolarizationDecay_ms: float,
        SlowAfterHyperpolarizationPeakConductance_nS: float,
        SlowAfterHyperpolarizationMaxPeakConductance_nS: float,
        SlowAfterHyperpolarizationHalfActConstant: float,
        AfterHyperpolarizationSaturationModel: str ("clip" | "sigmoid"),
        FatigueThreshold: float,
        FatigueRecoveryTime_ms: float,
        AfterDepolarizationReversalPotential_mV: float,
        AfterDepolarizationRise_ms: float,
        AfterDepolarizationDecay_ms: float,
        AfterDepolarizationPeakConductance_nS: float,
        AfterDepolarizationSaturationMultiplier: float,
        AfterDepolarizationRecoveryTime_ms: float,
        AfterDepolarizationDepletion: float,
        AfterDepolarizationSaturationModel: str ("clip" | "resource"),
        AdaptiveThresholdDiffPerSpike: float,
        AdaptiveTresholdRecoveryTime_ms: float,
        AdaptiveThresholdDiffPotential_mV: float,
        AdaptiveThresholdFloor_mV: float,
        AdaptiveThresholdFloorDeltaPerSpike_mV: float,
        AdaptiveThresholdFloorRecoveryTime_ms: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        NeuronID: int,
        Warning: str (optional)
    ]
```

### Simulation - Neuron - LIFC - Edit
 - Name: `Simulation/Neuron/LIFC/Edit`  
 - Changes the given fields of the listed neurons (an empty list means all neurons) and sets their membrane potential to the resting potential. Only these seven fields can be edited; each is optional.
 - Query: 
```json
    [
        SimulationID: int,
        NeuronIDs: list<int>,
        RestingPotential_mV: float (optional),
        ResetPotential_mV: float (optional),
        SpikeThreshold_mV: float (optional),
        MembraneResistance_MOhm: float (optional),
        MembraneCapacitance_pF: float (optional),
        RefractoryPeriod_ms: float (optional),
        SpikeDepolarization_mV: float (optional)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - LIFCReceptor - Create
 - Name: `Simulation/LIFCReceptor/Create`  
 - One receptor type at one synapse. Both compartments must belong to neurons that already exist, and `PSPRise_ms` and `PSPDecay_ms` must be > 0 and differ; otherwise the receptor is refused and not stored.
 - Query: 
```json
    [
        SimulationID: int,
        SourceCompartmentID: int,
        DestinationCompartmentID: int,
        ReversalPotential_mV: float,
        PSPRise_ms: float,
        PSPDecay_ms: float,
        PeakConductance_nS: float,
        Weight: float,
        OnsetDelay_ms: float,
        Neurotransmitter: str ("AMPA" | "NMDA" | "GABA"),
        voltage_gated: bool,
        STDP_Method: str ("Hebbian" | "Anti-Hebbian" | "None"),
        STDP_A_pos: float,
        STDP_A_neg: float,
        STDP_Tau_pos: float,
        STDP_Tau_neg: float,
        STDP_Shift: float,
        ReceptorMorphology: int,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ReceptorID: int
    ]
```

### Simulation - NetmorphLIFCReceptor - Create
 - Name: `Simulation/NetmorphLIFCReceptor/Create`  
 - As `Simulation/LIFCReceptor/Create`, with `PeakConductance_nS` = `ReceptorQuantity` x `ReceptorPeakConductance_nS` and `OnsetDelay_ms` = `SynapticDelay_ms` + `HillocDistance_um` / `Velocity_mps`. `Velocity_mps` must be > 0.
 - Query: 
```json
    [
        SimulationID: int,
        SourceCompartmentID: int,
        DestinationCompartmentID: int,
        ReversalPotential_mV: float,
        PSPRise_ms: float,
        PSPDecay_ms: float,
        ReceptorPeakConductance_nS: float,
        ReceptorQuantity: int,
        HillocDistance_um: float,
        Velocity_mps: float,
        SynapticDelay_ms: float,
        Neurotransmitter: str ("AMPA" | "NMDA" | "GABA"),
        voltage_gated: bool,
        Weight: float,
        STDP_Method: str ("Hebbian" | "Anti-Hebbian" | "None"),
        STDP_A_pos: float,
        STDP_A_neg: float,
        STDP_Tau_pos: float,
        STDP_Tau_neg: float,
        STDP_Shift: float,
        ReceptorMorphology: int,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ReceptorID: int
    ]
```

### Simulation - LIFCAbstractedFunctional
 - Name: `Simulation/LIFCAbstractedFunctional`  
 - Group the receptors of one type from one neuron onto another (default true). Set before creating receptors.
 - Query: 
```json
    [
        SimulationID: int,
        UseAbstractedFunctional: bool
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - LIFCPreciseSpikeTimes
 - Name: `Simulation/LIFCPreciseSpikeTimes`  
 - Interpolate spike times within a time step (default false).
 - Query: 
```json
    [
        SimulationID: int,
        UsePreciseSpikeTimes: bool
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - SetSTDP
 - Name: `Simulation/SetSTDP`  
 - Apply STDP to receptor weights during runs (default false). `Mode` chooses how spikes are paired: `Nearest` (default; both spike orders, presynaptic arrival time, independent of neuron order) or `Legacy` (NES before 2026-12: updates only at postsynaptic spikes). Without `Mode`, the current mode is kept. See [LIFC.md](LIFC.md#stdp).
 - Query: 
```json
    [
        SimulationID: int,
        DoSTDP: bool,
        Mode: str ("Nearest" | "Legacy", optional)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - SetPrePostStrength
 - Name: `Simulation/SetPrePostStrength`  
 - Sets the effective peak conductance from `PreSyn` to `PostSyn` (neuron IDs) by changing receptor weights. With `Neurotransmitter`, only receptors of that type change; without it, the first AMPA group gets the conductance and the other groups from `PreSyn` get weight 0 (LIFC). See [LIFC.md](LIFC.md#strength-routes).
 - Query: 
```json
    [
        SimulationID: int,
        PreSyn: int,
        PostSyn: int,
        Conductance_nS: float,
        Neurotransmitter: str ("AMPA" | "NMDA" | "GABA", optional)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - BatchSetPrePostStrength
 - Name: `Simulation/BatchSetPrePostStrength`  
 - `Simulation/SetPrePostStrength` for lists of equal length. `Neurotransmitter` is one type for all entries or a list with one per entry.
 - Query: 
```json
    [
        SimulationID: int,
        PreSyn: list<int>,
        PostSyn: list<int>,
        Conductance_nS: list<float>,
        Neurotransmitter: str or list<str> (optional)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - SetAllStrength
 - Name: `Simulation/SetAllStrength`  
 - `Simulation/SetPrePostStrength` for every connected pair of neurons, e.g. to clear all strengths before setting some.
 - Query: 
```json
    [
        SimulationID: int,
        Conductance_nS: float,
        Neurotransmitter: str ("AMPA" | "NMDA" | "GABA", optional)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE
    ]
```

### Simulation - PatchClampDAC - Create
 - Name: `Simulation/PatchClampDAC/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        DestinationCompartmentID: int,
        ClampPosX_um: float,
        ClampPosY_um: float,
        ClampPosZ_um: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        PatchClampDACID: int
    ]
```

### Simulation - PatchClampDAC - SetOutputList
 - Name: `Simulation/PatchClampDAC/SetOutputList`  
 - Query: 
```json
    [
        "SimulationID": int,
        "PatchClampDACID": int,
        "ControlData": [
        [ <t_ms> (float), <v_mV> (float) ],
        ...
        (more pairs)
        ]
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```


### Simulation - PatchClampADC - Create
 - Name: `Simulation/PatchClampADC/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        SourceCompartmentID: int,
        ClampPosX_um: float,
        ClampPosY_um: float,
        ClampPosZ_um: float,
        Name: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        PatchClampADCID: int
    ]
```



### Simulation - PatchClampADC - SetSampleRate
 - Name: `Simulation/PatchClampADC/Create`  
 - Query: 
```json
    [
        SimulationID: int,
        PatchClampADCID: int,
        Timestep_ms: float
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### Simulation - PatchClampADC - GetRecordedData
 - Name: `Simulation/PatchClampADC/GetRecordedData`  
 - Query: 
```json
    [
        SimulationID: int,
        PatchClampADCID: int,
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        Timestep_ms: float,
        RecordedData_mV: list<float>
    ]
```

### Simulation - SetSpecificAPTimes
 - Name: `Simulation/SetSpecificAPTimes`  
 - Query: 
```json
    [
        "SimulationID": <SimID>,
        "TimeNeuronPairs": [
            [ <t_ms>, <neuron-id> ],
            (more pairs)
        ]
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### Simulation - SetSpontaneousActivity
 - Name: `Simulation/SetSpontaneousActivity`  
 - Query: 
```json
    [
        "SimulationID": <SimID>,
        "SpikeIntervalMean_ms": <float>,
        "SpikeIntervalStDev_ms": <float>,
        "NeuronIDs": [
            (neuron-id,)
        ]
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```


### Visualizer - GetStatus
 - Name: `Visualizer/GetStatus`  
 - Query: 
```json
    [
        SimulationID: int,
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        VisualizerStatus: ENUM_VISUALIZER_STATUS
    ]
```

### Visualizer - GetImageHandles
 - Name: `Visualizer/GetImageHandles`  
 - Query: 
```json
    [
        SimulationID: int,
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ImageHandles: list<string>
    ]
```

### Visualizer - GetImage
 - Name: `Visualizer/GetImage`  
 - Query: 
```json
    [
        SimulationID: int,
        ImageHandle: string
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ImageData: base64 encoded string of binary image data
    ]
```

### Visualizer - GenerateImages
 - Name: `Visualizer/GenerateImages`  
 - Query: 
```json
    [
        "SimulationID": <SimID>,
        "Locations": [
          {
               "CameraPositionX_um": float,
               "CameraPositionY_um": float,
               "CameraPositionz_um": float,
               "CameraLookAtPositionX_um": float,
               "CameraLookAtPositionY_um": float,
               "CameraLookAtPositionz_um": float,
               "CameraFOV_deg": float
           },
           ...
           ]
        "ImageWidth_px": unsigned int,
        "ImageHeight_px": unsigned int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```


### VSDA - EM - Initialize
 - Name: `VSDA/EM/Initialize`  
 - Query: 
```json
    [
        SimulationID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### VSDA - EM - SetupMicroscope
 - Name: `VSDA/EM/SetupMicroscope`  
 - Query: 
```json
    [
        SimulationID: int,
        PixelResolution_nm: float,
        ImageWidth_px: int,
        ImageHeight_px: int,
        SliceThickness_nm: float,
        ScanRegionOverlap_percent: float,
        MicroscopeFOV_deg: int,
        NumPixelsPerVoxel_px: int,
        GeneratePerlinNoise: bool,
        NoiseIntensity: float,
        DefaultIntensity: float,
        SpatialScale: float,
        RenderBorders: bool,
        BorderEdgeIntensity: int,
        BorderThickness_um: float,
        GenerateImageNoise: bool,
        ImageNoiseIntensity: int,
        PreBlurNoisePasses: int,
        PostBlurNoisePasses: int,
        EnableGaussianBlur: bool,
        GuassianBlurSigma: float
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### VSDA - EM - DefineScanRegion
 - Name: `VSDA/EM/DefineScanRegion`  
 - Query: 
```json
    [
        SimulationID: int,
        Point1X_um: float,
        Point1Y_um: float,
        Point1Z_um: float,
        Point2X_um: float,
        Point2Y_um: float,
        Point2Z_um: float
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ScanRegionID: int
    ]
```

### VSDA - EM - QueueRenderOperation
 - Name: `VSDA/EM/QueueRenderOperation`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### VSDA - EM - VSDAEMGetRenderStatus
 - Name: `VSDA/EM/VSDAEMGetRenderStatus`  
 - Query: 
```json
    [
        SimulationID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        RenderStatus: ENUM_VSDA_EM_STATUS_CODE,
        CurrentSlice: int,
        TotalSlices: int,
        CurrentSliceImage: int,
        TotalSliceImages: int,
        CurrentRegion: int,
        TotalRegions: int,
    ]
```

### VSDA - EM - VSDAEMGetImageStack
 - Name: `VSDA/EM/VSDAEMGetImageStack`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        RenderedImages: list<string>
    ]
```

### VSDA - EM - VSDAEMGetIndexData
 - Name: `VSDA/EM/VSDAEMGetIndexData`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        "StatusCode": ENUM_STATUS_CODE,
        "RegionStartXIndex": <int>,
        "RegionEndXIndex": <int>,
        "RegionStartYIndex": <int>,
        "RegionEndYIndex": <int>,
        "RegionStartZIndex": <int>,
        "RegionEndZIndex": <int>,
        
        "ImageProperties": [
            {
                "Handle": <str>,
                "StartXIndex": <int>,
                "EndXIndex": <int>,
                "StartYIndex": <int>,
                "EndYIndex": <int>,
                "StartZIndex": <int>,
                "EndZIndex": <int>
            },
            ...
        ]
    ]
```

### VSDA - EM - PrepareNeuroglancerDataset
 - Name: `VSDA/EM/PrepareNeuroglancerDataset`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        "StatusCode": ENUM_STATUS_CODE
    ]
```

### VSDA - EM - GetDatasetHandle
 - Name: `VSDA/EM/GetDatasetHandle`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        "StatusCode": ENUM_STATUS_CODE,
        "DatasetHandle": <str>
    ]
```

### VSDA - EM - GetNeuroglancerDatasetURL
 - Name: `VSDA/EM/GetNeuroglancerDatasetURL`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        "StatusCode": ENUM_STATUS_CODE,
        "NeuroglancerURL": <str>
    ]
```

The client replaces every `URL_BASE_STRING` in the URL with the address of the API
server, which serves both the Neuroglancer page (`/Neuroglancer/`) and the dataset.



### VSDA - GetImage
 - Name: `VSDA/GetImage`  
 - Query: 
```json
    [
        // SimulationID: int,
        ImageHandle: str
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ImageData: base64 encoded binary string of image data
    ]
```





### VSDA - Ca - Initialize
 - Name: `VSDA/Ca/Initialize`  
 - Query: 
```json
    [
        "SimulationID": int
    ]
```
 - Response:
```json
    [
        "StatusCode": ENUM_STATUS_CODE
    ]
```

### VSDA - Ca - SetupMicroscope
 - Name: `VSDA/Ca/SetupMicroscope`  
 - Query: 
```json
    [
        SimulationID: int,
        VoxelResolution_nm: float,
        ImageWidth_px: int,
        ImageHeight_px: int,
        NumVoxelsPerSlice: int,
        ScanRegionOverlap_percent: float,
        NumPixelsPerVoxel_px: int,
        "FlourescingNeuronIDs": list<NeuronID:int>,
        "CalciumIndicator": string,
        "IndicatorRiseTime_ms": float,
        "IndicatorDecayTime_ms": float,
        "IndicatorInterval_ms": float
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### VSDA - Ca - DefineScanRegion
 - Name: `VSDA/Ca/DefineScanRegion`  
 - Query: 
```json
    [
        SimulationID: int,
        Point1X_um: float,
        Point1Y_um: float,
        Point1Z_um: float,
        Point2X_um: float,
        Point2Y_um: float,
        Point2Z_um: float
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        ScanRegionID: int
    ]
```

### VSDA - Ca - QueueRenderOperation
 - Name: `VSDA/Ca/QueueRenderOperation`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
    ]
```

### VSDA - Ca - GetRenderStatus
 - Name: `VSDA/Ca/GetRenderStatus`  
 - Query: 
```json
    [
        SimulationID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        RenderStatus: ENUM_VSDA_CA_STATUS_CODE,
        CurrentSlice: int,
        TotalSlices: int,
        CurrentSliceImage: int,
        TotalSliceImages: int,
        CurrentRegion: int,
        TotalRegions: int,
    ]
```

### VSDA - Ca - GetImageStack
 - Name: `VSDA/Ca/GetImageStack`  
 - Query: 
```json
    [
        SimulationID: int,
        ScanRegionID: int
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        RenderedImages: list<string>
    ]
```


### Netmorph - ListOutputs
Lists the stored Netmorph output directories of the caller, or of another user named in `Owner` (stored data is readable by all users). They are under `NetmorphOutput/` in that user's NES storage root. Needs no simulation, so it also works for finished runs, deleted simulations and after an NES restart.
 - Name: `Netmorph/ListOutputs`
 - Query:
```json
    [
        Owner: `str` (optional, default: the caller)
    ]
```
 - Response (sorted by `ModifiedUnix`, oldest first):
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        Owner: str,
        Outputs: list<{OutputID: str, ModifiedUnix: int, Bytes: int, NumFiles: int, InProgress: bool}>
    ]
```
`OutputID` is the UUID directory name that `Netmorph/StartSimulation` returns as the last part of `NetmorphOutputDirectory`. `ModifiedUnix` is the newest file's modification time in seconds since 1970. `InProgress` is true while a Netmorph run started by this NES process is still writing to that directory; its files may then be incomplete. It is false for finished runs and for output from before an NES restart.

### Netmorph - ListOutputFiles
 - Name: `Netmorph/ListOutputFiles`
 - Query:
```json
    [
        OutputID: `str`
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        Owner: str,
        Files: list<{Name: str, Bytes: int, ModifiedUnix: int}>,
        InProgress: bool
    ]
```

### Netmorph - GetOutputFile
Returns part of a file from a stored Netmorph output directory. Fetch a large file in several calls by advancing `Offset` until `EOF` is true. Compressed files (`<name>.zst`) are returned as they are.
 - Name: `Netmorph/GetOutputFile`
 - Query:
```json
    [
        OutputID: `str`,
        FileName: `str`,
        Offset: `int` (optional, default 0),
        Length: `int` (optional, default 16 MiB, at most 64 MiB)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        Owner: str,
        FileData: Base64EncodedString,
        Offset: int,
        Length: int,
        FileBytes: int,
        EOF: bool,
        InProgress: bool
    ]
```
`ListOutputFiles` and `GetOutputFile` find an `OutputID` in any user's storage (output IDs are unique) and report its `Owner`. `OutputID` may contain only letters, digits and `-`. `FileName` may not contain `/`, `\` or `..`, nor start with `.`, and symlinks are refused. `Netmorph/GetFile` (by `SimulationID`) now applies the same file name rule.






Todo: Add other routes here.


### Manage - ServerInfo
Who runs this NES process, where and since when, its memory and load, and the simulations it holds in memory with their owners. Used by BrainGenix Manager to tell several running servers apart. Needs no simulation.
 - Name: `Manage/ServerInfo`
 - Query: `{}`
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        Service: "NES", Hostname: str, BindHost: str, Port: int, PID: int, InstanceID: str,
        ProcessOwner: str, StartedAt: int, Uptime_s: int, Version: str, APIVersion: str,
        OutputBasePath: str, CPUCount: int, RAMTotal: int, RAMFree: int, LoadAverage: list<float>,
        Simulations: list<{ID: int, Name: str, Owner: str, T_ms: float, IsProcessing: bool, IsRendering: bool, KeepResident: bool}>,
        ActiveSimulations: int
    ]
```
`ProcessOwner` is the OS account running NES. `StartedAt` is in seconds since 1970.

### Manage - ListExperiments
Lists what is stored under the output base path, for all users or for the one named in `Owner` (stored data is readable by all users). There is one entry per item in `SavedSimulations`, `Models`, `NeuroglancerDatasets`, `Renders`, `Meshes` and `NetmorphOutput`. Anything else directly under a user's root is one entry with `Category` `Other`. Symlinks are skipped.
 - Name: `Manage/ListExperiments`
 - Query:
```json
    [
        Owner: `str` (optional, default: all users)
    ]
```
 - Response:
```json
    [
        StatusCode: ENUM_STATUS_CODE,
        OutputBasePath: str,
        Owners: list<str>,
        Experiments: list<{Owner: str, Category: str, Name: str, Path: str, IsDirectory: bool,
                           SizeBytes: int, FileCount: int, Modified: int, SizeIsPartial: bool (only if true),
                           Children: list<str> (directories: up to 50 names),
                           InProgress: bool (NetmorphOutput only)}>,
        Truncated: bool
    ]
```
To stay fast, counting stops at 200,000 files per entry (`SizeIsPartial`) and 2,000,000 per request, and at most 20,000 entries are listed (`Truncated`). `InProgress` means as in `Netmorph/ListOutputs`.
