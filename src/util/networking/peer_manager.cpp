#include "peer_manager.hpp"
#include "peer_worker.hpp"

#include "util/networking/misc.hpp"
#include "util/core.hpp"
#include "util/misc.hpp"

// C++ Standard Library
#include <cstdint>
#include <mutex>

// Unix Specification
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

using namespace std;

namespace peer_to_peer
{
    ///
    PeerManager::PeerManager() :
        listen_port(0),
        listen_sockfd(-1),
        addr_index_mappings(map<peer_identity, int>()),
        next_peer_index(atomic<int>(0)),
        peer_connection_manager(nullptr),
        peer_listener(nullptr),
        killswitch(atomic<bool>(false)),
        listen_killswitch(atomic<bool>(false)),
        max_peer_count(DEFAULT_MAX_PEER_COUNT),
        peer_manage_rate(DEFAULT_PEER_MANAGE_DELAY)
    {
        this -> connected_peers = new optional<peer_connection>[DEFAULT_MAX_PEER_COUNT];
    }

    ///
    PeerManager::PeerManager(size_t max_peer_count, loop_rate_t peer_manage_rate) :
        listen_port(0),
        listen_sockfd(-1),
        addr_index_mappings(map<peer_identity, int>()),
        next_peer_index(atomic<int>(0)),
        peer_connection_manager(nullptr),
        peer_listener(nullptr),
        killswitch(atomic<bool>(false)),
        listen_killswitch(atomic<bool>(false)),
        max_peer_count(max_peer_count),
        peer_manage_rate(peer_manage_rate)
    {
        this -> connected_peers = new optional<peer_connection>[max_peer_count];
    }

    ///
    PeerManager::~PeerManager()
    {
        this -> killswitch.store(true);

        if(this -> peer_listener != nullptr)
            this -> stop_listening();

        // Wait for all peer connections to be terminated before destroying the management thread
        wait_and_dispose_thread(this -> peer_connection_manager);

        this -> killswitch.store(false);

        delete[] this -> connected_peers;
    }

    ///
    void PeerManager::start_managing()
    {
        if(this -> peer_connection_manager == nullptr)
            this -> peer_connection_manager = new thread(&PeerManager::manage_peer_connections, this);
    }

    ///
    void PeerManager::manage_peer_connections()
    {
        _debug_print("Peer management thread activated.");

        mutex guardian;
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
                        guardian.lock();
                        
                        addr_index_mappings.erase(connection.address);

                        // Delete peer connection data and free slot
                        // Use mutex to prevent access from main thread
                        
                        _debug_print("Clearing peer data for slot " + to_string(i) + ".");
                        delete peer_worker;
                        peer_worker = nullptr;
                        connected_peers[i] = nullopt;

                        // Update next peer slot if a lower one is available
                        if(next_peer_index.load() > i)
                            next_peer_index.store(i);

                        guardian.unlock();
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

        for(addrinfo* addr = addrList; addr; addr = addrList->ai_next)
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

        this -> listen_sockfd = -1;
        _debug_print("Failed to find a suitable peer manager listening socket.");
        return false;
    }

    ///
    void PeerManager::listen_for_peers(LISTEN_ERROR_HANDLER on_error, loop_rate_t listen_rate)
    {
        int p = listen(this -> listen_sockfd, 5); // listen for max 5 clients in que. This prepares the FD to accept after connect from peer
        if (p == -1)
        {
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
            
            peer_identity peer_id{
                INADDR_ANY,
                this -> listen_port
            };
            //where the addr of an IP from a client is stored

            int errcode = 0;
            _debug_print("Received peer connection attempt from " + peer_id.as_string() + "!");
            if(this -> try_open_peer_connection(peer_id.as_socket_address(), &errcode, true))
            {
                continue;
            }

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
        this -> peer_listener -> detach();
        return true;
    }

    ///
    bool PeerManager::is_listening() { return this -> peer_listener != nullptr; }

    ///
    op_result PeerManager::try_open_peer_connection(sockaddr_in peer_ipv4, optional<void*> data, bool use_accept)
    {
        if(this -> next_peer_index.load() == this -> max_peer_count)
            return op_result::failure_no_error;

        sockaddr* addr = (struct sockaddr*)&peer_ipv4;
        socklen_t sockklen = sizeof(*addr);

        int peer_fd = 0;
        op_result result;
        if(use_accept)
        {
            peer_fd = accept(
                this -> listen_sockfd,
                addr,
                &sockklen
            ); // accept any addr

            result = op_result::from_boolean(peer_fd != -1);
            if(!result)
                return result;
        }
        else
        {
            peer_fd = socket(
                AF_INET,
                SOCK_STREAM,
                0
            );
            result = op_result::from_boolean(peer_fd != -1);
            if(!result)
                return result;

            result = op_result::from_returned_int(connect(
                peer_fd,
                addr,
                sockklen
            ));
            if(!result)
            {
                close(peer_fd);
                return result;
            }
        }

        mutex slot_guard;
        slot_guard.lock();
        int peer_index = next_peer_index.load();
        PeerWorker* peer_worker = this -> create_new_worker(peer_fd, peer_ipv4, data);
        if(peer_worker == nullptr)
        {
            slot_guard.unlock();
            shutdown(peer_fd, SHUT_RDWR);
            return op_result::failure_no_error;
        }

        peer_worker -> start_working();
        optional<peer_connection> new_connection = peer_connection{
            peer_worker,
            peer_worker -> peer_id,
            peer_index
        };

        if(this -> addr_index_mappings.find(peer_worker -> peer_id) == addr_index_mappings.end()) //does the IP already exist?
        {
            addr_index_mappings[peer_worker -> peer_id] = peer_fd; //if not, create new handle for IP
        }

        this -> connected_peers[peer_index] = new_connection;
        
        new_connection -> DEBUG_peerarray_index = peer_index;
        _debug_print("Opened peer connection on slot " + to_string(peer_index) + ".");

        // Find the next available slot for a peer connection
        do
        {
            peer_index ++;
        }
        while(this -> connected_peers[peer_index].has_value());
        this -> next_peer_index.store(peer_index);

        slot_guard.unlock();
        return op_result::success;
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
    void PeerManager::close_peer_connection(sockaddr_in peer_ipv4)
    {
        // Guard against other threads manipulating peer slots/data
        mutex guardian;
        guardian.lock();

        peer_identity addr(peer_ipv4);

        auto peer_index_it = this -> addr_index_mappings.find(addr);
        if(peer_index_it == addr_index_mappings.end())
        {
            guardian.unlock();
            return;
        }
        int peer_index = peer_index_it -> second;

        optional<peer_connection>& connection = this -> connected_peers[peer_index];
        if(!connection.has_value())
        {
            guardian.unlock();
            return;
        }

        PeerWorker* peer_worker = connection -> worker;

        peer_worker -> signal_to_stop(worker_shutdown_reason::MANAGER_MANUAL);
        peer_worker -> wait_for_completion();

        addr_index_mappings.erase(addr);

        // Delete peer connection data and free slot
        
        _debug_print("Clearing peer data for slot " + to_string(peer_index) + ".");
        delete peer_worker;
        peer_worker = nullptr;
        connected_peers[peer_index] = nullopt;

        // Update next peer slot if a lower one is available
        if(next_peer_index.load() > peer_index)
            next_peer_index.store(peer_index);

        guardian.unlock();
    }

    ///
    int PeerManager::get_worker_count()
    {
        return this -> addr_index_mappings.size();
    }

    ///
    PeerManager::PeerWorker* PeerManager::create_new_worker(int peer_fd, sockaddr_in peer_ipv4, optional<void*> data)
    {
        return nullptr;
    }
}