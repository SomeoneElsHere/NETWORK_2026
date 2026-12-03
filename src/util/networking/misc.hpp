#pragma once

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

    /// The maximum number of bytes in a file segment to be transferred from machine to machine
    static constexpr int16_t MAX_CHUNK_SIZE = 1024;
    
    /// The default port used by the tracker server for listening
    static constexpr uint16_t TRACKER_PORT = 10101;

    /// The default port used by a peer's server thread for listening
    static constexpr uint16_t PEER_LISTEN_PORT = 10102;

    /**
     * Attempts to create a socket address using a numeric port and, optionally, a string containing an IP address.
     * @param port The port to create a socket address for
     * @param ip_address_str The string containing an IP address to include in the socket address, or nullopt to simply use INADDR_ANY.
     * @param out_addr The memory location to store the created socket address; pass nullptr to skip creation of the socket address
     * @param error_code The memory location to store the error code, if parsing the IP address fails
     * @return true if a socket address would be able to be created; otherwise, false
     */
    bool try_create_socket_address(uint16_t port, optional<string> ip_address_str, sockaddr_in* out_addr, int* error_code);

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

    /**
     * Attempts to receive a string from a networked socket
     * @param sockfd The socket to try receiving a string from
     * @param buffer The raw character buffer to store the string's characters in
     * @param buffer_size The size of the specified buffer
     * @param received_str The memory location to store the received string; pass nullptr to skip creation of the string
     * @param error_code The memory location to store the error code, if an error occurs while trying to receive bytes
     * @return true if bytes were received and a string could be created; false if 0 bytes were received (usually indicates that socket is terminated)
     */
    receive_result try_receive_string(int sockfd, char buffer[], size_t buffer_size, string* received_str, int* error_code);

    /**
     * Attempts to receive raw data from a networked socket
     * @param sockfd The socket to try receiving raw data from
     * @param buffer The raw character buffer to store the received data in
     * @param buffer_size The size of the specified buffer
     * @param error_code The memory location to store the error code, if an error occurs while trying to receive bytes
     * @return true if bytes were received; false if 0 bytes were received (usually indicates that socket is terminated)
     */
    receive_result try_receive(int sockfd, char buffer[], size_t buffer_size, int* error_code);

    /* Adapted from Jankatay's "util.hpp" */

    /**
     * Converts an IP address into a string
     * @param ipv4 The IPv4 address to be converted into a string
     * @return The string representation of the specified IP address
     */
    string ip_addr_str(const sockaddr_in& ipv4);
    
    /**
     * Converts a C++ string into a C-style string and sends it through a socket
     * @param sockfd The file descriptor of the socket to send the string through
     * @param msg The string to be converted and sent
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