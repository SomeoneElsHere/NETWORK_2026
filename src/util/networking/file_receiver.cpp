#include "file_receiver.hpp"

#include "util/misc.hpp"
#include "util/networking/file_transfer.hpp"

#include <sys/socket.h>

using namespace std;
using namespace peer_to_peer;

namespace peer_to_peer::file_transfer
{
    ///
    FileReceiver::FileReceiver(int receive_sockfd, const ostream& write_to) :
        receive_sockfd(receive_sockfd),
        write_to(write_to)
    {}

    ///
    bool FileReceiver::try_receive_info(int* error_code)
    {
        transfer_file_info received_fileinfo;
        int received_bytes = recv(
            this -> receive_sockfd,
            (void*)&received_fileinfo,
            sizeof(received_fileinfo),
            0
        );
        if(fails_with_errno(received_bytes < 0, error_code))
            return false;

        this -> fileinfo = received_fileinfo;
        return true;
    }
}