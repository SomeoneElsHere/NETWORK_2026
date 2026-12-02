#include "tracker/config.hpp"
#include "util/commands.hpp"
#include "util/misc.hpp"
#include "util/networking.hpp"
#include "util/peer_manager.hpp"
#include "util/peer_worker.hpp"
#include "tracker.hpp"
#include "tracker_worker.hpp"

// C++ Standard Library
#include <cerrno>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <netinet/in.h>
#include <string>

// Unix Specification
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

using namespace std;
using namespace std::filesystem;

using namespace peer_to_peer;
using namespace peer_to_peer::tracker;

namespace peer_to_peer
{
    ///
    TrackerPeerManager::TrackerPeerManager(const TrackerServerConfig& tracker_config) :
        PeerManager(),
        shared_directory(tracker_config.shared_directory)
    {
        
    }

    ///
    PeerWorker* TrackerPeerManager::create_new_worker(int peer_fd, sockaddr_in peer_ipv4)
    {
        return new TrackerWorker(
            this -> shared_directory,
            peer_fd,
            peer_ipv4,
            true
        );
    }

    ///
    Tracker::Tracker() :
        tracker_addr(sockaddr_in())
    {
        this -> tracker_config = TrackerServerConfig{
            TRACKER_PORT,
            "shared/"
        };
    }

    ///
    Tracker::Tracker(TrackerServerConfig trackerConfig) :
        tracker_addr(sockaddr_in())
    {
        this -> tracker_config = trackerConfig;
    }

    ///
    Tracker::~Tracker()
    {
        this -> close_server();

        if(this -> peer_manager != nullptr)
        {
            delete this -> peer_manager;
            this -> peer_manager = nullptr;
        }
    }

    ///
    bool Tracker::is_listening()
    {
        return this -> peer_manager != nullptr ? this -> peer_manager -> is_listening()
                                               : false;
    }

    ///
    bool Tracker::try_init()
    {
        // Shared directory must exist
        if(exists(this -> tracker_config.shared_directory))
        {
            if(!is_directory(this -> tracker_config.shared_directory))
            {
                _debug_print("An entry for '"+ this -> tracker_config.shared_directory +"' exists, but it is not a directory.");
                return false;
            }
        }
        else {
            _debug_print("'" + this -> tracker_config.shared_directory + "' does not exist. Attempting to create it...");
            if(!create_directory(this -> tracker_config.shared_directory))
            {
                _debug_print("Failed to create directory.");
                return false;
            }
        }

        // Initialize peer manager
        this -> peer_manager = new TrackerPeerManager(this -> tracker_config);

        return true;
    }

    ///
    bool Tracker::try_listen_for_peers(LISTEN_ERROR_HANDLER on_error)
    {
        if(this -> peer_manager == nullptr)
            return false;

        if(!this -> peer_manager -> try_listen_for_peers(this -> tracker_config.port, on_error))
            return false;

        return true;
    }

    ///
    void Tracker::close_server()
    {
        if(this -> peer_manager == nullptr)
            return;

        _debug_print("Closing tracker server...");
        
        delete this -> peer_manager;
        this -> peer_manager = nullptr;

        _debug_print("Tracking server closed.");
    }
}