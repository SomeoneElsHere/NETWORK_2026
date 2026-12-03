#include "peer_worker.hpp"

#include "util/networking/misc.hpp"
#include "util/misc.hpp"

// Unix Specification
#include <optional>
#include <string>
#include <system_error>
#include <unistd.h>

using namespace std;

namespace peer_to_peer
{
    ///
    PeerWorker::PeerWorker(int peer_fd, const sockaddr_in& peer_ipv4, loop_rate_t work_rate, bool close_fd_on_completion) :
        peer_fd(peer_fd),
        peer_address(ip_addr_str(peer_ipv4)),
        peer_port(peer_ipv4.sin_port),
        work_rate(work_rate),
        close_fd_on_completion(close_fd_on_completion),
        completed(false),
        killswitch()
    {
        this -> work_thread = new thread(&PeerWorker::work, this);
        this -> work_thread -> detach();
        
        this -> lock = new mutex();
        this -> killswitch.store(false);
    }

    ///
    PeerWorker::~PeerWorker()
    {
        if(!this -> completed)
        {
            this -> signal_to_stop();
        }
        this -> wait_for_completion();

        delete this -> lock;
    }

    ///
    bool PeerWorker::is_complete() { return this -> completed; }

    ///
    void PeerWorker::signal_to_stop()
    {
        //int peer_fd = this -> peer_fd.load();
        //if(peer_fd != -1)
        //{
        //    if(shutdown(peer_fd, SHUT_RD) == 0)
        //        this -> peer_fd.store(-1);
        //}
        
        if(!this -> killswitch.load() && !this -> completed)
            this -> killswitch.store(true);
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
        char message_buffer[MAX_MESSAGE_BUFFER_SIZE];
        while(!(this -> killswitch.load()))
        {
            this_thread::sleep_for(this -> work_rate);

            fill_n(message_buffer, MAX_MESSAGE_BUFFER_SIZE, '\0');
            int recvBytes = recv(this -> peer_fd, message_buffer, sizeof(message_buffer)-1, 0);
            bool continue_work = false;
            
            if (recvBytes == 0)
            {
                continue_work = this -> handle_no_message();
            }
            else if(recvBytes > 0)
            {
                continue_work = this -> handle_received_message(message_buffer, recvBytes);
            }
            else
            {
                int error_code = errno;
                this -> handle_reception_error(error_code);
                _debug_print("Stopping peer worker.");
                break;
            }
            
            if(!continue_work)
            {
                _debug_print("Stopping peer worker.");
                break;
            }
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