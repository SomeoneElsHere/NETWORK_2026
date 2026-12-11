#include "test_macros.hpp"

#include "peer/file_downloader.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/core.hpp"
#include "util/networking/misc.hpp"
#include "util/protocol/commands.hpp"
#include "util/md5.hpp"
#include "util/misc.hpp"
#include "util/protocol/tracker_files.hpp"

// C++ Standard Library
#include <cstdint>
#include <fstream>
#include <iostream>

// Unix Specification
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>


using namespace std;
using namespace peer_to_peer;

const int address_reusable_setting = 1;
socklen_t sockaddr_size = sizeof(sockaddr);
int error_code_store;
int step_result;

namespace testing
{
    /// Handles the result of a step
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

// No try-finally, no easy gotos, so this is what I'm left with.
#define CLOSE_FSTR if(fstr.is_open()) fstr.close();
#define CLOSE_TOFSTR if(to_fstr -> is_open()) {to_fstr -> close(); delete to_fstr;}
#define CLOSE_RECEIVER_FD if(receiver_sockfd != -1) shutdown(receiver_sockfd, SHUT_RDWR); receiver_sockfd = -1;
#define CLOSE_SENDER_FD if(sender_sockfd != -1) shutdown(sender_sockfd, SHUT_RDWR); sender_sockfd = -1;
#define CLOSE_LISTEN_FD if(sockfd != -1) close(sockfd); sockfd = -1;

    /// Test method that demonstrates the ability to send files to a host
    int file_sender()
    {
        PROMPT("Enter port: ");
        uint16_t port = stoi(input);

        int sockfd;
        STEP_BEGIN(step_open_socket(sockfd))
            CLOSE_LISTEN_FD
        STEP_END

        sockaddr_in bind_address = peer_identity(INADDR_ANY, port).as_socket_address();
        
        STEP_BEGIN(step_setsockopt(sockfd))
            CLOSE_LISTEN_FD
        STEP_END

        STEP_BEGIN(step_bind_socket(&bind_address, sockfd))
            CLOSE_LISTEN_FD
        STEP_END

        STEP_BEGIN(step_listen_on_socket(sockfd))
            CLOSE_LISTEN_FD
        STEP_END

        cout << "Waiting for connection..." << endl;

        sockaddr receiver_addr;
        int receiver_sockfd;
        STEP_BEGIN(step_accept(sockfd, &receiver_addr, receiver_sockfd))
            CLOSE_LISTEN_FD
        STEP_END
        CLOSE_LISTEN_FD

        // -- Start FileSender usage --

        ssize_t sent_bytes;
        file_segment_sendstate state;
        state.sockfd = receiver_sockfd;
        state.out_byte_count = &sent_bytes;

        char buffer[MAX_MESSAGE_BUFFER_SIZE];
        //char chunk_buffer[MAX_CHUNK_SIZE];
        command_instance received_cmd;
        receive_result recv_result;
        while(true)
        {   
            fill_n(buffer, MAX_MESSAGE_BUFFER_SIZE, '\0');
            int received_bytes = recv(
                receiver_sockfd,
                buffer,
                MAX_MESSAGE_BUFFER_SIZE,
                0
            );

            cout << "Received bytes: " << received_bytes << endl;
            cout << string(buffer, received_bytes) << endl;

            if(received_bytes == 0)
                break;
            else STEP_BEGIN(received_bytes > 0)
                CLOSE_RECEIVER_FD
            STEP_END

            STEP_BEGIN(try_get_command(buffer, received_bytes, &received_cmd))
                cout << "Invalid command string." << endl;
                CLOSE_RECEIVER_FD
            STEP_END

            STEP_BEGIN(received_cmd.name == "GET")
                cout << "Invalid command." << endl;
                CLOSE_RECEIVER_FD
            STEP_END

            file_segment_info f_info{
                received_cmd.arguments[0],
                stoul(received_cmd.arguments[1]),
                stoul(received_cmd.arguments[2])
            };

            STEP_BEGIN(f_info.total_bytes() <= MAX_CHUNK_SIZE)
                CLOSE_RECEIVER_FD
            STEP_END

            ifstream fstr(f_info.filename);
            STEP_BEGIN(fstr.is_open())
                cout << "File could not be opened for reading.";
                CLOSE_RECEIVER_FD
            STEP_END
            state.fstr = &fstr;
            fstr.ignore(f_info.start_byte);

            state.clear_buffer();
            STEP_BEGIN(state.try_read_chunk() && state.try_send_chunk(f_info.total_bytes()))
                cout << "File chunk could not be sent." << endl;
                CLOSE_RECEIVER_FD
                CLOSE_FSTR
            STEP_END
            CLOSE_FSTR
        }

        // -- End FileSender usage --
        CLOSE_RECEIVER_FD
        return 0;
    }

    #define APPEND_TO_TXTSTREAM(istr, txt) { string txtstr = txt; istr.write(txtstr.c_str(), txtstr.length()); }

    /// Test method that demonstrates the ability to receive files from a host
    int file_receiver_old()
    {
        PROMPT("Enter filename: ");
        string filename = input;
        ifstream fstr(filename + TrackerFile::FILE_EXTENSION);
        STEP_BEGIN(fstr.is_open())
            cout << "Tracker file could not be opened for reading.";
        STEP_END

        TrackerFile t_file;
        STEP_BEGIN(TrackerFile::try_parse_from_stream(fstr, &t_file))
            cout << "Tracker file could not successfully be opened for reading.";
            CLOSE_FSTR
        STEP_END
        CLOSE_FSTR

        cout << "Tracker file successfully loaded." << endl;
        
        vector<PeerInfo> peers = t_file.get_peers();
        STEP_BEGIN(!peers.empty())
            cout << "Tracker file contained no peers." << endl;
        STEP_END
        PeerInfo& first_peer = peers[0];

        sockaddr_in sender_addr = first_peer.net_identity.as_socket_address();
        //STEP_BEGIN(try_create_socket_address(first_peer.port, first_peer.addr, &sender_addr))
        //    cout << "Invalid IP address/port format." << endl;
        //STEP_END

        int sender_sockfd;
        STEP_BEGIN(step_open_socket(sender_sockfd))
            cout << "Failed to open socket." << endl;
        STEP_END

        STEP_BEGIN(step_connect(sender_sockfd, (sockaddr*)&sender_addr))
            cout << "Failed to bind socket." << endl;
            CLOSE_SENDER_FD
        STEP_END

        // -- Start FileReceiver usage
        ofstream* to_fstr = new ofstream(filename);
        STEP_BEGIN(to_fstr -> is_open())
            cout << "Failed to open destination file." << endl;
            CLOSE_SENDER_FD
            CLOSE_FSTR
        STEP_END
        
        ostringstream cmd_stream;

        file_segment_info info{
            filename,
            0,
            t_file.get_filesize()
        };
        
        size_t current_byte = info.start_byte;
        file_segment_position byte_pos(info, current_byte);

        ssize_t received_bytes;
        file_segment_receivestate state(sender_sockfd, to_fstr, &received_bytes);

        do
        {
            cmd_stream.str(string());
            cmd_stream.put(CH_COMMAND_OPEN);
            APPEND_TO_TXTSTREAM(cmd_stream, "GET ");
            APPEND_TO_TXTSTREAM(cmd_stream, info.filename);
            cmd_stream.put(' ');
            APPEND_TO_TXTSTREAM(cmd_stream, to_string(current_byte));
            cmd_stream.put(' ');
            APPEND_TO_TXTSTREAM(cmd_stream, to_string(byte_pos.get_chunk_end()));
            cmd_stream.put(CH_COMMAND_CLOSE);

            string cmd_string;
            cmd_string = cmd_stream.str();
            int sent_bytes = send(sender_sockfd, cmd_string.c_str(), cmd_string.length(), 0);
            STEP_BEGIN(sent_bytes > 0)
                cout << "Failed to send command: " << to_string(errno) << endl;
                CLOSE_SENDER_FD
                CLOSE_TOFSTR
            STEP_END
            
            state.clear_buffer();
            STEP_BEGIN(state.try_receive_chunk().store_errno_at(&error_code_store) && state.try_write_chunk(received_bytes))
                cout << "Failed to receive chunk: " << to_string(error_code_store) << endl;
                CLOSE_SENDER_FD
                CLOSE_TOFSTR
            STEP_END
            ret_code -= 2;
        }
        while(byte_pos.try_move_one_chunk());

        // -- End FileReceiver usage

        CLOSE_TOFSTR
        CLOSE_SENDER_FD
        return 0;
    }

    /// Test method that demonstrates the ability to receive files from a host
    int file_receiver()
    {
        PROMPT("Enter filename: ");
        string filename = input;
        ifstream fstr(filename + TrackerFile::FILE_EXTENSION);
        STEP_BEGIN(fstr.is_open())
            cout << "Tracker file could not be opened for reading.";
        STEP_END

        TrackerFile t_file;
        STEP_BEGIN(TrackerFile::try_parse_from_stream(fstr, &t_file))
            cout << "Tracker file could not successfully be opened for reading.";
            CLOSE_FSTR
        STEP_END
        CLOSE_FSTR

        cout << "Tracker file successfully loaded." << endl;
        
        vector<PeerInfo> peers = t_file.get_peers();
        STEP_BEGIN(!peers.empty())
            cout << "Tracker file contained no peers." << endl;
        STEP_END
        PeerInfo& first_peer = peers[0];

        sockaddr_in sender_addr = first_peer.net_identity.as_socket_address();

        //op_result r = try_create_socket_address(first_peer.port, first_peer.addr, &sender_addr)
        //                .store_errno_at(&error_code_store);
//
        //STEP_BEGIN(r)
        //    cout << "Invalid IP address/port format." << endl;
        //STEP_END
        
        // -- Start FileReceiver usage

        MTFileDownloader file_downloader(t_file, "shared");
        file_segment_info info{
            filename,
            0,
            t_file.get_filesize()
        };

        file_downloader.peer_manager = new MTFAPeerManager(&file_downloader);
        file_downloader.peer_manager -> start_managing();

        STEP_BEGIN(file_downloader.peer_manager -> try_open_segment_peer_connection(sender_addr, info))
            cout << "Failed to open peer segment connection." << endl;
        STEP_END
        
        while(file_downloader.peer_manager -> get_worker_count() > 0) {} // Wait until peer worker finishes.

        return 0;
    }
}