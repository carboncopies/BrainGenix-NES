# Metadata of stored NES data

Every item NES stores (Netmorph outputs, saved simulations, models, renders,
Neuroglancer datasets, recordings and analyses) gets a small JSON file that says who made it, with
which code and client, how the run ended, what it was made from, and whether
it must be kept. The file sits next to the data, so an item that is copied or
moved still describes itself.

NES writes it from version 1.9.0. The `Owner` in requests, `simulation_name`,
the checksum of a loaded model or save, and the protection of marked models are
from NES 1.12.0 (with PythonClient 1.6.0). Recordings are from NES 1.14.0,
analyses from NES 1.15.0.

This document is the reference. To look at metadata, use the BrainGenix-Manager:
its tree shows what was made from what, and it edits labels and marks. To write
and use metadata in scripts, see `doc/Working-with-stored-data.md` in
BrainEmulationChallenge.

Three parties write it, each only what it knows:

| Section | Written by | How |
| --- | --- | --- |
| `nes` | NES | automatically; nobody can change it through the API |
| `client` | PythonClient | automatically, sent with the request that makes the item |
| `user` | the script | free-form fields, at creation or later (owner or admin) |
| `links` | NES | automatically, from the simulation the item belongs to |
| `do_not_delete` | owner or admin | `Storage/SetDoNotDelete` |
| `changes` | NES | a line for every change made through the API |

Design decisions and their reasons:
[Design: metadata and do-not-delete marks for stored NES data](https://claude.ai/artifact/PXakgLTRyjd7C2TD1RSt7n).

## Where the files are

`<owner>` is a user folder under NES's `Output_BasePath`
(`/var/lib/BrainGenix/NES` on the VM).

| Kind | Stored item | Metadata file | ID |
| --- | --- | --- | --- |
| `NetmorphOutput` | `<owner>/NetmorphOutput/<OutputID>/` | `metadata.json` in the folder | the output UUID |
| `SavedSimulation` | `<owner>/SavedSimulations/<name>.NES` | `<name>.NES.metadata.json` beside it | `<name>` (as `Simulation/Load` takes it) |
| `Model` | `<owner>/Models/<name>` | `<name>.metadata.json` beside it | `<name>` (as `Simulation/LoadModel` takes it) |
| `Renders` | `<owner>/Renders/<SimulationUUID>/` | `metadata.json` in the folder | the SimulationUUID |
| `NeuroglancerDataset` | `<owner>/NeuroglancerDatasets/<ID>/` and `<owner>/Meshes/<ID>/` | `metadata.json` in the dataset folder | the dataset UUID |
| `Recording` | `<owner>/Recordings/<ID>/recording.h5` | `metadata.json` in the folder | a UUID made by PythonClient |
| `Analysis` | `<owner>/Analyses/<ID>/` (`scores.json`, `report.html`) | `metadata.json` in the folder | a UUID made by PythonClient |

- A Netmorph output also keeps the model text NES grew it from, as
  `model.netmorph` in the output folder.
- Files are written to a temporary name and then renamed, so a reader never
  sees half a file.
- Listings skip `*.metadata.json` files: they belong to the item beside them.
- Renders used to go to `Renders/Simulation<ID>/`, a name reused after every
  NES restart. Image handles now start with `Renders/<SimulationUUID>/`.
  PythonClient 1.5.0 still saves downloaded images under the old local names
  (`Simulation<ID>_Region<R>_Slice…`), so scripts that read them need no change.

## The file

An example, for a Netmorph output:

```json
{
  "format": 1,
  "nes": {
    "kind": "NetmorphOutput",
    "id": "2adc00ad-6f0e-4a4e-9a51-3c1b0c0b3f11",
    "owner": "rkoene",
    "created_by": "rkoene",
    "created": "2026-12-17T10:02:11Z",
    "finished": "2026-12-17T10:03:40Z",
    "outcome": "Done",
    "run_time_s": 89.2,
    "nes_version": "1.12.0",
    "netmorph_version": "v2026.12.0",
    "neuron_class": "LIFC",
    "model_sha256": "5f0c…",
    "random_seed": 1234,
    "regions": {"PN": 50, "KC": 200},
    "files": [
      {"name": "model.netmorph", "bytes": 4211, "sha256": "5f0c…"},
      {"name": "Admonishing.neurons", "bytes": 81233, "sha256": "a19e…"}
    ],
    "file_count": 2,
    "total_bytes": 85444
  },
  "client": {
    "client_version": "1.6.0",
    "script": "/home/rkoene/src/BrainEmulationChallenge/src/models/Drosophilla_model/gen_model.py",
    "arguments": ["-Samples", "10"],
    "git_commit": "b68cba8…",
    "git_dirty": false,
    "host": "ccfbgworkserver01",
    "os_user": "rkoene",
    "session_started": "2026-12-17T10:01:58Z"
  },
  "user": {
    "batch": "mushroom-body-rerun",
    "sample": 7,
    "tags": ["phase1"],
    "cell_types": {"by": "region", "map": {"PN": "PN", "KC": "KC"}}
  },
  "links": {
    "simulation": "9b1f4c2e-…",
    "simulation_name": "MushroomBody-7"
  },
  "do_not_delete": {"value": true, "set_by": "rkoene", "set": "2026-12-17T11:00:00Z",
                    "reason": "results used in optimization"},
  "changes": [
    {"who": "rkoene", "when": "2026-12-17T11:00:00Z", "what": "do_not_delete set: results used in optimization"}
  ]
}
```

### `nes`

Filled in by NES only. Fields that do not apply to a kind are left out, never
guessed.

| Field | Kinds | Meaning |
| --- | --- | --- |
| `kind`, `id`, `owner` | all | what and where the item is; `owner` is its user folder |
| `created_by` | all | the logged-in user whose request made it |
| `created` | all | UTC time, ISO 8601 |
| `finished`, `outcome`, `run_time_s` | NetmorphOutput, NeuroglancerDataset | when and how the work ended: `Running`, `Done` or `Failed` |
| `nes_version`, `netmorph_version` | all | `git describe` of the NES and Netmorph code that ran |
| `neuron_class` | NetmorphOutput, Model | `SC` or `LIFC` |
| `model_format` | Model | the model file format version (Docs/SaveModel.md) |
| `segmentation`, `meshes` | NeuroglancerDataset | whether the dataset has a segmentation layer and meshes |
| `model_sha256`, `random_seed` | NetmorphOutput | checksum of the model text; `randomseed=` from the model when it sets one |
| `regions` | NetmorphOutput | each Netmorph region with its number of neurons (neurons outside regions count as `universal`) |
| `files`, `file_count`, `total_bytes` | NetmorphOutput, SavedSimulation, Model | each file with size and SHA-256 of its content |
| `file_count`, `total_bytes` | NeuroglancerDataset | counts only: these hold thousands of image chunks (for Renders, `Storage/List` counts the folder when asked) |
| `partial` | any | `true` when the item existed before NES wrote metadata, and the file was started by a later change |
| `backfilled` | any | `true` when the backfill tool wrote it (see "Existing data") |

Netmorph outputs that were backfilled have no `regions`. A tool that needs them
reads the `regions=` line of the output's command file (`*.nibr.clp`), as the
BrainGenix-Manager does.

Compressed outputs: `compress_netmorph_outputs.sh` (BEC `Tools/`) compresses
finished Netmorph output files to `<name>.zst` and updates `files`: each
compressed entry gets the `.zst` name and its stored `bytes`,
`"compressed": "zstd"` and `uncompressed_bytes`. Its `sha256` stays that of
the uncompressed content (`zstd -dc <file> | sha256sum`). `total_bytes`
becomes the stored size, and the change is recorded in `changes`.

### `client`

Sent by PythonClient (from 1.5.0) as `ClientContext` with
`Netmorph/StartSimulation`, `Simulation/Save` and `Simulation/SaveModel`, and
stored as sent. The client version, the running script and its arguments, the
script's git commit and whether it had uncommitted changes, the machine, the
OS user and when the client session started.

### `user`

Free-form fields from the script, at most 64 KB in all (results and labels,
not data). Agreed keys, which tools rely on:

| Key | Value | Used by |
| --- | --- | --- |
| `batch`, `sample`, `description` | text or number | listings, the BrainGenix-Manager |
| `parameters`, `results` | object | the BrainGenix-Manager's table of a batch: what a sample was made with, and its scores |
| `tags` | list of text | `Storage/List` filter `Tag`, the BrainGenix-Manager |
| `cell_types` | `{"by": "region" or "neuron", "map": {name: type}}` | the realism tester, unless `--cell-types` or `--types-from` is given; for a model typed by region it reads each cell's region from the linked Netmorph output. The BrainGenix-Manager uses it to choose the tester's profile |

`cell_types` maps Netmorph region names (`by: region`) or NES neuron names such
as `KC-12` (`by: neuron`) to the experimenter's cell type. NES checks its shape
when it is set.

Cell types from region names: with `CellTypesFromRegions: true` on
`Netmorph/StartSimulation`, NES sets `cell_types` to `{"by": "region"}` with each
region name as its own type. A map the script passes in `Metadata` wins. The
simulation keeps the map, so a model saved from it gets it too.

### `links`

How the items of one simulation belong together. Every simulation gets a
`SimulationUUID` when it is created or loaded; NES's `SimulationID` numbers
can't serve, as they start again at 0 after every NES restart.

Beside `simulation`, every kind also has `simulation_name`: the name the script
gave the simulation (from NES 1.12.0; left out when it has none). It is for people to read and need not be unique, so go by `simulation`
to find what belongs together. A simulation loaded from a save has the name of
the simulation that was saved.

| Kind | Links |
| --- | --- |
| NetmorphOutput | `simulation`: the simulation it was grown into; `loaded_from` when the run replayed a loaded save |
| SavedSimulation | `simulation`; `netmorph_output` it was grown from; `loaded_from` |
| Model | the same as a saved simulation |
| Renders | `simulation`; `netmorph_output` |
| NeuroglancerDataset | `simulation`; `netmorph_output`; `renders` (the render folder ID) and `region` |
| Recording | the same as a saved simulation |
| Analysis | `recordings`: a list of `{"condition", "role", "id", "owner", "sha256"}`, where `role` is `ground_truth` or `submission`; no `simulation`, as an analysis compares several |

`loaded_from` is `{"kind": "SavedSimulation" or "Model", "id": …, "owner": …,
"sha256": …}`. `owner` is whose save or model it was, as several users can have
a model of the same name. `sha256` (from NES 1.12.0) is the
checksum of the file that was loaded. A model can be saved again under the same
name, so compare it with the model's current `files[0].sha256`: when they
differ, the item was made from an earlier version of that model. Both are left
out when not certain.

A simulation loaded from a save gets a new SimulationUUID with the save as its
parent, so save, load, change, save stays traceable. Loading a save replays its
requests, so a save that came from Netmorph runs Netmorph again and makes a new
Netmorph output, linked to the save it replays.

### `do_not_delete`

`{"value": true or false, "set_by", "set", "reason"}`. NES never deletes stored
data. For clean-up tools the mark is a promise that they keep: they skip marked items
and report them as kept. Deleting a marked item means clearing the mark first,
which `changes` records.

A marked model also keeps its content (from NES 1.12.0): `Simulation/SaveModel`
refuses to save over it. Use another name, or clear the mark first. A model without the mark
is replaced without a question, so the usual way is to save over a model while
developing it, and to mark it once it is worth keeping. Saved simulations have
the time in their name and are never saved over.

A clean-up tool finds the mark without NES: `metadata.json` in an item's
folder, or `<file>.metadata.json` beside a save or model, with
`"do_not_delete": {"value": true}`. The storage scan on the BrainGenix work
server (`find_old_outputs.py`) leaves marked items out of its list of old data
and totals them as kept. `Storage/List` with `DoNotDelete` gives the same set
through the API.

### `changes`

Every change through the API appends `{"who", "when", "what"}`.

## Rules

- Everyone may list items and read any metadata.
- Only the item's owner or an admin may change `user` or `do_not_delete`. An
  owner may clear a mark an admin set on their data.
- Nobody changes `nes`, `client` or `links` through the API.

## Whose item: `Owner`

IDs of Netmorph outputs, renders and datasets are unique, but users choose the
names of models, so several owners can have a model of the same name. The
storage routes that take an `ID`, and `Simulation/Load` and
`Simulation/LoadModel`, accept an optional `Owner` (from NES 1.12.0):

- With `Owner`: that user's item, or an error if they have none.
- Without it: the requester's own item (for `Simulation/LoadModel`, that of the
  simulation's owner); else the only one there is.
- Without it, when the requester has none and several others do: an error that
  names the owners. NES doesn't choose one.

Earlier NES versions ignore `Owner` and take the first one they find. The
replies of `Storage/GetMetadata`, `Storage/GetNeuroglancerURL`,
`Simulation/Load` and `Simulation/LoadModel` give the `Owner` that was used.
PythonClient checks it first when an owner is given, so it refuses rather than
use someone else's item on an earlier NES.

A simulation that loaded a model remembers whose it was, and a save of that
simulation loads the same owner's model again, whoever loads the save. It loads
that model as it is then: saving a model again changes what such saves give.

`Simulation/SaveModel` takes no `Owner`: it always saves in the folder of the
simulation's owner.

## Routes

All are reached through the API's `/NES` endpoint, like other NES routes.
`Kind` is one of the kinds above; `ID` as in the table.

### Written automatically

| Route (existing) | What NES adds to the metadata |
| --- | --- |
| `Netmorph/StartSimulation` | creates the output's file with `nes` (outcome `Running`), `client`, `user` and `links`, and saves `model.netmorph`; at the end of the run adds `finished`, `outcome`, `run_time_s`, `regions` and `files` |
| `Simulation/Save` | `<name>.NES.metadata.json` |
| `Simulation/SaveModel` | `<name>.metadata.json`, when the save has finished |
| render requests (`VSDA/EM/…`, `VSDA/Ca/…`) | `Renders/<SimulationUUID>/metadata.json`, when the first image is written |
| `VSDA/EM/PrepareNeuroglancerDataset` (conversion) | `metadata.json` in the dataset folder |
| `Simulation/SaveRecording` | `metadata.json` in the recording's folder, when the file is complete |
| `Storage/SaveAnalysis` | `metadata.json` in the analysis's folder |
| `Simulation/Load`, `Simulation/LoadModel` | nothing stored; the simulation remembers what it was loaded from for later items |

New optional request fields on `Netmorph/StartSimulation`, `Simulation/Save`
and `Simulation/SaveModel`:

| Field | Meaning |
| --- | --- |
| `ClientContext` | object, stored as the `client` section (PythonClient sends it) |
| `Metadata` | object, the first `user` fields |
| `CellTypesFromRegions` | `true` to fill `cell_types` from Netmorph region names (`Netmorph/StartSimulation` only) |

Their replies also carry `SimulationUUID`, as does `Simulation/Create`'s
(from NES 1.9.1); `Netmorph/StartSimulation` also
returns `NetmorphOutputID`, and the `Simulation/Load` task's result has the
new simulation's `SimulationUUID`. A malformed `ClientContext`, `Metadata` or
`CellTypesFromRegions` is refused with `StatusCode` 2 and an `Error` that says
why, before anything is created.

A save or model saved again under the same name keeps its `do_not_delete`,
its `changes` and its `user` fields, with new values for those given again; the
rest describes the new file. A model marked `do_not_delete` can't be saved again
(`StatusCode` 2 with an `Error`), so this concerns a cleared mark.

Loading a save replays the requests that built the simulation, including
`Netmorph/StartSimulation`, `Simulation/Save` and `Simulation/SaveModel`. Those
replays write metadata as usual, with `links.loaded_from` naming the save. A
replayed `Simulation/SaveModel` leaves a marked model as it is; the rest of the
save still loads.

### Storage routes

| Route | Request | Reply | Who may |
| --- | --- | --- | --- |
| `Storage/List` | `Kind` (or `""` for all), optional `Owner`, `DoNotDelete` (true/false), `Tag`, `Simulation` (a SimulationUUID) | `Items`: each with `Kind`, `ID`, `Owner`, `HasMetadata`, `Created`, `Modified` (Unix seconds: when the content last changed, from `nes.finished` or `nes.last_modified` when known, else the file or folder time), `Outcome`, `TotalBytes`, `DoNotDelete`, `Tags`, `Links`, `SHA256` (saves and models, when known; from NES 1.12.0), and `Batch`, `Sample`, `Description` when set; `InProgress` for Netmorph outputs; `Example`, `Condition` and `Stimulation` (its name) for recordings, and `Example` and `Results` for analyses, when set; `Truncated` (more than 20,000 items) | anyone |
| `Storage/GetMetadata` | `Kind`, `ID`, optional `Owner` | `Metadata` (the whole file; `{}` if none), `HasMetadata`, `Owner` | anyone |
| `Storage/SetMetadata` | `Kind`, `ID`, `Fields` (object), optional `Owner`, `Remove` (list of keys) | `Metadata` after the change | owner or admin |
| `Storage/SetDoNotDelete` | `Kind`, `ID`, `Value` (true/false), optional `Owner`, `Reason` | `Metadata` after the change | owner or admin |
| `Storage/GetRecordingFile` | `ID`, optional `Owner`, `Offset`, `Length` (default 16 MiB, at most 64 MiB) | `FileData` (base64), `Offset`, `Length`, `FileBytes`, `EOF`, `Owner` | anyone |
| `Storage/SaveAnalysis` | `AnalysisID` (a UUID the client makes), `Files` (`{"scores.json": base64, "report.html": base64}`, at most 32 MiB together), optional `ClientContext`, `Metadata` | `AnalysisID`, `Owner` | anyone; the analysis is theirs |
| `Storage/GetAnalysisFile` | `ID`, `Name` (`scores.json` or `report.html`), optional `Owner` | `FileData` (base64), `Name`, `Owner` | anyone |
| `Storage/GetNeuroglancerURL` | `ID` (dataset UUID), optional `Owner` | `NeuroglancerURL`, with `URL_BASE_STRING` for the client to replace, as `VSDA/EM/GetNeuroglancerDatasetURL` gives it; `Segmentation`; `Owner` | anyone |

Errors: `StatusCode` 2 with an `Error` text for a bad request or an unknown
or ambiguous item, 4 when the user may not change the item, 1 when the file could not be
written. Changing an item made before NES 1.9.0, which has no metadata yet,
starts its file with a `nes` section marked `partial`.

`Storage/List` with `Simulation` returns everything one simulation produced;
with each item's `Links` the BrainGenix-Manager shows a tree of what was made
from what. `Manage/ListExperiments` also gives `DoNotDelete` and
`SimulationUUID` for each entry that has metadata.

`Storage/GetNeuroglancerURL` works for any stored dataset of any owner,
whether or not its simulation is still in NES. It turns on the segmentation
layer when the dataset was made with one: as its metadata records, or, for
datasets made before metadata, when its `Segmentation` folder holds segment
data (NES makes that folder for every dataset).

The URL opens the dataset in the Neuroglancer that the API server itself
serves, at `URL_BASE_STRING/Neuroglancer/` (needs a BrainGenix-API with that
page, see its `Docs/Neuroglancer.md`). The client replaces **every**
`URL_BASE_STRING` in the URL, as PythonClient does. NES before 1.10.0 gave the
address of Google's public copy instead.

## Recordings

A recording is what one simulation recorded over one interval: spikes, membrane
potentials, the stimulation and, with STDP, the connection weights. It is an HDF5
file that PythonClient writes (`BrainGenix/NES/Tools/Recording.py` describes the
format) and sends with `Simulation/SaveRecording`. A recording has a unique ID and
is never overwritten.

NES adds to `nes`: `neuron_class`, `neurons`, `time_steps`, `t_start_ms`,
`t_end_ms`, `dt_ms`, and the file with its checksum. Agreed keys in `user`:

| Key | Meaning |
| --- | --- |
| `example` | what the network is an example of: `xor`, `autoassociative`, … |
| `condition` | `in-domain`, `out-of-domain` or `at-rest` |
| `stimulation` | `{"name", "settings", "seed"}` |
| `network_state` | `{"stdp", "inhibition", "changed"}`: what was different from the saved model |
| `recording` | filled in by PythonClient: format version, numbers of trials and spikes, how many voltages are stored |

`Simulation/SaveRecording` takes the file in pieces of at most 64 MiB, in order.
Each request has the same `SimulationID`, `RecordingID`, `FileBytes`, `SHA256` (of
the whole file), `ClientContext` and `Metadata`, and its own `Offset` and `Data`
(base64). The reply to the last piece has `Complete`: true. A piece can be sent
again after a network error. Until the file is complete and its checksum is right
it is in `Recordings/.upload-<ID>/`, which no list shows. What is left of an upload
that stopped is removed after a day, when that user stores another recording.

## Analyses

An analysis compares recordings of a submission with recordings of the ground
truth that had the same stimulation. It is made outside NES, by
`analyse_recordings.py` of the data-science repository, and stored with
`Storage/SaveAnalysis`: the scores (`scores.json`) and a page that shows them
(`report.html`). An analysis has a unique ID and is never overwritten.

NES reads from `scores.json` which recordings were compared: for each of its
`conditions`, the `id` of the `ground_truth` and the `submission`. It looks them up
in the storage and writes them to `links.recordings`. It refuses an analysis of
recordings that aren't stored, or whose `sha256` is not that of the stored file.

| Key in `user` | Meaning |
| --- | --- |
| `example` | what the networks are an example of, as for recordings |
| `results` | the main numbers, for lists: the likeness per condition and profile, and the performance |

`report.html` is a page with a script, made by whoever stored the analysis. A
program that shows it should treat it as a page of someone else: no access to the
program's own session, and no network access.

## PythonClient

| Method | Route |
| --- | --- |
| `Storage_List(kind="", owner="", do_not_delete=None, tag="", simulation="")` | `Storage/List` |
| `Storage_GetMetadata(kind, id, owner="")` | `Storage/GetMetadata` |
| `Storage_SetMetadata(kind, id, remove=[], **fields)` (`item_owner=` for the owner) | `Storage/SetMetadata` |
| `Storage_SetDoNotDelete(kind, id, value=True, reason="", owner="")` | `Storage/SetDoNotDelete` |
| `Storage_GetNeuroglancerURL(id, url_base=None, owner="")` | `Storage/GetNeuroglancerURL` |
| `Sim.SaveRecording(Neurons, Trials, Stimulation, Metadata, Weights, Voltages)` | `Simulation/SaveRecording` |
| `Storage_FetchRecording(id, path="", owner="")` | `Storage/GetRecordingFile` |
| `Storage_SaveAnalysis(folder, metadata={})` | `Storage/SaveAnalysis` |
| `Storage_FetchAnalysis(id, folder="", owner="")` | `Storage/GetAnalysisFile` |
| `Netmorph_ListOutputs(owner="")` | `Netmorph/ListOutputs`, now for any user |
| `Sim.ModelLoad(name, owner="")` | `Simulation/LoadModel` |

The `owner` arguments need PythonClient 1.6.0.

PythonClient sends `ClientContext` by itself (set
`BRAINGENIX_NO_CLIENT_CONTEXT=1` to send none). Values of arguments that look
like passwords, tokens or keys (`-password x`, `--token=x`) are sent as `***`.
Scripts pass first `user` fields as `metadata={...}` to `Netmorph_Start`,
`Netmorph_RunAndWait`, `ModelSave` and `SaveSimulation`, and can ask for
`cell_types_from_regions=True` on a Netmorph run. After `Netmorph_Start` the
simulation object has `NetmorphOutputID` and `SimulationUUID`.

`BG_API` has the same as one-line helpers: `BGNES_save(metadata=...)`,
`BGNES_list_stored`, `BGNES_get_metadata`, `BGNES_set_metadata`,
`BGNES_set_do_not_delete` and `BGNES_get_neuroglancer_url`.

PythonClient 1.5.0 needs NES 1.9.0 or later, because it checks that the server
has every route it knows.

## Existing data

`Tools/BackfillMetadata.py` writes metadata for items that have none: those made
before NES 1.9.0, and items copied into the storage by hand. It leaves every item that already has a metadata file alone, so it can
be run again. Without `--write` it only reports what it would do.

- Every item gets a `nes` section from what is on disk: kind, ID, owner,
  `"backfilled": true`, `backfilled_at`, `file_count`, `total_bytes`,
  `last_modified`, and for Netmorph outputs, saves and models the file list.
  Files ending in `.zst` are listed with `"compressed": "zstd"` and their
  compressed size, without a checksum; `--checksums` adds SHA-256 for the
  other files. No `created`, `outcome` or links: those are not known.
- Netmorph outputs named in an ExpsDB file (`--expsdb`, repeat for several)
  also get `nes.netmorph_version`, `nes.nes_commit` and `nes.random_seed`, and
  a `user` section: `batch` (the ExpsDB file name), `sample`, `modelname`,
  `modelfile`, `parameters`, `scriptversion`, `batch_started` and `results`
  (the scores the batch recorded).
- `--mark <ExpsDB name>` marks `do_not_delete` the outputs behind that
  ExpsDB's results: for each sample, its latest run with scores (else its
  latest run). Earlier runs of a sample get metadata but no mark. The mark is
  set by "backfill by <user>@<host>", with `--reason`.
- Items changed in the last hour (`--skip-recent`) are skipped, as a run may
  still be writing them. Run it after NES 1.9.0 is in place, while no batch
  runs.

The shared NES storage was backfilled on December 16, 2026. That run marked the
700 mushroom-body outputs (`ExpsDB_nm2026.11.0`) and the 700 Phase 0
autoassociative outputs (`ExpsDB_phase0_nm2026.11.0`) with the reason "results
used in optimization":

```
Tools/BackfillMetadata.py \
  --expsdb ~/src/BrainEmulationChallenge/src/models/Drosophilla_model/ExpsDB_nm2026.11.0.json \
  --expsdb ~/src/BrainEmulationChallenge/src/models/Drosophilla_model/ExpsDB.json \
  --expsdb <Phase 0 worktree>/src/models/autoassociative/ExpsDB_phase0_nm2026.11.0.json \
  --mark ExpsDB_nm2026.11.0 --mark ExpsDB_phase0_nm2026.11.0 \
  --reason "results used in optimization"        # then again with --write
```

After copying models or other items into the storage by hand, run it again
without options, look at what it would do, and then add `--write`:

```
Tools/BackfillMetadata.py            # reports only
Tools/BackfillMetadata.py --write
```

It can't know what a copied item was made from. If its `.metadata.json` (or the
folder with its `metadata.json`) is copied along, nothing is lost and there is
nothing to backfill.
