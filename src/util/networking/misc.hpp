#pragma once

#include "util/core.hpp"

// C++ Standard Library
#include <string>
#include <optional>

// Unix Specification
#include <sys/types.h>
#include <netdb.h>

using namespace std;

namespace peer_to_peer
{
    /// The maximum number of bytes in a message to be transferred from machine to machine
    static constexpr int16_t MAX_MESSAGE_BUFFER_SIZE = 255;
    
    /// The default port used by the tracker server for listening
    static constexpr uint16_t TRACKER_PORT = 10101;

    /// The default port used by a peer's server thread for listening
    static constexpr uint16_t PEER_LISTEN_PORT = 10102;

    ///**
    // * Attempts to create a socket address using a numeric port and, optionally, a string containing an IP address.
    // * @param port The port to create a socket address for
    // * @param ip_address_str The string containing an IP address to include in the socket address, or nullopt to simply use INADDR_ANY.
    // * @param out_addr The memory location to store the created socket address; pass nullptr to skip creation of the socket address
    // * @return The result indicating the success/failure of a socket address being created; error code is nonzero if parsing the IP address fails
    // */
    //op_result try_create_socket_address(uint16_t port, optional<string> ip_address_str, sockaddr_in* out_addr);

    /**
     * The possible end result of try_receive and try_receive_string calls
     */
    enum receive_result
    {
        /// A non-zero number of bytes were received from the socket
        SUCCESS = 1,

        /// Zero bytes were received from the socket
        NO_BYTES = 0,

        /// An error occurred while trying to receive bytes from the socket
        ERROR = -1,
    };

    /// A typed operation result containing a receive_result value
    typedef typed_op_result<receive_result> receive_op_result;

    /// Creates a typed operation result representing a successful reception
    receive_op_result RECEIVE_SUCCESS();

    /// Creates a typed operation result representing a reception of zero bytes
    receive_op_result RECEIVE_NO_BYTES();

    /**
     * Attempts to receive a string from a networked socket
     * @param sockfd The socket to try receiving a string from
     * @param buffer The raw character buffer to store the string's characters in
     * @param buffer_size The size of the specified buffer
     * @param received_str The memory location to store the received string; pass nullptr to skip creation of the string
     * @return The result indicating the success/failure of receiving bytes (and if there were any) and creating a string out of them; error code is nonzero if an error occurred while trying to receive them
     */
    receive_op_result try_receive_string(int sockfd, char buffer[], size_t buffer_size, string* received_str);

    /**
     * Attempts to receive raw data from a networked socket
     * @param sockfd The socket to try receiving raw data from
     * @param buffer The raw character buffer to store the received data in
     * @param buffer_size The size of the specified buffer
     * @return The result indicating the success/failure of receiving bytes (and if there were any); error code is nonzero if an error occurred while trying to receive them
     */
    receive_op_result try_receive(int sockfd, char buffer[], size_t buffer_size);

    /* Adapted from Jankatay's "util.hpp" */

    /**
     * Converts a C++ string into a C-style string and sends it through a socket
     * @param sockfd The file descriptor of the socket to send the string through
     * @param msg The string to be converted and sent
     * @return The number of bytes sent through the socket
     */
    ssize_t send_string(int sockfd, string&& msg);
    
    /**
     * Converts a C++ string into a C-style string and sends it through a socket
     * @param sockfd The file descriptor of the socket to send the string through
     * @param msg A reference to the string to be converted and sent
     * @return The number of bytes sent through the socket
     */
    ssize_t send_string(int sockfd, const string& msg);

    struct AddrinfoExt {
      struct addrinfo* addr = {};
      int sockfd = -1;
      pthread_t tid = {}; // thread id
    };

    /**
     * Retrieves a port from an addrinfo
     * @param info The addrinfo to retrieve a port from
     * @return The port stored in the specified addrinfo, if successful; otherwise, -1.
     */
    long int port_from_addrinfo(addrinfo* info);

    /**
     * Creates a list of configurations that an IPv4 TCP server can bind to
     * @param port The port to create a list of connections for
     * @return An addrinfo pointer containing a list of configurations usable with the specified port; otherwise, nullptr
     */
    addrinfo* make_connection_list(uint16_t port);

    /**
     * Checks if the specified IP address follows an IPv4 or IPv6 format
     * @param ip The string containing the IP address
     * @return true if the IP address is correctly formatted; otherwise, false
     */
    bool valid_address(string ip);

    /**
     * Checks if the specified IP address and port strings follow their respective formats
     * @param ip The string containing the IP address
     * @param port The string containing the port
     * @return true if both the IP address and port strings are correctly formatted; otherwise, false
     */
    bool valid_address_and_port(string ip, string port);
}