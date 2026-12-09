#include "peer_worker.hpp"

#include "util/networking/misc.hpp"
#include "util/misc.hpp"
#include "util/networking/peer_manager.hpp"

// Unix Specification
#include <string>
#include <system_error>
#include <unistd.h>

using namespace std;

using PeerWorker = peer_to_peer::PeerManager::PeerWorker;

namespace peer_to_peer
{
    ///
    PeerWorker::PeerWorker(PeerManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, loop_rate_t work_rate, bool close_fd_on_completion) :
        manager(manager),
        peer_fd(peer_fd),
        peer_address(ip_addr_str(peer_ipv4)),
        peer_port(ntohs(peer_ipv4.sin_port)), // host byte order, so the port prints correctly
        work_rate(work_rate),
        close_fd_on_completion(close_fd_on_completion),
        completed(false),
        killswitch(),
        shutdown_reason(worker_shutdown_reason::NO_SHUTDOWN)
    {
        this -> work_thread = nullptr;
        this -> lock = new mutex();
        this -> killswitch.store(false);
    }

    ///
    void PeerWorker::start_work()
    {
        if(this -> work_thread != nullptr)
            return;

        this -> work_thread = new thread(&PeerWorker::work, this);
    }

    ///
    PeerWorker::~PeerWorker()
    {
        if(!this -> completed)
        {
            this -> signal_to_stop(worker_shutdown_reason::DESTRUCTOR);
        }
        this -> wait_for_completion();

        delete this -> lock;
    }

    ///
    bool PeerWorker::is_stopping() {
        return (
            this -> shutdown_reason != NO_SHUTDOWN ||
            this -> killswitch.load()
        ) && !this -> completed; 
    }

    ///
    bool PeerWorker::is_complete() { return this -> completed; }

    ///
    void PeerWorker::signal_to_stop(worker_shutdown_reason reason)
    {
        this -> shutdown_reason = reason;
        if(!this -> killswitch.load() && !this -> completed)
            this -> killswitch.store(true);

        // Shut the socket down so a work thread blocked in recv() wakes up and can terminate
        int peer_fd = this -> peer_fd.load();
        if(peer_fd >= 0)
            shutdown(peer_fd, SHUT_RDWR);
    }

    ///
    void PeerWorker::wait_for_completion()
    {
        wait_and_dispose_thread(this -> work_thread);
        this -> killswitch.store(false);
        this -> completed = true;
    }

    ///
    void PeerWorker::work()
    {
        if(this -> init_worker())
        {
            char message_buffer[MAX_MESSAGE_BUFFER_SIZE];
            while(!(this -> killswitch.load()))
            {
                fill_n(message_buffer, MAX_MESSAGE_BUFFER_SIZE, '\0');
                int recvBytes = recv(this -> peer_fd, message_buffer, sizeof(message_buffer)-1, 0);
                bool continue_work = false;

                if (recvBytes == 0)
                {
                    continue_work = this -> handle_no_message();
                    if(!continue_work)
                        this -> shutdown_reason = worker_shutdown_reason::SELF_NO_MESSAGE;
                }
                else if(recvBytes > 0)
                {
                    continue_work = this -> handle_received_message(message_buffer, recvBytes);
                    if(!continue_work)
                        this -> shutdown_reason = worker_shutdown_reason::SELF_HANDLED_MESSAGE;
                }
                else
                {
                    int error_code = errno;
                    this -> handle_reception_error(error_code);
                    this -> shutdown_reason = worker_shutdown_reason::SELF_RECEPTION_ERROR;
                    _debug_print("Stopping peer worker.");
                    break;
                }

                if(!continue_work)
                {
                    _debug_print("Stopping peer worker.");
                    break;
                }

                // The work rate limits how often the worker polls its peer's messages
                this_thread::sleep_for(this -> work_rate);
            }
        }
        else
        {
            this -> shutdown_reason = worker_shutdown_reason::SELF_CANCELLED;    
        }

        this -> handle_shutdown();
        if(this -> close_fd_on_completion)
        {
            // Close peer connection before end of thread
            int peer_fd = this -> peer_fd.load();
            if(peer_fd != -1)
            {
                shutdown(peer_fd, SHUT_RDWR);
                this -> peer_fd.store(-1);
            }
        }

        this -> completed = true;
    }

    ///
    int PeerWorker::get_peer_socket_fd() { return this -> peer_fd.load(); }

    ///
    bool PeerWorker::killswitch_activated() { return this -> killswitch.load(); }

    ///
    bool PeerWorker::init_worker()
    {
        _debug_print("Initializing worker assigned to peer " + this -> peer_address + ".");
        return true;
    }

    ///
    bool PeerWorker::handle_received_message(const char* message_buffer, size_t message_len)
    {
        _debug_print("Received " + to_string(message_len) + " bytes from peer " + this -> peer_address + ".");
        return true;
    }

    ///
    bool PeerWorker::handle_no_message()
    {
        _debug_print("Received no bytes from peer " + this -> peer_address + "."); 
        return false;
    }

    ///
    void PeerWorker::handle_reception_error(int error_code)
    {
        if((errc)error_code == errc::not_a_socket)
        {
            _debug_print("Socket of peer " + this -> peer_address + " '" + to_string(this -> peer_fd) + "' is invalid.");
            return;
        }

        _debug_print("An error occurred when attempting to receive a message from peer " + this -> peer_address + ". Error code is " + to_string(error_code) + ".");
    }

    ///
    void PeerWorker::handle_shutdown()
    {
        _debug_print("Peer worker for peer " + this -> peer_address + " is shutting down.");
    }
}