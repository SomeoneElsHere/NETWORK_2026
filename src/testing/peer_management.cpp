#include "test_macros.hpp"

#include "util/networking/misc.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/misc.hpp"

#include <iostream>
#include <string>

#include <netinet/in.h>

using namespace std;
using namespace peer_to_peer;

namespace testing
{
    /// A test implementation of a peer manager
    class TestManager : public PeerManager
    {
        public:
            class TestWorker;

            /**
             * Creates a new test manager
             * @param max_peer_count The maximum number of peers the test manager can handle at once
             * @param peer_manage_rate The duration between iterations of the peer management loop
             */
            TestManager(size_t max_peer_count, loop_rate_t peer_manage_rate) :
                PeerManager(max_peer_count, peer_manage_rate)
            {}

        protected:
            /**
             * Creates a new test peer worker
             * @param peer_fd The file descriptor of the peer
             * @param peer_ipv4 The IP address of the assigned peer
             */
            PeerWorker* create_new_worker(int peer_fd, const sockaddr_in peer_ipv4, optional<void*> data) override;
    };

    /// A test implementation of a peer worker
    class TestManager::TestWorker : public PeerManager::PeerWorker
    {
        private:
            inline const static string CMD_EXIT = "exit";

        public:
            TestWorker(TestManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, loop_rate_t work_rate, bool close_fd_on_completion) :
                PeerWorker(manager, peer_fd, peer_ipv4, work_rate, close_fd_on_completion, PeerWorker::DEFAULT_MESSAGE_BUFFER_SIZE)
            {}
        
            /**
             * A basic message handler that prints the received message to the console and sends a sample return message.
             * If the received message is "exit", closes the connection.
             */
            bool handle_received_message(const char* message_buffer, size_t message_len) override
            {
                string message = string(message_buffer, message_len);
                cout << "Received message: " << message;
                send_string(this -> get_peer_socket_fd(), "Received message.");
                return message != CMD_EXIT;
            }
    };

    ///
    PeerManager::PeerWorker* TestManager::create_new_worker(int peer_fd, const sockaddr_in peer_ipv4, optional<void*> data)
    {
        return new TestManager::TestWorker(this, peer_fd, peer_ipv4, 1ms, true); 
    }

    /// Test listening error handler
    void on_listen_error(int error_code, bool fatal)
    {
        cerr << "Error code #" << error_code;
        if(fatal)
            cerr << ", fatal.";
        cerr << endl;
    }

    /// Test method that demonstrates PeerManager and PeerWorker
    int peer_management()
    {
        PROMPT("Enter port: ");
        uint16_t port = stoi(input);

        TestManager manager(
            2,
            2ms
        );

        if(!manager.try_listen_for_peers(port, on_listen_error))
            return 1;

        do {
            PROMPT("Enter command: ");
            cout << "Entered command '" << input << "'." << endl;
        }
        while (input != "exit");

        if(manager.is_listening())
            manager.stop_listening();

        return 0;
    }
}