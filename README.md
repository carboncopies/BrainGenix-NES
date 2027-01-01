# BrainGenix-NES: Overview 

BrainGenix-NES (Neuron Emulation System) is a cutting-edge simulation platform developed by the Carboncopies Foundation's BrainGenix initiative. It's designed to support research in whole brain emulation (WBE), aiming to replicate brain function in a digital environment. BrainGenix-NES complements the Virtual Brain Platform (VBP), also developed by BrainGenix, which serves as an in-silico experimentation space for neuroscientists.

## Introducing the Whole Brain Emulation Challenge (WBE Challenge)

To catalyze progress in this field, we've introduced the WBE Challenge — a series of standardized data sets and challenges aimed at improving neural circuit reconstruction methods. Drawing inspiration from successful AI challenges like ImageNet, the WBE Challenge provides a structured framework for researchers to develop and test their algorithms against controlled conditions before applying them to real-world data.


## Virtual Scan Data Acquisition (VSDA) System

A notable feature of BrainGenix-NES is its Virtual Scan Data Acquisition (VSDA) system, which simulates two types of data acquisition:  
 1. **VSDA EM**: Renders Electron Microscopy (EM) stacks, enabling researchers to test their reconstruction methods on known-ground truth models.  
 2. **VSDA CA**: Simulates Calcium imaging, enabling the study of neuronal activity patterns within the virtual brain environment.  

## Visualization with Neuroglancer

To facilitate analysis of VSDA EM stacks, BrainGenix-NES integrates with [Neuroglancer](https://github.com/google/neuroglancer) (a visualization tool developed at Google Inc.) — a powerful visualization tool that allows researchers to navigate and examine the complex structures of simulated brain tissue in three dimensions.


## Important folders

- Further documentation is supplied in the [Docs](https://gitlab.braingenix.org/carboncopies/BrainGenix-NES/-/tree/master/Docs) folder.
- Principal components of BrainGenix-NES reside in the [Core](https://gitlab.braingenix.org/carboncopies/BrainGenix-NES/-/tree/master/Source/Core) and [Renderer](https://gitlab.braingenix.org/carboncopies/BrainGenix-NES/-/tree/master/Source/Renderer) folders within the [Source](https://gitlab.braingenix.org/carboncopies/BrainGenix-NES/-/tree/master/Source) folder. The Renderer offers GPU-accelerated 3D rendering for the purpose of simulation and data display, as well as simulated data acquisition that is needed for the analysis of in-silico ground-truth models in the Virtual Brain Platform.

## Join the BrainGenix Community

By contributing to or participating in BrainGenix-NES and the WBE Challenge, you are part of a global effort to unravel brain function's intricacies. Your support helps us refine tools and methodologies that could lead to transformative breakthroughs in neuroscience, medicine, and technology. For more information or to get involved, please visit our website or contact us at contact@carboncopies.org.


## Supported platforms

BrainGenix-NES compiles and runs on modern Linux distributions.

Apple Silicon macOS is supported through the same setup, build, and run scripts:

```bash
cd Tools
./Setup.sh
./Build.sh 6 Release
./Run.sh
```

See [Docs/MacOS.md](Docs/MacOS.md) for prerequisites, MoltenVK notes, and VSDA rendering expectations.

## Neuron models

The neuron classes that NES can simulate, with their equations and parameters, are
described in [Docs/Neurons.md](Docs/Neurons.md).

## Output folder

NES writes its output (e.g. Netmorph runs and renderings) under one shared folder,
`Output_BasePath` in `NES.yaml` (default `/var/lib/BrainGenix/NES`), with one folder per BrainGenix user. It is
world-writable on purpose, so that the NES of any OS account on the machine can write there. `Setup.sh` makes it
(with `sudo`) if it doesn't exist yet. Without it, requests that write output fail, e.g. Netmorph runs. To make it by
hand: `sudo install -d -m 0777 /var/lib/BrainGenix/NES`. For `.blend` output, NES also needs Blender: see
[Docs/Blender.md](Docs/Blender.md).
