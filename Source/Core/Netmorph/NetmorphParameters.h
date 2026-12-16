//=================================//
// This file is part of BrainGenix //
//=================================//

/*
    Description: This file defines paremters for the Netmorph.
    Additional Notes: None
    Date Created: 2024-02-07
    Author(s): Thomas Liao


    Copyright (C) 2023  Thomas Liao

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU Affero General Public License as
    published by the Free Software Foundation, either version 3 of the
    License, or (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

*/

#pragma once

// Standard Libraries (BG convention: use <> instead of "")
#include <cstdint>
#include <vector>
#include <atomic>
#include <string>
#include <map>
#include <chrono>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <vsg/maths/vec3.h>

#include <Include/Netmorph.h>

// Internal Libraries (BG convention: use <> instead of "")
//#include <Simulator/Structs/Simulation.h>

namespace BG {
namespace NES {
namespace Simulator {

// forward declaration:
struct Simulation;

enum NetmorphState { Netmorph_NONE, Netmorph_REQUESTED, Netmorph_WORKING, Netmorph_DONE };


/**
 * @brief Struct containing various operation parameters used for netmorph.
 * A worker thread monitors the state attribute of this struct.
 * 
 */
struct NetmorphParameters {

    // *** We don't really need this, because we can give the model content directly.
    //std::string ModelFile; /**String containing the magic modelfile that netmorph needs to do stuff. See the netmorph manual for how to do that, cause IDK*/

    // BAD BAD BAD BAD
    Simulation* Sim; // This is terrible and we should NEVER EVER DO THIS AGAIN!!!!!!
    // This struct is included in simulation, and we include simulation in here - BAD!!!

    std::string ModelContent; /**String containing the Netmorph model.*/

    std::string OutputDirectory; /**A unique output directory. */
    std::string BlenderExecPath; /**The Blender NES chose for this run ("" = none): never the model's own blender_exec_path. */

    int Progress_percent; /**Netmorph status percent*/

    // Stored-item metadata (Docs/Metadata.md). Empty MetadataPath: none is
    // written (e.g. unit tests). Set by Netmorph/StartSimulation.
    std::string MetadataPath;
    std::chrono::steady_clock::time_point StartedAt;
    bool CellTypesFromRegions = false; // fill user.cell_types from region names
    std::map<std::string, int> RegionNeuronCounts; // filled while building the NES network

    Netmorph Result; /**Output provided by netmorph written to this struct*/

    // Written by the request thread (REQUESTED) and the Netmorph thread (DONE),
    // read by status requests. Atomic, and set to DONE only after Result is
    // complete, so a status request that sees DONE also sees the whole Result.
    std::atomic<NetmorphState> State{Netmorph_NONE}; /**Sets the state of this Netmorph task*/

};

}; // namespace Simulator
}; // namespace NES
}; // namespace BG
