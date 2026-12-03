#include "test_macros.hpp"

#include "util/networking/file_receiver.hpp"
#include "util/networking/file_sender.hpp"
#include "util/misc.hpp"
#include "util/networking/misc.hpp"

// C++ Standard Library
#include <asm-generic/socket.h>
#include <cstdint>
#include <fstream>
#include <iostream>

// Unix Specification
#include <arpa/inet.h>
#include <sys/types.h>
#include <unistd.h>

using namespace std;
using namespace peer_to_peer;
using namespace peer_to_peer::file_transfer;

const int address_reusable_setting = 1;
socklen_t sockaddr_size = sizeof(sockaddr);
int error_code_store;
int step_result;

namespace testing
{
    bool handle_step_result(string operation)
    {
        if(fails_with_errno(step_result == -1, &error_code_store))
        {
            cout << "An error occurred while " << operation << ". Error code was '" << error_code_store << "'." << endl;
            return false;
        }
        return true;
    }

    /// Performs the step of opening a socket
    bool step_open_socket(int& out_sockfd)
    {
        out_sockfd = socket(
            AF_INET,
            SOCK_STREAM,
            0
        );
        if(fails_with_errno(out_sockfd < 0, &error_code_store))
        {
            cout << "Socket creation failed with error code '" << error_code_store << "'." << endl;
            return false;
        }

        return true;
    }

    /// Performs the step of configuring a socket to be reusable
    bool step_setsockopt(const int& sockfd)
    {
        step_result = setsockopt(
            sockfd,
            SOL_SOCKET,
            SO_REUSEADDR,
            &address_reusable_setting,
            sizeof(int)
        );
        return handle_step_result("attempting to configure the socket");
    }

    // Performs the step of binding the socket to a given port
    bool step_bind_socket(sockaddr_in* bind_address, int& sockfd)
    {
        step_result = bind(
            sockfd,
            (sockaddr*)bind_address,
            sizeof(sockaddr)
        );
        return handle_step_result("attempting to bind the socket to the specified port");
    }

    /// Performs the step of listening on the socket bound to a given port
    bool step_listen_on_socket(int& sockfd)
    {
        step_result = listen(sockfd, 1);
        return handle_step_result("starting the listening process");
    }

    /// Performs the step of accepting a connection
    bool step_accept(int& sockfd, sockaddr* out_receiver_addr, int& out_receiver_sockfd)
    {
        step_result = accept(sockfd, out_receiver_addr, &sockaddr_size);
        if(!handle_step_result("accepting the incoming connection"))
        {
            close(sockfd);
            return false;
        }

        out_receiver_sockfd = step_result;
        return true;
    }

    /// Performs the step of connecting to a sender
    bool step_connect(int& sockfd, sockaddr* sender_addr)
    {
        step_result = connect(sockfd, sender_addr, sockaddr_size);
        if(!handle_step_result("connecting to the receiver at the specified address"))
        {
            close(sockfd);
            return false;
        }
        return true;
    }

    /// Test method that demonstrates the ability to send files to a host
    int file_sender()
    {
        PROMPT("Enter port: ");
        uint16_t port = stoi(input);

        int sockfd;
        if(!step_open_socket(sockfd))
            return 1;

        sockaddr_in bind_address;
        try_create_socket_address(port, nullopt, &bind_address, nullptr);
        
        if(!step_setsockopt(sockfd))
            return 2;

        if(!step_bind_socket(&bind_address, sockfd))
            return 3;

        if(!step_listen_on_socket(sockfd))
            return 4;

        cout << "Waiting for connection..." << endl;

        sockaddr receiver_addr;
        int receiver_sockfd;
        if(!step_accept(sockfd, &receiver_addr, receiver_sockfd))
            return 5;

        PROMPT("Enter filename: ");
        ifstream fstr(input);
        if(!fstr.is_open())
        {
            // Failed to open the specified file for reading
            cout << "File could not be opened for reading.";
            return 6;
        }

        // -- Start FileSender usage --
        //FileSender sender(receiver_sockfd, fstr);


        // -- End FileSender usage --

        shutdown(receiver_sockfd, SHUT_WR);
        close(sockfd);
        return 0;
    }

    /// Test method that demonstrates the ability to receive files from a host
    int file_receiver()
    {
        PROMPT("Enter IP address: ");
        string ip_addr_str = input;

        PROMPT("Enter port: ");
        uint16_t port = stoi(input);

        sockaddr_in sender_addr;
        if(!try_create_socket_address(port, ip_addr_str, &sender_addr, &error_code_store))
        {
            cout << "Invalid IP address format.";
            return 1;
        }

        int sockfd;
        if(!step_open_socket(sockfd))
            return 2;

        if(!step_connect(sockfd, (sockaddr*)&sender_addr))
            return 3;

        PROMPT("Enter filename: ");
        ofstream fstr(input);
        if(!fstr.is_open())
        {
            // Failed to open the specified file for writing
            cout << "File could not be opened for writing.";
            return 4;
        }

        // -- Start FileReceiver usage

        FileReceiver fr(sockfd, fstr);
        
        // -- End FileReceiver usage

        shutdown(sockfd, SHUT_RD);
        return 0;
    }
}