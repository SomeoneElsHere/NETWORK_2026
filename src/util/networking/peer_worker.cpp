#include "peer_worker.hpp"

#include "util/networking/misc.hpp"
#include "util/misc.hpp"
#include "util/networking/peer_manager.hpp"

// C++ Standard Library
#include <string>
#include <system_error>

// Unix Specification
#include <unistd.h>

using namespace std;

using PeerWorker = peer_to_peer::PeerManager::PeerWorker;

namespace peer_to_peer
{
    ///
    PeerWorker::PeerWorker(PeerManager* manager, int peer_fd, const peer_identity& peer_id, loop_rate_t work_rate, bool close_fd_on_completion, size_t message_buffer_size) :
        manager(manager),
        peer_fd(peer_fd),
        work_thread(nullptr),
        peer_id(peer_id),
        work_rate(work_rate),
        close_fd_on_completion(close_fd_on_completion),
        completed(false),
        killswitch(),
        message_buffer_size(message_buffer_size),
        shutdown_reason(worker_shutdown_reason::NO_SHUTDOWN),
        error_code(0)
    {
        this -> lock = new mutex();
        this -> killswitch.store(false);

        this -> message_buffer = message_buffer_size > 0 ? new char[message_buffer_size] : nullptr;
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

        if(this -> message_buffer != nullptr)
            delete[] this -> message_buffer;
    }

    ///
    void PeerWorker::start_working()
    {
        if(this -> work_thread == nullptr)
        {
            this -> work_thread = new thread(&PeerWorker::work, this);
            this -> work_thread -> detach();
        }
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
            while(!(this -> killswitch.load()))
            {
                this_thread::sleep_for(this -> work_rate);

                if(!this -> work_iterate())
                {
                    _debug_print("Stopping peer worker.");
                    break;
                }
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
        _debug_print("Initializing worker assigned to peer " + this -> peer_id.as_string() + ".");
        return true;
    }

    ///
    bool PeerWorker::work_iterate()
    {
        bool continue_work = false;
        if(this -> message_buffer == nullptr)
        {
            this -> shutdown_reason = worker_shutdown_reason::SELF;
            return false;
        }

        this -> lock -> lock();
        fill_n(this -> message_buffer, this -> message_buffer_size, '\0');
        int recvBytes = recv(this -> peer_fd, this -> message_buffer, this -> message_buffer_size, 0);

        if (recvBytes == 0)
        {
            this -> lock -> unlock();
            continue_work = this -> handle_no_message();
            if(!continue_work)
                this -> shutdown_reason = worker_shutdown_reason::SELF_NO_MESSAGE;
        }
        else if(recvBytes > 0)
        {
            continue_work = this -> handle_received_message(message_buffer, recvBytes);
            this -> lock -> unlock(); // Message buffer needs protection while being handled
            if(!continue_work)
                this -> shutdown_reason = worker_shutdown_reason::SELF_HANDLED_MESSAGE;
        }
        else
        {
            this -> lock -> unlock();
            this -> error_code = errno;
            this -> handle_reception_error();
            this -> shutdown_reason = worker_shutdown_reason::SELF_RECEPTION_ERROR;
            //_debug_print("Stopping peer worker.");
            return false;
        }

        return continue_work;
    }

    ///
    bool PeerWorker::handle_received_message(const char* message_buffer, size_t message_len)
    {
        _debug_print("Received " + to_string(message_len) + " bytes from peer " + this -> peer_id.as_string() + ".");
        return true;
    }

    ///
    bool PeerWorker::handle_no_message()
    {
        _debug_print("Received no bytes from peer " + this -> peer_id.as_string() + "."); 
        return false;
    }

    ///
    void PeerWorker::handle_reception_error()
    {
        errc ec = (errc)this -> error_code;
        if(ec == errc::not_a_socket)
        {
            _debug_print("Socket of peer " + this -> peer_id.as_string() + " '" + to_string(this -> peer_fd) + "' is invalid.");
            return;
        }

        _debug_print("An error occurred when attempting to receive a message from peer " + this -> peer_id.as_string() + ". Error code is " + to_string(error_code) + ".");
    }

    ///
    void PeerWorker::handle_shutdown()
    {
        _debug_print("Peer worker for peer " + this -> peer_id.as_string() + " is shutting down.");
        if(this -> error_code != 0)
            _debug_print("Error code was: " + to_string(this -> error_code));
    }
}