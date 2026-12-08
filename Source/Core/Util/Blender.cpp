#include <Util/Blender.h>

#include <algorithm>
#include <mutex>
#include <sstream>

#include <sys/stat.h>
#include <unistd.h>

#include <yaml-cpp/yaml.h>

namespace BG {
namespace NES {
namespace Util {
namespace Blender {

namespace {
std::mutex Mutex_;
std::string ConfigFile_;
} // namespace

void SetConfigFile(const std::string& _ConfigFile) {
    std::lock_guard<std::mutex> Lock(Mutex_);
    ConfigFile_ = _ConfigFile;
}

std::string Find(std::string& _Why) {
    std::string ConfigFile;
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        ConfigFile = ConfigFile_;
    }
    std::string Path = kDefaultPath;
    std::string From = "the default location";
    if (!ConfigFile.empty()) {
        try {
            YAML::Node Config = YAML::LoadFile(ConfigFile);
            if (Config["Netmorph_BlenderPath"] && !Config["Netmorph_BlenderPath"].as<std::string>().empty()) {
                Path = Config["Netmorph_BlenderPath"].as<std::string>();
                From = "Netmorph_BlenderPath in " + ConfigFile;
            }
        } catch (const std::exception&) {
            // An unreadable config file leaves the default location.
        }
    }
    struct stat St;
    if (stat(Path.c_str(), &St) != 0 || !S_ISREG(St.st_mode) || access(Path.c_str(), X_OK) != 0) {
        _Why = "this NES server has no Blender for .blend output (looked for " + Path + ", " + From
               + "). Set it up as described in " + kDocs + "; no NES restart is needed. "
               + "Without outattr_make_full_blend=true, Netmorph still makes the .obj output.";
        return "";
    }
    _Why.clear();
    return Path;
}

bool ModelRequestsBlend(const std::string& _ModelContent) {
    // As Netmorph reads it: name=value; pairs, the last value wins, and lines
    // starting with # or // are comments.
    bool Requested = false;
    std::istringstream Lines(_ModelContent);
    std::string Line;
    auto Trim = [](std::string _S) {
        size_t B = _S.find_first_not_of(" \t\r");
        size_t E = _S.find_last_not_of(" \t\r");
        return B == std::string::npos ? std::string() : _S.substr(B, E - B + 1);
    };
    while (std::getline(Lines, Line)) {
        std::string T = Trim(Line);
        if (T.rfind("#", 0) == 0 || T.rfind("//", 0) == 0) {
            continue;
        }
        std::istringstream Pairs(T);
        std::string Pair;
        while (std::getline(Pairs, Pair, ';')) {
            size_t Eq = Pair.find('=');
            if (Eq == std::string::npos || Trim(Pair.substr(0, Eq)) != "outattr_make_full_blend") {
                continue;
            }
            std::string Value = Trim(Pair.substr(Eq + 1));
            std::transform(Value.begin(), Value.end(), Value.begin(), ::tolower);
            Requested = (Value == "true");
        }
    }
    return Requested;
}

} // namespace Blender
} // namespace Util
} // namespace NES
} // namespace BG
