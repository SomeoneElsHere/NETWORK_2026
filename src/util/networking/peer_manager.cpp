#include "peer_manager.hpp"
#include "peer_worker.hpp"

#include "util/networking/misc.hpp"
#include "util/misc.hpp"

// C++ Standard Library
#include <cstdint>
#include <mutex>

// Unix Specification
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/types.h>
#include <unistd.h>

using namespace std;

namespace peer_to_peer
{
    ///
    PeerManager::PeerManager() :
        listen_port(0),
        listen_sockfd(-1),
        ip_index_mappings(map<string, int>()),
        next_peer_index(atomic<int>(0)),
        peer_listener(nullptr),
        killswitch(atomic<bool>(false)),
        listen_killswitch(atomic<bool>(false)),
        max_peer_count(DEFAULT_MAX_PEER_COUNT),
        peer_manage_rate(DEFAULT_PEER_MANAGE_DELAY)
    {
        this -> connected_peers = new optional<peer_connection>[DEFAULT_MAX_PEER_COUNT];
        this -> peer_connection_manager = new thread(&PeerManager::manage_peer_connections, this);
    }

    ///
    PeerManager::PeerManager(size_t max_peer_count, loop_rate_t peer_manage_rate) :
        listen_port(0),
        listen_sockfd(-1),
        ip_index_mappings(map<string, int>()),
        next_peer_index(atomic<int>(0)),
        peer_listener(nullptr),
        killswitch(atomic<bool>(false)),
        listen_killswitch(atomic<bool>(false)),
        max_peer_count(max_peer_count),
        peer_manage_rate(peer_manage_rate)
    {
        this -> connected_peers = new optional<peer_connection>[max_peer_count];
        this -> peer_connection_manager = new thread(&PeerManager::manage_peer_connections, this);
    }

    ///
    PeerManager::~PeerManager()
    {
        this -> killswitch.store(true);

        if(this -> peer_listener != nullptr)
            this -> stop_listening();

        // Signal every remaining worker to stop; shutting down their sockets
        // wakes any worker blocked in recv() so it can terminate promptly
        this -> connection_mutex.lock();
        for(size_t i = 0; i < this -> max_peer_count; i ++)
        {
            if(this -> connected_peers[i].has_value())
                this -> connected_peers[i] -> worker -> signal_to_stop(worker_shutdown_reason::MANAGER_GLOBAL);
        }
        this -> connection_mutex.unlock();

        // Wait for all peer connections to be terminated before destroying the management thread
        wait_and_dispose_thread(this -> peer_connection_manager);

        // Dispose of any workers that completed during the shutdown above
        for(size_t i = 0; i < this -> max_peer_count; i ++)
        {
            if(this -> connected_peers[i].has_value())
            {
                PeerWorker* worker = this -> connected_peers[i] -> worker;
                worker -> wait_for_completion();
                delete worker;
                this -> connected_peers[i] = nullopt;
            }
        }
        delete[] this -> connected_peers;
    }

    ///
    void PeerManager::manage_peer_connections()
    {
        _debug_print("Peer management thread activated.");

        bool foundActiveConnection = true;

        // Ensure that no more active connections need to be handled before shutting this thread off
        while(!(this -> killswitch.load()) || foundActiveConnection)
        {
            this_thread::sleep_for(this -> peer_manage_rate);

            foundActiveConnection = false;
            for(int i = 0; i < this -> max_peer_count; i ++)
            {
                if(connected_peers[i].has_value())
                {
                    foundActiveConnection = true;

                    peer_connection connection = connected_peers[i].value();
                    PeerWorker* peer_worker = connection.worker;

                    if(this -> killswitch.load() && !peer_worker -> is_stopping())
                        peer_worker -> signal_to_stop(worker_shutdown_reason::MANAGER_GLOBAL);

                    if(peer_worker -> is_complete())
                    {
                        // Guard against main thread/peer threads manipulating peer slots/data
                        this -> connection_mutex.lock();
                        
                        ip_index_mappings.erase(peer_worker -> peer_address);

                        // Delete peer connection data and free slot
                        // Use mutex to prevent access from main thread
                        
                        _debug_print("Clearing peer data for slot " + to_string(i) + ".");
                        delete peer_worker;
                        peer_worker = nullptr;
                        connected_peers[i] = nullopt;

                        // Update next peer slot if a lower one is available
                        if(next_peer_index.load() > i)
                            next_peer_index.store(i);

                        this -> connection_mutex.unlock();
                    }
                }
                else
                {
                    // Update next peer slot if a lower one is available
                    if(next_peer_index.load() > i)
                        next_peer_index.store(i);
                }
            }
        }

        _debug_print("Peer management thread ended.");
    }

    ///
    bool PeerManager::try_open_listen_socket(uint16_t listen_port)
    {
        if(this -> listen_sockfd >= 0)
            return true;

        _debug_print("Attempting to open peer manager listening socket...");

        /* Adapted from SomeoneElsHere's tracker.cpp */

        addrinfo* addrList = make_connection_list(listen_port); 

        for(addrinfo* addr = addrList; addr; addr = addr->ai_next)
        {
            // try the socket
            this -> listen_sockfd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
            if(this -> listen_sockfd < 0) continue;
        
            // get around the "bind address already in use"
            int optval = 1;
            int sockoptsuccess = setsockopt(this -> listen_sockfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));
            if(sockoptsuccess < 0)
            {
                _debug_print("An error occurred while opening a socket for this peer manager: " + to_string(errno));
                return false;
            }
            //setsockopt(this -> tracker_socket_fd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval));

            // try the bind
            int bind_status = bind(this -> listen_sockfd, addr->ai_addr, addr->ai_addrlen);
            if (bind_status >= 0) // success, save and stop going through the list
            {
                _debug_print("Successfully open peer manager listening socket.");
                freeaddrinfo(addrList);
                this -> listen_port = listen_port;
                return true;
            }
            close(this -> listen_sockfd); // failure, clean the socket and continue
        } // end for(...)

        if(addrList != nullptr)
            freeaddrinfo(addrList);
        this -> listen_sockfd = -1;
        _debug_print("Failed to find a suitable peer manager listening socket.");
        return false;
    }

    ///
    void PeerManager::listen_for_peers(LISTEN_ERROR_HANDLER on_error, loop_rate_t listen_rate)
    {
        int p = listen(this -> listen_sockfd, 16); // listen for a queue of pending clients (peers may connect in bursts)
        if (p == -1)
        {
            if(on_error != nullptr)
                on_error(errno, true);
            return;
        }

        _debug_print("Listening for peers...");
        while(!(this -> listen_killswitch.load()))
        {
            /* Adapted from SomeoneElsHere's tracker.cpp */
            this_thread::sleep_for(listen_rate);

            // Max peer connection count has been hit, wait until a slot frees up to continue accepting connections
            if(this -> next_peer_index.load() == this -> max_peer_count)
                continue;

            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(this -> listen_sockfd, &fds);

            //timeout (needed or select will stall)
            struct timeval tm;
            tm.tv_usec = 100;
            tm.tv_sec = 0;

            int sel = select(this -> listen_sockfd + 1,&fds, NULL,NULL,&tm); //put timeout in final para
            if(sel <= 0)
            {
                continue;
            }

            //in_addr addr;
            //addr.s_addr = INADDR_ANY;
            //
            //sockaddr_client.sin_family = AF_INET;
            //sockaddr_client.sin_addr = addr;
            //sockaddr_client.sin_port = this -> listen_port;
            
            sockaddr_in sockaddr_client{}; // the accepted peer's address is stored here by accept()
            int errcode = 0;
            _debug_print("Received peer connection attempt!");
            if(this -> try_open_peer_connection(sockaddr_client, &errcode))
            {
                continue;
            }

            // Interrupted accepts (e.g. by an arriving signal) are not real errors
            if(errcode == EINTR || errcode == EAGAIN || errcode == EWOULDBLOCK)
                continue;

            if(on_error != nullptr)
                on_error(errcode, false);
        }

        // Killswitch activated; no need to continue listening
        _debug_print("Stopped listening for peers.");
    }

    ///
    bool PeerManager::try_listen_for_peers(uint16_t listen_port, LISTEN_ERROR_HANDLER on_error)
        { return this -> try_listen_for_peers(listen_port, on_error, DEFAULT_PEER_LISTEN_DELAY); }

    ///
    bool PeerManager::try_listen_for_peers(uint16_t listen_port, LISTEN_ERROR_HANDLER on_error, loop_rate_t listen_rate)
    {
        if(!(this -> try_open_listen_socket(listen_port)))
            return false;

        if(this -> peer_listener != nullptr)
        {
            _debug_print("Peer listener is already running.");
            return false;
        }

        this -> peer_listener = new thread(&PeerManager::listen_for_peers, this, on_error, listen_rate);
        return true;
    }

    ///
    bool PeerManager::is_listening() { return this -> peer_listener != nullptr; }

    ///
    bool PeerManager::try_open_peer_connection(sockaddr_in peer_ipv4, int* error_code)
    {
        if(this -> next_peer_index.load() == this -> max_peer_count)
            return false;

        socklen_t sockklen = sizeof(peer_ipv4); // must be the size of the address storage so accept() can fill it fully

        int peer_fd = accept(
            this -> listen_sockfd,
            (struct sockaddr*)&peer_ipv4,
            &sockklen
        ); // accept any addr
        
        if(fails_with_errno(peer_fd < 0, error_code))
            return false;    

        this -> connection_mutex.lock();
        if(this -> next_peer_index.load() >= this -> max_peer_count)
        {
            this -> connection_mutex.unlock();
            shutdown(peer_fd, SHUT_RDWR);
            return false;
        }

        int peer_index = next_peer_index.load();
        PeerWorker* peer_worker = this -> create_new_worker(peer_fd, peer_ipv4);
        if(peer_worker == nullptr)
        {
            this -> connection_mutex.unlock();
            shutdown(peer_fd, SHUT_RDWR);
            return false;
        }

        optional<peer_connection> new_connection = peer_connection{
            peer_worker,
            peer_index
        };

        if(this -> ip_index_mappings.find(peer_worker -> peer_address) == ip_index_mappings.end()) //does the IP already exist?
        {
            ip_index_mappings[peer_worker -> peer_address] = peer_index; //if not, create new lookup for the IP (maps to the peer's slot index)
        }

        this -> connected_peers[peer_index] = new_connection;
        
        new_connection -> DEBUG_peerarray_index = peer_index;
        _debug_print("Opened peer connection on slot " + to_string(peer_index) + ".");

        // Find the next available slot for a peer connection (bounded so the slots array is never overrun)
        do
        {
            peer_index ++;
        }
        while(peer_index < (int)this -> max_peer_count && this -> connected_peers[peer_index].has_value());
        this -> next_peer_index.store(peer_index);

        this -> connection_mutex.unlock();
        return true;
    }

    ///
    void PeerManager::close_peer_connection(sockaddr_in peer_ipv4)
    {
        // Signal the peer's worker to stop; the peer connection management
        // thread is the single place where workers are disposed of
        this -> connection_mutex.lock();

        auto peer_index_it = this -> ip_index_mappings.find(ip_addr_str(peer_ipv4));
        if(peer_index_it == ip_index_mappings.end())
        {
            this -> connection_mutex.unlock();
            return;
        }
        int peer_index = peer_index_it -> second;

        optional<peer_connection>& connection = this -> connected_peers[peer_index];
        if(!connection.has_value())
        {
            this -> connection_mutex.unlock();
            return;
        }

        PeerWorker* peer_worker = connection -> worker;
        this -> connection_mutex.unlock();

        peer_worker -> signal_to_stop(worker_shutdown_reason::MANAGER_MANUAL);
    }

    ///
    void PeerManager::stop_listening()
    {
        if(this -> listen_sockfd < 0)
            return;

        _debug_print("Closing listening thread...");
        this -> listen_killswitch.store(true);
            
        // Wait for peer listening thread to close
        wait_and_dispose_thread(this -> peer_listener);

        close(this -> listen_sockfd);
        this -> listen_sockfd = -1;
        this -> listen_port = 0;

        this -> listen_killswitch.store(false);
        _debug_print("Listening thread closed.");
    }

    ///
    PeerManager::PeerWorker* PeerManager::create_new_worker(int peer_fd, sockaddr_in peer_ipv4)
    {
        return nullptr;
    }
}