#include "test_macros.hpp"

#include "util/core.hpp"
#include "util/protocol/tracker_files.hpp"
#include "util/md5.hpp"

#include <fstream>
#include <iostream>
#include <optional>
#include <string>

using namespace std;
using namespace peer_to_peer;

namespace testing
{
    /// Test method that demonstrates parsing a TrackerFile object from a file
    int tracker_file_reading()
    {
        PROMPT("Filename: ");
        string fname = input + TrackerFile::FILE_EXTENSION;

        optional<string> md5Str = md5_of_file(fname);
        if(md5Str.has_value())
            cout << "Computed MD5 hash is: " << md5Str.value() << endl;

        cout << endl;
        ifstream fileStream(fname);
        if(!fileStream.is_open())
        {
            // Failed to open the specified file for reading
            return 1;
        }

        TrackerFile t_file;
        if(TrackerFile::try_parse_from_stream(fileStream, &t_file))
        {
            cout << "Filename: " << t_file.get_filename() << endl;
            cout << "Filesize: " << t_file.get_filesize() << " bytes" << endl;
            cout << "Description: " << t_file.get_description().value_or("") << endl;
            cout << "MD5: " << t_file.get_md5() << endl << endl;

            for(PeerInfo pinf : t_file.get_peers())
            {
                cout << "---" << endl;
                cout << "IP Address: " << pinf.net_identity.get_ipv4_address_string() << endl;
                cout << "Port: " << pinf.net_identity.get_port() << endl;
                cout << "Start Byte: " << pinf.start_byte << endl;
                cout << "End Byte: " << pinf.end_byte << endl;
                cout << "Timestamp: " << pinf.time_stamp << endl;
            }
        }
        else
        {
            cout << "Tracker file was improperly formatted." << endl;
        }
        fileStream.close();

        return 0;
    }

    /// Test method that demonstrates writing the contents of a TrackerFile object to a file
    int tracker_file_writing()
    {
        // Filename
        PROMPT("Filename: ");
        string filename = input;

        // Filesize
        PROMPT("Filesize: ");
        size_t filesize = stoul(input);

        // Description
        PROMPT("Description: ");
        optional<string> description = nullopt;
        if(!input.empty())
            description = input;

        // MD5 Hash
        PROMPT("Content (for MD5 hash): ");
        string md5_hash = md5_of_string(input).value_or("");

        vector<PeerInfo> peers;
        while(true)
        {
            input.clear();
            while(input != "Y" && input != "N")
            {
                PROMPT("Add peer? [Y/N] ");
            }

            if(input == "N")
                break;

            // IP Address
            PROMPT("IP Address: ");
            string ip_addr = input;

            // Port
            PROMPT("Port: ");
            string port_str = input;

            peer_identity peer_id;
            if(peer_identity::try_create_from_strings(ip_addr, port_str, &peer_id))
            {
                cout << "Invalid IP address and/or port." << endl;
                continue;
            }

            // Start Byte
            PROMPT("Start Byte: ");
            size_t startbyte = stoi(input);

            // End Byte
            PROMPT("End Byte: ");
            size_t endbyte = stoi(input);

            // Timestamp
            time_t timestamp = time(NULL);

            peers.push_back(
                PeerInfo
                {
                    peer_id,
                    startbyte,
                    endbyte,
                    timestamp
                }
            );
        }

        TrackerFile tf(
            filename,
            filesize,
            description,
            md5_hash,
            peers
        );

        string fname = filename + TrackerFile::FILE_EXTENSION;

        ofstream fileStream(fname);
        if(!fileStream.is_open())
        {
            // Failed to open the specified file for reading
            return 1;
        }

        if(!tf.try_write_to_stream(fileStream))
        {
            cout << "Failed to write the tracker file." << endl;
            return 1;
        }

        return 0;
    }
}

