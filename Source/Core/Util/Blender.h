#pragma once

#include <string>

namespace BG {
namespace NES {
namespace Util {
namespace Blender {

// Where NES looks for Blender when the config file doesn't name one.
inline const std::string kDefaultPath = "/opt/BrainGenix/blender/blender";

// Where the setup steps are, for messages to clients and the log.
inline const std::string kDocs = "Docs/Blender.md in the BrainGenix-NES repository";

// The config file NES started with; Find() re-reads its Netmorph_BlenderPath
// each time, so setting up Blender needs no NES restart.
void SetConfigFile(const std::string& _ConfigFile);

// The Blender executable NES uses for .blend output: Netmorph_BlenderPath from
// the config file, else kDefaultPath. Returns "" if that file isn't an
// executable, with the reason (for the client) in _Why.
std::string Find(std::string& _Why);

// True if the Netmorph model text asks for .blend output. Only used to refuse
// such a request early with a helpful message: Netmorph itself never runs a
// Blender named by the model (see NetmorphRun).
bool ModelRequestsBlend(const std::string& _ModelContent);

} // namespace Blender
} // namespace Util
} // namespace NES
} // namespace BG
