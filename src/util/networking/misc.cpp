#include "misc.hpp"

#include "util/misc.hpp"
#include "util/strings.hpp"

// C++ Standard Library
#include <optional>

// Unix Specification
#include <netinet/in.h>
#include <sys/socket.h>
#include <arpa/inet.h>

using namespace std;

namespace peer_to_peer
{
    ///
    bool try_create_socket_address(uint16_t port, optional<string> ip_address_str, sockaddr_in* out_addr, int* error_code)
    {
        in_addr_t ip_address;
        if(ip_address_str.has_value())
        {
            int conversion_success = inet_pton(AF_INET, ip_address_str -> c_str(), &ip_address);
            if(fails_with_errno(conversion_success == -1, error_code))
                return false;
        }
        else
        {
            ip_address = INADDR_ANY;
        }

        if(out_addr != nullptr)
        {
            *out_addr = sockaddr_in {
                AF_INET,
                htons(port),
                ip_address
            };
        }

        return true;
    }

    ///
    receive_result try_receive_string(int sockfd, char buffer[], size_t buffer_size, string *received_str, int* error_code)
    {
        receive_result result = try_receive(sockfd, buffer, buffer_size, error_code);
        if(result == receive_result::SUCCESS && received_str != nullptr)
            *received_str = string(buffer, buffer_size);
        return result;
    }

    ///
    receive_result try_receive(int sockfd, char buffer[], size_t buffer_size, int* error_code)
    {
        fill_n(buffer, buffer_size, '\0');
        int recvBytes = recv(sockfd, buffer, buffer_size-1, 0);
        if (recvBytes > 0)
        {
            return receive_result::SUCCESS;
        }
        else if(fails_with_errno(recvBytes <= -1, error_code))
        {
            return receive_result::ERROR;
        }
        else
        {
            return receive_result::NO_BYTES;
        }
    }

    /* Adapted from Jankatay's "util.hpp" */

    ///
    string ip_addr_str(const sockaddr_in& peer_ipv4)
    {
        char ipaddr[INET_ADDRSTRLEN];
        inet_ntop(
            AF_INET,
            &(peer_ipv4.sin_addr),
            ipaddr,
            INET_ADDRSTRLEN
        ); //get ip as char*

        return string(ipaddr);
    }

    ///
    ssize_t send_string(int sockfd, const string& msg) {
        // MSG_NOSIGNAL: a closed peer connection must yield an EPIPE error
        // return value instead of killing this process with SIGPIPE
        return send(sockfd, msg.c_str(), msg.length(), MSG_NOSIGNAL);
    }

    ///
    long int port_from_addrinfo(addrinfo* info) {
        if(!info) return 0; // sanitize

        // get address and port
        char serv[NI_MAXSERV] = "";
        int err_status = getnameinfo(info->ai_addr, info->ai_addrlen,
                                     NULL, 0, serv, NI_MAXSERV, NI_NUMERICSERV);
        if(err_status) return -1; // error

        // convert to base-10 int
        // TODO: sanitize this strtol
        char* endptr = NULL;
        long int ret = strtol(serv, &endptr, 10);

        // sanitize and return
        if(!endptr) return -1;
        if(*endptr) return -1;
        return ret;
    }

    ///
    addrinfo* make_connection_list(uint16_t port) {
        // init options
        struct addrinfo addropts = {};
        addropts.ai_family = AF_INET;       // ipv4
        addropts.ai_socktype = SOCK_STREAM; // tcp
        addropts.ai_flags = AI_PASSIVE;     // bind-able

        // Convert port from 16-bit integer to C string
        char port_str[6] = "";
        snprintf(port_str, sizeof(port_str), "%d", port);

        // make a list of all configurations with those options
        addrinfo* addrList = nullptr;
        int err_status = getaddrinfo(NULL, port_str, &addropts, &addrList) < 0;
        if(err_status) {
          fprintf(stderr, "ERROR - getaddrinfo -> %s:%d\n", __FILE__, __LINE__);
          return nullptr;
        }
      
        return addrList; // success
    }

    /// 
    //bool try_parse_address(string ip_addr_str, in_addr_t* out_addr) {
    //    // sanitize and init
    //    sockaddr_in bin_ipv4;
    //    sockaddr_in6 bin_ipv6;
    //      
    //    // convert and see
    //    const char* ip_addr_cstr = ip_addr_str.c_str();
    //    if(!inet_pton(AF_INET, ip_addr_cstr, &bin_ipv4)) return false;
    //    if(!inet_pton(AF_INET, ip_addr_cstr, &bin_ipv6)) return false;
//
    //    if(out_addr != nullptr)
    //    {
    //        *out_addr = inet_pton(AF_INET, ip_addr_cstr, )
    //    }
    //    return true;
    //}

    ///
    bool valid_address(string ip) {
        // sanitize and init
        struct sockaddr_in bin_ipv4;
        struct sockaddr_in6 bin_ipv6;
          
        // convert and see
        if(!inet_pton(AF_INET, ip.c_str(), &bin_ipv4)) return false;
        if(!inet_pton(AF_INET, ip.c_str(), &bin_ipv6)) return false;
        return true;
    }

    ///
    bool valid_address_and_port(string ip, string port) {
        // sanitize and init
        if(!valid_uint(port)) return false; // fastest one
        return valid_address(ip);
    }
}