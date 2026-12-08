//=================================//
// This file is part of BrainGenix //
//=================================//


// Standard Libraries (BG convention: use <> instead of "")
#include <thread>

// Third-Party Libraries (BG convention: use <> instead of "")
#include <rpc/rpc_error.h>

// Internal Libraries (BG convention: use <> instead of "")

#include <RPC/SafeClient.h>

#include <RPC/RPCHandlerHelper.h>
#include <RPC/APIStatusCode.h>

#include <Version.h>


namespace BG {


std::shared_ptr<::rpc::client> SafeClient::GetClient() {
    std::lock_guard<std::mutex> Lock(Mtx_);
    return Client_;
}

bool SafeClient::RunVersionCheck() {

    std::shared_ptr<::rpc::client> Client = GetClient();
    if (Client == nullptr) {
        return false;
    }

    std::string Version = "undefined";
    bool Status = MakeJSONQuery("GetAPIVersion", &Version, true);

    ::rpc::client::connection_state RPCStatus = Client->get_connection_state();
    if (RPCStatus != ::rpc::client::connection_state::connected) {
        if (LastState_ || !FailureLogged_) {
            Logger_->Log("Unable to connect to RPC Service (will keep retrying; logged again once it is reached)", 3);
        }
        LastState_ = false;
        return false;
    }
    if (!LastState_) {
        Logger_->Log("NES RPC Connection SERVICE_HEALTHY", 1);
        LastState_ = true;
        FailureLogged_ = false;
    }

    if (!Status) {
        Logger_->Log("Failed To Get RPC Service API Version String", 1);
        return false;
    }

    if (Version != NES_API_VERSION) {
        Logger_->Log("Client/Server Version Mismatch! This might make stuff break. Server " + Version + " Client " + NES_API_VERSION, 9);
        return false;
    }
    return true;


}

bool SafeClient::Connect() {
    IsHealthy_ = false;

    std::string NESHost;
    int NESPort;
    int NESTimeout_ms;
    {
        std::lock_guard<std::mutex> Lock(Mtx_);
        NESHost = RPCHost_;
        NESPort = RPCPort_;
        NESTimeout_ms = RPCTimeout_ms;
    }

    // Log the connection details once per failure episode, not on every retry.
    bool Verbose = !FailureLogged_;
    if (Verbose) {
        Logger_->Log("Connecting to RPC Service on port: " + std::to_string(NESPort), 1);
        Logger_->Log("Connecting to RPC Service on host: " + NESHost, 1);
        Logger_->Log("Connecting to RPC Service with timeout_ms of: " + std::to_string(NESTimeout_ms), 1);
    }

    std::shared_ptr<::rpc::client> NewClient;
    try {
        NewClient = std::make_shared<::rpc::client>(NESHost.c_str(), NESPort);
    } catch (std::system_error& e) {
        if (Verbose) {
            Logger_->Log("Cannot find RPC Service host (authoritative)", 9);
        }
        FailureLogged_ = true;
        return false;
    }
    NewClient->set_timeout(NESTimeout_ms);
    {
        std::lock_guard<std::mutex> Lock(Mtx_);
        Client_ = NewClient; // The old client is freed once no query uses it any more.
    }

    bool Status = RunVersionCheck();
    if (Status) {
        IsHealthy_ = true;
        FailureLogged_ = false;
    } else {
        FailureLogged_ = true;
    }
    return Status;

}


SafeClient::SafeClient(BG::Common::Logger::LoggingSystem* _Logger) {

    Logger_ = _Logger;
    RequestExit_ = false;
    ClientManager_ = std::thread(&SafeClient::RPCManagerThread, this);

}

SafeClient::~SafeClient() {
    RequestExit_ = true;
    ClientManager_.join();
}

bool SafeClient::SetTimeout(int _Timeout_ms) {
    std::lock_guard<std::mutex> Lock(Mtx_);
    RPCTimeout_ms = _Timeout_ms;
    return true;
}
bool SafeClient::SetHostPort(std::string _Host, int _Port) {
    std::lock_guard<std::mutex> Lock(Mtx_);
    RPCHost_ = _Host;
    RPCPort_ = _Port;
    return true;
}

void SafeClient::Reconnect() {
    IsHealthy_ = false;
}

bool SafeClient::MakeJSONQuery(std::string _Route, std::string* _Result, bool _ForceQuery) {
    if (!_ForceQuery && !IsHealthy_) {
        return false;
    }
    std::shared_ptr<::rpc::client> Client = GetClient();
    if (!Client) {
        return false;
    }
    try {
        (*_Result) = Client->call(_Route.c_str()).as<std::string>();
    } catch (::rpc::timeout& e) {
        Logger_->Log("RPC Connection Timed Out", 3);
        return false;
    } catch (::rpc::rpc_error& e) {
        Logger_->Log("RPC Remote Returned Error", 3);
        return false;
    } catch (std::system_error& e) {
        Logger_->Log("Cannot Cannot Talk To RPC Host", 3);
        return false;
    }
    return true;
}


bool SafeClient::MakeJSONQuery(std::string _Route, std::string _Query, std::string* _Result, bool _ForceQuery) {
    if (!_ForceQuery && !IsHealthy_) {
        return false;
    }
    std::shared_ptr<::rpc::client> Client = GetClient();
    if (!Client) {
        return false;
    }
    try {
        (*_Result) = Client->call(_Route.c_str(), _Query).as<std::string>();
    } catch (::rpc::timeout& e) {
        Logger_->Log("API Connection timed out!",3);
        return false;
    } catch (::rpc::rpc_error& e) {
        Logger_->Log("API remote returned RPC error",3);
        return false;
    } catch (std::system_error& e) {
        Logger_->Log("Cannot talk to RPC Service host",3);
        return false;
    }
    return true;
}


void SafeClient::RPCManagerThread() {

    // Wait until SetCallback has given us a host, or we are asked to exit
    // (without that check the destructor hung if SetCallback never came).
    while (!RequestExit_) {
        {
            std::lock_guard<std::mutex> Lock(Mtx_);
            if (!RPCHost_.empty()) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }


    // Enter loop
    while (!RequestExit_) {

        // Catch-all: an exception escaping this thread would terminate NES.
        try {
            // Check Version
            bool IsHealthy = RunVersionCheck();

            // If not healthy, re-establish connection. Failures are logged once
            // per episode (Connect/RunVersionCheck), not every half second.
            if (!IsHealthy) {
                bool WasLogged = FailureLogged_;
                if (!Connect() && !WasLogged) {
                    Logger_->Log("Failed To Reconnect To RPC Service (Connect() returned false)", 3);
                }
            }
        } catch (const std::exception& e) {
            Logger_->Log(std::string("API callback client error: ") + e.what(), 3);
        } catch (...) {
            Logger_->Log("API callback client error (unknown exception)", 3);
        }

        // Wait before polling again
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

}; // Close Namespace BG