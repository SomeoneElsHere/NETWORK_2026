#include "file_segmentation.hpp"

#include "util/core.hpp"
#include "util/misc.hpp"

// C++ Standard Library
#include <istream>
#include <ostream>
#include <fstream>

// Unix Specification
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

using namespace std;

namespace peer_to_peer
{
    ///
    string file_segment_info::get_shared_path(const string& shared_directory) const
    {
        if(shared_directory.empty())
            return this -> filename;
        return shared_directory + "/" + this -> filename;
    }

    ///
    size_t file_segment_info::total_bytes() const { return this -> end_byte - this -> start_byte; }

    ///
    file_segment_position::file_segment_position(const file_segment_info& info, size_t& current_byte) :
        info(info),
        current_byte(current_byte)
    {}

    ///
    size_t file_segment_position::get_chunk_end() const { return min(this -> info.end_byte, this -> current_byte + MAX_CHUNK_SIZE); }

    ///
    size_t file_segment_position::get_chunk_size() const { return min(this -> info.end_byte - this -> current_byte, MAX_CHUNK_SIZE); }

    ///
    bool file_segment_position::try_move_one_chunk()
    {
        size_t next_chunk_byte = this -> current_byte + get_chunk_size();
        if(next_chunk_byte < this -> info.end_byte)
        {
            this -> current_byte = next_chunk_byte;
            return true;
        }
        return false;
    }

    ///
    file_segment_state::file_segment_state(int sockfd, ssize_t* out_byte_count) :
        sockfd(sockfd),
        out_byte_count(out_byte_count)
    { this -> chunk_buffer = new char[MAX_CHUNK_SIZE]; }

    ///
    file_segment_state::~file_segment_state() { delete[] this -> chunk_buffer; }

    ///
    void file_segment_state::clear_buffer() { fill_n(this -> chunk_buffer, MAX_CHUNK_SIZE, '\0'); }

    ///
    file_segment_sendstate::file_segment_sendstate() :
        file_segment_state(-1, nullptr),
        fstr(nullptr)
    {}

    ///
    bool file_segment_sendstate::try_read_chunk()
    {
        if(this -> fstr == nullptr || !this -> fstr -> is_open())
            return false;

        this -> fstr -> read(this -> chunk_buffer, MAX_CHUNK_SIZE);
        if(this -> out_byte_count != nullptr)
            *(this -> out_byte_count) = fstr -> gcount();

        return !fstr -> failbit || fstr -> eofbit;
    }

    ///
    op_result file_segment_sendstate::try_send_chunk(size_t chunk_size)
    {
        if(this -> sockfd == -1)
            return op_result::failure_no_error;

        ssize_t sent_bytes = send(this -> sockfd, chunk_buffer, chunk_size, 0);
        op_result result = op_result::from_boolean(sent_bytes > -1);
        if(!result)
            return result;

        if(this -> out_byte_count != nullptr)
            *(this -> out_byte_count) = sent_bytes;
        return result;
    }

    ///
    file_segment_receivestate::file_segment_receivestate(int from_sockfd, ofstream* to_fstr, ssize_t* out_byte_count) :
        file_segment_state(from_sockfd, out_byte_count),
        fstr(to_fstr)
    {}

    ///
    op_result file_segment_receivestate::try_receive_chunk()
    {
        ssize_t received_bytes = recv(this -> sockfd, chunk_buffer, MAX_CHUNK_SIZE, 0);
        op_result result = op_result::from_boolean(received_bytes > -1);
        
        if(!result)
            return result;

        if(this -> out_byte_count != nullptr)
            *(this -> out_byte_count) = received_bytes;
        
        return op_result::success;
    }

    ///
    bool file_segment_receivestate::try_write_chunk(size_t chunk_size)
    {
        if(!this -> fstr -> good())
            return false;

        ssize_t original_pos = this -> fstr -> tellp();
        this -> fstr -> write(chunk_buffer, chunk_size);
        bool success = !this -> fstr -> fail();

        if(this -> out_byte_count != nullptr)
            *(this -> out_byte_count) = success ? ssize_t(this -> fstr -> tellp() - original_pos)
                                                : ssize_t(-1);
        return success;
    }

    /////
    //bool try_send_chunk(istream& from_fstr, int to_sockfd, char chunk_buffer[], size_t chunk_size, size_t* out_sent_bytes, int* error_code)
    //{
    //    if(!from_fstr.good())
    //        return false;
//
    //    from_fstr.read(chunk_buffer, chunk_size);
    //    size_t sent_bytes = send(to_sockfd, chunk_buffer, chunk_size, 0);
    //    if(fails_with_errno(sent_bytes == -1, error_code))
    //        return false;
//
    //    if(out_sent_bytes != nullptr)
    //        *out_sent_bytes = sent_bytes;
    //    return true;
    //}
//
    /////
    //bool try_receive_chunk(int from_sockfd, ostream& to_fstr, char chunk_buffer[], size_t chunk_size, size_t* out_received_bytes, int* error_code)
    //{
    //    if(!to_fstr.good())
    //        return false;
//
    //    size_t received_bytes = recv(from_sockfd, chunk_buffer, chunk_size, 0);
    //    
    //    if(fails_with_errno(received_bytes == -1, error_code))
    //        return false;
    //    else
    //        _debug_print("Received content: " + string(chunk_buffer, received_bytes + 1));
    //    to_fstr.write(chunk_buffer, received_bytes);
    //
    //    if(out_received_bytes != nullptr)
    //        *out_received_bytes = received_bytes;
    //    return true;
    //}

    ///
    FileSegment::FileSegment(int from_sockfd, ostream& segment_outfile, size_t start_byte, size_t end_byte) :
        from_sockfd(from_sockfd),
        segment_outfile(segment_outfile),
        current_byte(0),
        start_byte(start_byte),
        end_byte(end_byte)
    {}
}