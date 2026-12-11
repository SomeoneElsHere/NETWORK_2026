#include "core.hpp"

#include "util/networking/misc.hpp"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <netinet/in.h>
#include <string>

#include <arpa/inet.h>
#include <cstdint>

using namespace std;

namespace peer_to_peer
{
    ///
    const op_result op_result::success{0, true};

    ///
    const op_result op_result::failure_no_error{0, false};

    ///
    op_result op_result::from_errno(bool default_value)
    { 
        return op_result{errno, errno == 0 ? default_value : false};
    }

    ///
    op_result op_result::from_boolean(bool success)
    {
        return op_result{success ? 0 : errno, success};
    }

    op_result op_result::from_returned_int(int returned_int)
    {
        return op_result{returned_int == -1 ? errno : 0, returned_int == 0};
    }

    ///
    bool op_result::has_errno() const { return this -> error_code != 0; }

    ///
    op_result::operator bool() const { return this -> succeeded; }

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

    /* My code again */

    bool try_get_next_ip_byte(uint32_t& ipv4, char* buf, int& len)
    {
        if(len == 0)
            return false;

        // Using some ideas from Jankatay's valid_uint method
        char* endptr = nullptr;
        unsigned long uncapped_val = strtoul(buf, &endptr, 10);
        
        if(uncapped_val == 0 && errno != 0)
            return false;

        if(uncapped_val > 0xFF)
            return false;

        ipv4 = (ipv4 << 8) + uncapped_val;
        fill_n(buf, len, '\0');
        len = 0;

        return true;
    }

    ///
    bool peer_identity::try_create_from_ip_string(const string &ipv4_address_str, uint16_t port, peer_identity *out_peer_id)
    {
        char byte_str_buf[4];
        byte_str_buf[3] = '\0';
        int byte_str_len = 0;
        
        uint32_t ipv4 = 0;

        for(int i = 0; i < ipv4_address_str.length(); i ++)
        {
            if(ipv4_address_str[i] == '.')
            {
                if(!try_get_next_ip_byte(ipv4, byte_str_buf, byte_str_len))
                    return false;

                //if(byte_str_len == 0)
                //    return false;

                // Using some ideas from Jankatay's valid_uint method
                //char* endptr = nullptr;
                //unsigned long uncapped_val = strtoul(byte_str_buf, &endptr, 10);
                //
                //if(uncapped_val == 0 && errno != 0)
                //    return false;
//
                //if(uncapped_val > 0xFF)
                //    return false;
//
                //ipv4 = (ipv4 << 8) + uncapped_val;
                //fill_n(byte_str_buf, byte_str_len, '\0');
                //byte_str_len = 0;
            }
            else if(isdigit(ipv4_address_str[i])) 
            {
                byte_str_buf[byte_str_len] = ipv4_address_str[i];    
                byte_str_len ++;
            }
            else
                return false;
        }

        if(byte_str_len <= 0 || !try_get_next_ip_byte(ipv4, byte_str_buf, byte_str_len))
            return false;

        if(out_peer_id != nullptr)
        {
            *out_peer_id = peer_identity(ipv4, port);
        }
        return true;
    }

    ///
    bool peer_identity::try_create_from_strings(const string &ipv4_address_str, const string& port_str, peer_identity *out_peer_id)
    {
        // Using some ideas from Jankatay's valid_uint method
        char* endptr = nullptr;
        unsigned long uncapped_val = strtoul(port_str.c_str(), &endptr, 10);

        if(uncapped_val == 0 && errno != 0)
            return false;

        if(uncapped_val > 0xFFFF)
            return false;

        return peer_identity::try_create_from_ip_string(ipv4_address_str, uncapped_val, out_peer_id);
    }

    peer_identity::peer_identity() :
        ipv4_address(INADDR_ANY),
        port(TRACKER_PORT)
    {}

    ///
    peer_identity::peer_identity(uint32_t ipv4_address, uint16_t port) :
        ipv4_address(ipv4_address),
        port(port)
    {}

    ///
    peer_identity::peer_identity(uint64_t packed) :
        ipv4_address(packed >> sizeof(uint32_t)),
        port(packed & 0xFFFF)
    {}

    ///
    peer_identity::peer_identity(const sockaddr_in& peer_ipv4) :
        ipv4_address(ntohl(peer_ipv4.sin_addr.s_addr)),
        port(ntohs(peer_ipv4.sin_port))
    {}

    ///
    peer_identity::peer_identity(const peer_identity& original) :
        ipv4_address(original.ipv4_address),
        port(original.port)
    {}

    ///
    peer_identity& peer_identity::operator=(const peer_identity& original)
    {
        this -> ipv4_address = original.ipv4_address;
        this -> port = original.port;
        return *this;
    }

    ///
    string peer_identity::get_ipv4_address_string() const
    {
        return to_string(this -> ipv4_address >> 24) + "." +
               to_string((this -> ipv4_address >> 16) & 0xFF) + "." +
               to_string((this -> ipv4_address >> 8) & 0xFF) + "." +
               to_string(this -> ipv4_address & 0xFF);
    }

    ///
    uint32_t peer_identity::get_ipv4_address() const { return this -> ipv4_address; }

    ///
    uint16_t peer_identity::get_port() const { return this -> port; }

    ///
    uint64_t peer_identity::as_packed() const { return (uint64_t(this -> ipv4_address) << sizeof(uint32_t)) | uint64_t(this -> port); }

    ///
    string peer_identity::as_string() const
    {
        return this -> get_ipv4_address_string() + ":" +
               to_string(this -> port);
    }

    ///
    sockaddr_in peer_identity::as_socket_address() const
    {
        return sockaddr_in{
            AF_INET,
            htons(this -> port),
            htonl(this -> ipv4_address)
        };
    }

    ///
    bool peer_identity::operator<(const peer_identity& other_id) const
    {
        return this -> as_packed() < other_id.as_packed();
    }    
}