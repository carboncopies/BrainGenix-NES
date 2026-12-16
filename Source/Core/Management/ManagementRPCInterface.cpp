#include <Management/ManagementRPCInterface.h>
#include <Netmorph/NetmorphRPCInterface.h>

#include <Util/Metadata.h>
#include <Util/StoragePaths.h>
#include <Version.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <thread>

#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/sysinfo.h>
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

namespace fs = std::filesystem;

namespace BG {
namespace NES {
namespace Management {

namespace {

// Upper bounds so a request stays fast even when a user root holds large
// Neuroglancer datasets (hundreds of thousands of chunk files).
constexpr size_t kMaxFilesPerItem = 200000;
constexpr size_t kMaxFilesPerRequest = 2000000;
constexpr size_t kMaxItems = 20000;
constexpr size_t kMaxChildren = 50;

// Like the storage routes, follow no symlinks: a link could point outside the output root.
bool IsSymlink(const fs::directory_entry& _Entry) {
    std::error_code Error;
    return _Entry.is_symlink(Error) || Error;
}

int64_t ToUnixSeconds(fs::file_time_type _Time) {
    // Portable conversion (C++17): shift through both clocks' "now".
    auto SystemTime = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        _Time - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(SystemTime.time_since_epoch()).count();
}

std::string ProcessOwner() {
    struct passwd* Entry = getpwuid(geteuid());
    if (Entry && Entry->pw_name) {
        return Entry->pw_name;
    }
    return std::to_string(geteuid());
}

std::string HostName() {
    char Buffer[256] = {0};
    if (gethostname(Buffer, sizeof(Buffer) - 1) == 0) {
        return Buffer;
    }
    return "unknown";
}

void MemoryInfo(nlohmann::json& _Out) {
#ifdef __linux__
    struct sysinfo Info;
    if (sysinfo(&Info) == 0) {
        _Out["RAMTotal"] = (uint64_t)Info.totalram * Info.mem_unit;
        _Out["RAMFree"] = (uint64_t)(Info.freeram + Info.bufferram) * Info.mem_unit;
    }
#elif defined(__APPLE__)
    int64_t Total = 0;
    size_t Length = sizeof(Total);
    if (sysctlbyname("hw.memsize", &Total, &Length, nullptr, 0) == 0) {
        _Out["RAMTotal"] = (uint64_t)Total;
    }
    vm_statistics64_data_t Stats;
    mach_msg_type_number_t Count = HOST_VM_INFO64_COUNT;
    mach_port_t Host = mach_host_self();
    if (host_statistics64(Host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&Stats), &Count) == KERN_SUCCESS) {
        vm_size_t PageSize = 0;
        host_page_size(Host, &PageSize);
        _Out["RAMFree"] = (uint64_t)(Stats.free_count + Stats.inactive_count + Stats.speculative_count) * PageSize;
    }
    mach_port_deallocate(mach_task_self(), Host);
#endif
    double Load[3];
    if (getloadavg(Load, 3) == 3) {
        _Out["LoadAverage"] = {Load[0], Load[1], Load[2]};
    }
}

// Size, file count and newest modification time of one item.
struct ItemStats {
    uint64_t SizeBytes = 0;
    uint64_t FileCount = 0;
    int64_t Modified = 0;
    bool Partial = false;
};

ItemStats StatItem(const fs::directory_entry& _Entry, size_t& _Budget) {
    ItemStats Stats;
    std::error_code Error;
    Stats.Modified = ToUnixSeconds(_Entry.last_write_time(Error));
    if (!_Entry.is_directory(Error)) {
        Stats.SizeBytes = _Entry.file_size(Error);
        Stats.FileCount = 1;
        if (_Budget > 0) {
            _Budget--;
        }
        return Stats;
    }
    fs::recursive_directory_iterator It(_Entry.path(), fs::directory_options::skip_permission_denied, Error);
    for (; !Error && It != fs::recursive_directory_iterator(); It.increment(Error)) {
        if (Stats.FileCount >= kMaxFilesPerItem || _Budget == 0) {
            Stats.Partial = true;
            break;
        }
        std::error_code EntryError;
        if (IsSymlink(*It)) {
            continue;
        }
        if (It->is_regular_file(EntryError)) {
            Stats.SizeBytes += It->file_size(EntryError);
            Stats.FileCount++;
            _Budget--;
            Stats.Modified = std::max(Stats.Modified, ToUnixSeconds(It->last_write_time(EntryError)));
        }
    }
    return Stats;
}

nlohmann::json DescribeItem(const std::string& _Owner, const std::string& _Category,
                            const fs::directory_entry& _Entry, size_t& _Budget) {
    std::error_code Error;
    ItemStats Stats = StatItem(_Entry, _Budget);
    nlohmann::json Item;
    Item["Owner"] = _Owner;
    Item["Category"] = _Category;
    Item["Name"] = _Entry.path().filename().string();
    Item["Path"] = _Entry.path().string();
    Item["IsDirectory"] = _Entry.is_directory(Error);
    Item["SizeBytes"] = Stats.SizeBytes;
    Item["FileCount"] = Stats.FileCount;
    Item["Modified"] = Stats.Modified;
    if (Stats.Partial) {
        Item["SizeIsPartial"] = true;
    }
    if (_Entry.is_directory(Error)) {
        nlohmann::json Children = nlohmann::json::array();
        for (const auto& Child : fs::directory_iterator(_Entry.path(), fs::directory_options::skip_permission_denied, Error)) {
            if (Children.size() >= kMaxChildren) {
                break;
            }
            if (IsSymlink(Child) || Util::Metadata::IsMetadataFile(Child.path().filename().string())) {
                continue;
            }
            Children.push_back(Child.path().filename().string());
        }
        Item["Children"] = Children;
    }
    return Item;
}

} // namespace


ManagementRPCInterface::ManagementRPCInterface(BG::Common::Logger::LoggingSystem* _Logger,
                                               Config::Config* _Config,
                                               ConcurrentUniquePtrRegistry<Simulator::Simulation>* _Simulations,
                                               Simulator::NetmorphRPCInterface* _Netmorph,
                                               API::RPCManager* _RPCManager) {
    Logger_ = _Logger;
    Config_ = _Config;
    Simulations_ = _Simulations;
    Netmorph_ = _Netmorph;
    StartedAt_ = std::chrono::system_clock::now();

    _RPCManager->AddRoute("Manage/ServerInfo",      std::bind(&ManagementRPCInterface::ServerInfo, this, std::placeholders::_1));
    _RPCManager->AddRoute("Manage/ListExperiments", std::bind(&ManagementRPCInterface::ListExperiments, this, std::placeholders::_1));
}


std::string ManagementRPCInterface::ServerInfo(std::string _JSONRequest) {
    (void)_JSONRequest;
    auto Now = std::chrono::system_clock::now();
    std::string Host = HostName();

    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["Service"] = "NES";
    Response["Hostname"] = Host;
    Response["BindHost"] = Config_->Host;
    Response["Port"] = Config_->PortNumber;
    Response["PID"] = (int64_t)getpid();
    Response["InstanceID"] = Host + ":" + std::to_string(Config_->PortNumber);
    Response["ProcessOwner"] = ProcessOwner();
    Response["StartedAt"] = std::chrono::duration_cast<std::chrono::seconds>(StartedAt_.time_since_epoch()).count();
    Response["Uptime_s"] = std::chrono::duration_cast<std::chrono::seconds>(Now - StartedAt_).count();
    Response["Version"] = VERSION;
    Response["APIVersion"] = NES_API_VERSION;
    Response["OutputBasePath"] = Util::Storage::GetOutputBasePath();
    Response["CPUCount"] = std::thread::hardware_concurrency();
    MemoryInfo(Response);

    nlohmann::json Sims = nlohmann::json::array();
    int Active = 0;
    for (size_t i = 0; i < Simulations_->size(); i++) {
        // A shared reference keeps the Simulation alive even if it is removed meanwhile.
        std::shared_ptr<Simulator::Simulation> Sim = Simulations_->get(i);
        if (Sim == nullptr || Sim->Deleting) {
            continue;
        }
        nlohmann::json S;
        S["ID"] = Sim->ID;
        S["Name"] = Sim->Name;
        S["Owner"] = Sim->OwnerUsername;
        S["T_ms"] = Sim->T_ms;
        S["IsProcessing"] = (bool)(Sim->IsProcessing || Sim->WorkRequested);
        S["IsRendering"] = (bool)Sim->IsRendering;
        S["KeepResident"] = (bool)Sim->KeepResident;
        if (Sim->IsProcessing || Sim->WorkRequested || Sim->IsRendering) {
            Active++;
        }
        Sims.push_back(S);
    }
    Response["Simulations"] = Sims;
    Response["ActiveSimulations"] = Active;
    return Response.dump();
}


std::string ManagementRPCInterface::ListExperiments(std::string _JSONRequest) {
    std::string OwnerFilter;
    try {
        nlohmann::json Request = nlohmann::json::parse(_JSONRequest);
        if (Request.contains("Owner") && Request["Owner"].is_string()) {
            OwnerFilter = Request["Owner"].get<std::string>();
        }
    } catch (const nlohmann::json::exception&) {
        nlohmann::json Error;
        Error["StatusCode"] = 2; // invalid parameters
        return Error.dump();
    }

    std::string Base = Util::Storage::GetOutputBasePath();
    nlohmann::json Response;
    Response["StatusCode"] = 0;
    Response["OutputBasePath"] = Base;
    nlohmann::json Experiments = nlohmann::json::array();
    std::set<std::string> Owners;
    size_t Budget = kMaxFilesPerRequest;
    bool Truncated = false;

    // The same walk as Storage/List (metadata files are part of their item).
    std::error_code Error;
    Util::Metadata::ForEachStoredEntry(OwnerFilter, [&](const std::string& _Owner, const std::string& _Category, const fs::directory_entry& _Entry) {
        Owners.insert(_Owner);
        if (Experiments.size() >= kMaxItems) {
            Truncated = true;
            return false;
        }
        nlohmann::json Entry = DescribeItem(_Owner, _Category, _Entry, Budget);
        if (_Category == "NetmorphOutput" && Netmorph_ != nullptr) {
            Entry["InProgress"] = Netmorph_->OutputInProgress(_Entry.path().filename().string());
        }
        // From the item's metadata, so the Manager can group by simulation.
        Util::Metadata::Kind Kind = Util::Metadata::KindFromFolder(_Category);
        std::string ID = _Entry.path().filename().string();
        if (Kind == Util::Metadata::Kind::SavedSimulation && ID.size() > 4 && ID.compare(ID.size() - 4, 4, ".NES") == 0) {
            ID = ID.substr(0, ID.size() - 4);
        }
        nlohmann::json Doc;
        if (Kind != Util::Metadata::Kind::Unknown && Util::Metadata::ValidID(ID)
            && Util::Metadata::Read(Util::Metadata::MetadataPath(Kind, _Owner, ID), Doc)) {
            Entry["HasMetadata"] = true;
            Entry["DoNotDelete"] = Doc.contains("do_not_delete") && Doc["do_not_delete"].is_object()
                && Doc["do_not_delete"].value("value", false);
            if (Doc.contains("links") && Doc["links"].is_object() && Doc["links"].contains("simulation")) {
                Entry["SimulationUUID"] = Doc["links"]["simulation"];
            }
        } else {
            Entry["HasMetadata"] = false;
        }
        Experiments.push_back(Entry);
        return true;
    }, Error);
    if (Error) {
        Logger_->Log("Manage/ListExperiments: cannot read output root '" + Base + "': " + Error.message(), 7);
    }

    Response["Owners"] = Owners;
    Response["Experiments"] = Experiments;
    Response["Truncated"] = Truncated || Budget == 0;
    return Response.dump();
}

}; // namespace Management
}; // namespace NES
}; // namespace BG
