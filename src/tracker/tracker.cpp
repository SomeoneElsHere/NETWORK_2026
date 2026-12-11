#include "tracker.hpp"

#include "tracker/config.hpp"
#include "tracker/tracker_worker.hpp"
#include "util/core.hpp"
#include "util/networking/misc.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/misc.hpp"

// C++ Standard Library
#include <netinet/in.h>
#include <optional>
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
    {}

    ///
    TrackerPeerManager::PeerWorker* TrackerPeerManager::create_new_worker(int peer_fd, sockaddr_in peer_ipv4, optional<void*> _)
    {
        return new TrackerPeerManager::TrackerWorker(
            this,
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
        checked_delete(this -> peer_manager);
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
        

        // Initialize peer manager
        this -> peer_manager = new TrackerPeerManager(this -> tracker_config);
        this -> peer_manager -> start_managing();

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
        checked_delete(this -> peer_manager);
        _debug_print("Tracking server closed.");
    }
}