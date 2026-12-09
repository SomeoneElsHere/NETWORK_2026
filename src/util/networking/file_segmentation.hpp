#pragma once

#include "util/core.hpp"

#include <istream>

using namespace std;

namespace peer_to_peer
{
    /// The size of a file segment
    static constexpr size_t SEGMENT_SIZE = 2048;

    /// The maximum number of bytes in a file segment to be transferred from host to host
    static constexpr size_t MAX_CHUNK_SIZE = 1024;

    /**
     * A set of values describing a given file segment
     */
    typedef struct file_segment_info
    {
        /// The name of the file the segment belongs to
        const string& filename;

        /// The byte within the file this segment starts covering from
        const size_t start_byte;

        /// The byte within the file this segment stops covering before
        const size_t end_byte;

        /**
         * Concatenates a shared directory path with the segment's source filename
         * @param shared_directory The directory that would store the full file
         * @return A string representing the full path that could be used to store the full file this segment belongs to
         */
        string get_shared_path(const string& shared_directory) const;

        /**
         * Calculates the number of bytes covered by this segment
         * @return The size of this segment, in bytes
         */
        size_t total_bytes() const;

    } file_segment_info;

    /**
     * A set of values used to track location within a file segment
     */
    typedef struct file_segment_position
    {
        /// A reference to the start and stop byte of the segment
        const file_segment_info& info;

        /// The current byte number within the full file
        size_t& current_byte;

        /**
         * Creates a new file segment position tracker
         * @param info A reference to the file segment information the position will use
         * @param current_byte A reference to the variable storing the current byte number
         */
        file_segment_position(const file_segment_info& info, size_t& current_byte);

        /**
         * Computes the byte number that marks the end of the current chunk
         * @return The byte number that marks the end of the current chunk
         */
        size_t get_chunk_end() const;

        /**
         * Computes the number of bytes the current chunk will occupy
         * @return The size of the current chunk, in bytes
         */
        size_t get_chunk_size() const;

        /**
         * Determines if there's at least one byte to move to as a "chunk", and does so if there is.
         * @return true, if there was another chunk to move to, or false if the end of the segment has been reached
         */
        bool try_move_one_chunk();

    } file_segment_position;

    /**
     * A set of values used to transport data from file to socket, and vice-versa
     */
    typedef struct file_segment_state
    {
        /// The buffer used to store chunks of data in-between requests
        char* chunk_buffer;

        /**
         * The number of bytes read/sent/received/written during the last try_* method call.
         * If value is -1, the last operation failed.
         * If set to nullptr, this value is never recorded.
         */
        ssize_t* out_byte_count;

        /**
         * The file descriptor of the socket that transmits file data to/from another peer.
         * Must match a socket file descriptor for send/receive methods to work.
         */
        int sockfd;

        /**
         * Creates a new file segment state
         * @param sockfd The file descriptor of the socket used to send/receive peer data
         * @param out_byte_count The location in memory to store the number of bytes written during the last chunk operation
         */
        file_segment_state(int sockfd, ssize_t* out_byte_count);

        /**
         * Destroys the buffer stored within this file segment
         */
        ~file_segment_state();

        /**
         * Clears the chunk buffer
         */
        void clear_buffer();

    } file_segment_state;

    /**
     * A set of values used to transport data from file to socket
     */
    typedef struct file_segment_sendstate : public file_segment_state
    {
        /**
         * The stream that reads chunk data from the file.
         * Must point to an istream object before try_read_chunk can succeed.
         */
        istream* fstr;

        /**
         * Creates a blank file segment sending state
         */
        file_segment_sendstate();
        
        /**
         * Attempts to read the next chunk of the file stream.
         * The number of bytes actually read are stored at the location in memory pointed to by out_byte_count.
         * @return true if the chunk is read from the file stream successfully; otherwise, false
         */
        bool try_read_chunk();

        /**
         * Attempts to send the contents of the chunk buffer through the socket.
         * The number of bytes actually sent are stored at the location in memory pointed to by out_byte_count.
         * @param chunk_size The number of bytes within the chunk buffer to send
         */
        op_result try_send_chunk(size_t chunk_size);

    } file_segment_sendstate;

    /**
     * A set of values used to transport data from socket to file
     */
    typedef struct file_segment_receivestate : public file_segment_state
    {
        /// The stream that writes chunk data to the file
        ostream& fstr;

        /**
         * Creates a new file segment receiving state
         * @param from_sockfd The file descriptor of the socket used to receive data from a peer
         * @param to_fstr The input stream representing the file to being received
         * @param out_byte_count The location in memory to store the number of bytes written during the last chunk operation
         */
        file_segment_receivestate(int from_sockfd, ostream& to_fstr, ssize_t* out_byte_count);

        /**
         * Attempts to receive bytes through the socket and store them in the chunk buffer.
         * The number of bytes actually received are stored at the location in memory pointed to by out_byte_count.
         */
        op_result try_receive_chunk();

        /**
         * Attempts to write the next chunk of the file stream.
         * The number of bytes actually written are stored at the location in memory pointed to by out_byte_count.
         * @param chunk_size The number of bytes within the chunk buffer to write
         * @return true if the chunk is read from the file stream successfully; otherwise, false
         */
        bool try_write_chunk(size_t chunk_size);

    } file_segment_receivestate;

    ///**
    // * Sends a chunk to another host
    // * @param from_fstr The input stream covering the file to send a chunk from
    // * @param to_sockfd The file descriptor of the socket connected to the destination host
    // * @param chunk_buffer The buffer used to store the bytes read from the file
    // * @param chunk_size The size of the chunk being sent; cannot exceed MAX_CHUNK_SIZE
    // * @param out_sent_bytes The memory location to store the number of bytes sent; pass nullptr to discard
    // * @param error_code The memory location to store the error code, if the send attempt fails
    // * @return true if the chunk is read and sent successfully; otherwise, false
    // */
    //bool try_send_chunk(istream& from_fstr, int to_sockfd, char chunk_buffer[], size_t chunk_size, size_t* out_sent_bytes, int* error_code);
    //
    ///**
    // * Receives a chunk from another host
    // * @param from_sockfd The file descriptor of the socket connected to the source host
    // * @param to_fstr The output stream covering the file to write the received chunk to
    // * @param chunk_buffer The buffer used to store the bytes read from the file
    // * @param chunk_size The size of the chunk being received; cannot exceed MAX_CHUNK_SIZE
    // * @param out_received_bytes The memory location to store the number of bytes received; pass nullptr to discard
    // * @param error_code The memory location to store the error code, if the receive attempt fails
    // * @return true if the chunk is received and written successfully; otherwise, false
    // */
    //bool try_receive_chunk(int from_sockfd, ostream& to_fstr, char chunk_buffer[], size_t chunk_size, size_t* out_received_bytes, int* error_code);

    /**
     * Object that handles receiving a file segment from another peer
     */
    class FileSegment
    {
        private:
            /// The buffer this object uses for receiving chunks and writing them to file
            char buffer[MAX_CHUNK_SIZE];

            /// The file this segment will be stored in until a neighboring segment becomes available
            ostream& segment_outfile;

            /// The socket file descriptor this file segment receives data through
            int from_sockfd;

            /// The current byte this segment is on
            size_t current_byte;

            /// The position in the file this segment starts at
            size_t start_byte;

            /// The position in the file this segment ends at
            size_t end_byte;

        public:
            /**
             * Creates a new file segment handler
             * @param from_sockfd The socket file descriptor the file segment is received through 
             * @param segment_outfile The stream to write the received segment to
             * @param start_byte The position in the file the segment starts at
             * @param end_byte The position in the file the segment ends at
             */
            FileSegment(int from_sockfd, ostream& segment_outfile, size_t start_byte, size_t end_byte);
    };
}