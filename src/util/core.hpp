#pragma once

#include <cerrno>
#include <cstdint>
#include <mutex>
#include <string>

#include <sys/socket.h>
#include <netinet/in.h>

using namespace std;

namespace peer_to_peer
{
    /**
     * Represents the operation that has a result with more context than a simple boolean
     */
    struct op_result
    {
        /// A result indicating success
        static const op_result success;

        /// A result indicating failure, without an error code
        static const op_result failure_no_error;

        /**
         * Creates an operation result, saving the current value of errno; if errno is not 0, it is marked as unsuccessful.
         * @param default_value The default success value of the result, if errno is 0
         * @return The operation result
         */
        static op_result from_errno(bool default_value);

        /**
         * Creates an operation result, saving the current value of errno if a given success value is false.
         * @param success The success value of the result; if false, errno is saved with the result
         * @return The operation result
         */
        static op_result from_boolean(bool success);

        /**
         * Creates an operation result, saving the current value of errno
         * if a given int returned equals -1.
         * If the returned int is 0, the result is marked as successful.
         * @param returned_int The returned integer that indicates success (0) or failure (-1)
         * @return The operation result
         */
        static op_result from_returned_int(int returned_int);

        /// The error code returned with the result. If 0, errno was not set.
        int error_code;

        /// Whether this operation succeeded (true) or failed (false)
        bool succeeded;

        /// Whether this operation generated a value for errno
        bool has_errno() const;

        /**
         * Stores the error code within this operation result at a given location in memory
         * @param error_code The location in memory to store this error code at; pass nullptr to skip
         * @return A reference to the calling operation result for chaining calls
         */
        op_result& store_errno_at(int* error_code)
        {
            if(error_code != nullptr)
                *error_code = this -> error_code;
            return *this;
        }

        /// Converts this operation result into a boolean, evaluating to this result's succeeded value
        operator bool() const;
    };

    /**
     * Represents the operation that has a result with more context than a simple boolean
     */
    template <typename T> struct typed_op_result
    {
        /// The error code returned with the result. If 0, errno was not set.
        int error_code;

        /// The returned value of the operation
        T returned_value;

        /// Whether this operation generated a value for errno
        bool has_errno() const;

        /**
         * Stores the error code within this typed operation result at a given location in memory
         * @param error_code The location in memory to store this error code at; pass nullptr to skip
         * @return A reference to the calling typed operation result for chaining calls
         */
        typed_op_result<T>& store_errno_at(int* error_code)
        {
            if(error_code != nullptr)
                *error_code = this -> error_code;
            return *this;
        }

        /**
         * Generates a non-typed copy of this operation result, where the success value
         * is true if the returned value matches another given value, and the error_code is 0.
         */
        op_result if_matches_without_error(T& success_value) const
        {
            return op_result{
                this -> error_code,
                this -> error_code == 0 && (this -> returned_value == success_value)
            };
        }
    };

    /**
     * Creates a typed operation result, saving the current value of errno.
     * @param has_error The returned value if errno was not 0
     * @param has_no_error The returned value if errno was 0
     * @return The typed operation result
     */
    template <typename T> typed_op_result<T> typed_result_from_errno(T&& has_error, T&& has_no_error)
    {
        return typed_op_result<T>{errno, errno == 0 ? has_no_error : has_error};
    }

    /**
     * Creates an operation result, ignoring the current value of errno.
     * @param value The returned value of the operation
     * @return The typed operation result
     */
    template <typename T> typed_op_result<T> typed_result_from_value_no_error(T value)
    {
        return typed_op_result<T>{0, value};
    }

    /* Adapted from Jankatay's "util.hpp" */

    /**
     * Converts an IP address into a string
     * @param ipv4 The IPv4 address to be converted into a string
     * @return The string representation of the specified IP address
     */
    string ip_addr_str(const sockaddr_in& ipv4);

    /* My code again */

    /**
     * An object that represents the identity of a peer (its IP address and port number)
     */
    class peer_identity
    {
        private:
            /// The IPv4 address of the peer
            uint32_t ipv4_address;

            /// The port number the peer is connecting through
            uint16_t port;

        public:
            /**
             * Attempts to create a peer identity using an IPv4 string and a 16-bit integer port
             * @param ipv4_address_str The string containing the IPv4 address (XXX.XXX.XXX.XXX)
             * @param port The port number of the peer, as a 16-bit integer
             * @param out_peer_id The location in memory to store the created identity; pass nullptr to skip creation
             * @return true if the identity could be created; otherwise, false
             */
            static bool try_create_from_ip_string(const string& ipv4_address_str, uint16_t port, peer_identity* out_peer_id);

            /**
             * Attempts to create a peer identity using an IPv4 string and port number string
             * @param ipv4_address_str The string containing the IPv4 address (XXX.XXX.XXX.XXX)
             * @param port The string containing the port number of the peer (XXXXX)
             * @param out_peer_id The location in memory to store the created identity; pass nullptr to skip creation
             * @return true if the identity could be created; otherwise, false
             */
            static bool try_create_from_strings(const string& ipv4_address_str, const string& port_str, peer_identity* out_peer_id);

            /**
             * Creates a blank peer_identity
             */
            peer_identity();

            /**
             * Creates a new peer identity using an IP address and a port number
             * @param ipv4_address The numeric representation of the peer's IPv4 address
             * @param port The port number the peer would be connecting through
             */
            peer_identity(uint32_t ipv4_address, uint16_t port);

            /**
             * Creates a new peer identity using a packed 48-bit value containing the numeric values of an IP address and a port number
             * @param packed A value equal to (ipv4_address << 32) | port
             */
            peer_identity(uint64_t packed);

            /**
             * Creates a new peer identity using a socket address value
             * @param addr A reference to the socket address to extract the IP address and port from
             */
            peer_identity(const sockaddr_in& addr);

            /**
             * Creates a copy of a peer identity
             * @param original The original peer identity
             */
            peer_identity(const peer_identity& original);

            /**
             * Assigns a copy of a peer identity
             * @param original The original peer identity
             */
            peer_identity& operator=(const peer_identity& original);

            /**
             * Retrieves the string representation of the IPv4 address of the peer
             * @return The string representation of the peer's IPv4 address
             */
            string get_ipv4_address_string() const;

            /**
             * Retrieves the numeric representation of the IPv4 address of the peer
             * @return The numeric value of the peer's IPv4 address
             */
            uint32_t get_ipv4_address() const;

            /**
             * Gets the port number of the peer
             * @return The numeric value of the peer's port number
             */
            uint16_t get_port() const;

            /**
             * Gets the packed version of this peer identity
             * @return A value equal to (ipv4_address << 32) | port
             */
            uint64_t as_packed() const;

            /**
             * Returns the string representation of this peer identity
             * @return The string representation of this peer identity
             */
            string as_string() const;

            /**
             * Converts this into peer identity into a socket address value
             * @return A socket address containing the IP address and port of this identity
             */
            sockaddr_in as_socket_address() const;

            /**
             * Checks if this peer identity is "lesser" than another
             * @param other_addr The peer address to compare with
             * @return true if this peer identity is "lesser" than the given other identity
             */
            bool operator<(const peer_identity& other_id) const;
    };
    
    /**
     * Checks if a referenced pointer to a given type actually points to something.
     * If it does, deletes the object and changes the referenced pointer to nullptr.
     * @tparam T The type of the pointer
     * @param target A reference to the pointer to check and potentially delete the contents of
     */
    template <typename T> void checked_delete(T*& target)
    {
        mutex antirc_lock;
        antirc_lock.lock();
        if(target != nullptr)
        {
            delete target;
            target = nullptr;
        }
        antirc_lock.unlock();
    }

    // https://stackoverflow.com/questions/10007986/c-pass-an-array-by-reference
    /**
     * Checks if a referenced pointer of a given type actually points to something.
     * If it does, deletes it (as an array) and changes the pointer to nullptr.
     * @tparam T The type of the object contained in the array
     * @param target A reference to the pointer (which is an array) to check and potentially delete
     */
    template <typename T> void checked_array_delete(T*& target_array)
    {
        mutex antirc_lock;
        antirc_lock.lock();
        if(target_array != nullptr)
        {
            delete[] target_array;
            target_array = nullptr;
        }
        antirc_lock.unlock();
    }
}