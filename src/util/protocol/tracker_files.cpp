#include "tracker_files.hpp"

#include "util/core.hpp"
#include "util/networking/misc.hpp"
#include "util/md5.hpp"
#include "util/strings.hpp"

#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace std;
using namespace std::filesystem;

namespace peer_to_peer
{
    /* Adapted from Jankatay's "trackerfile.hpp" */

    ///
    list<string> list_trackers(const string& target_folder)
    {
        // init
        list<string> ret;
        error_code ferr_status = error_code();
        directory_iterator files = directory_iterator(target_folder, ferr_status);
        if(ferr_status)
            return ret;

        // go through and parse
        int idx = 0;
        for(directory_entry file : files) {
            if(!file.is_regular_file())
                continue;
            fstream fs(file.path());

            TrackerFile tf;
            if(!TrackerFile::try_parse_from_stream(fs, &tf))
                continue;

            ret.push_back(tf.get_quick_string());
        }
    
        // finish
        return ret;
    }

    /* Alternate version of TrackerFile class */

    ///
    bool try_parse_peer_from_ut_args(vector<string> args, PeerInfo* out_peer)
    {
        // Peer IP Address & Port
        peer_identity peer_id;
        if(peer_identity::try_create_from_strings(args[0], args[1], &peer_id))
            return false;

        // Start Byte
        if(!valid_uint(args[2]))
            return false;

        // End Byte
        if(!valid_uint(args[3]))
            return false;

        if(out_peer != nullptr)
        {
            *out_peer = PeerInfo{
                peer_id,
                stoul(args[2]),
                stoul(args[3]),
                time(NULL)
            };
        }

        return true;
    }

    ///
    const string TrackerFile::FILE_EXTENSION = ".track";

    ///
    TrackerFile::TrackerFile() :
        filename("."),
        filesize(0),
        description(nullopt),
        md5(md5_of_string("").value()),
        peers(map<peer_identity, PeerInfo>())
    {}

    ///
    TrackerFile::TrackerFile(string filename, size_t filesize, optional<string> description, string md5, vector<PeerInfo> peers) :
        filename(filename),
        filesize(filesize),
        description(description),
        md5(md5),
        peers(map<peer_identity, PeerInfo>())
    {
        for(PeerInfo pinf : peers) {
            this -> peers.insert_or_assign(
                pinf.net_identity,
                pinf
            );
        }
    }

    const string KEY_FILENAME = "Filename";
    const string KEY_FILESIZE = "Filesize";
    const string KEY_DESCRIPTION = "Description";
    const string KEY_MD5 = "MD5";

    ///
    bool TrackerFile::try_parse_from_ct_args(vector<string> args, TrackerFile* out_trackerfile)
    {
        // Filesize
        if(!valid_uint(args[1]))
            return false;

        // MD5 Hash
        if(!valid_md5(args[3]))
            return false;

        // Peer IP Address & Port
        peer_identity peer_id;
        if(!peer_identity::try_create_from_strings(args[4], args[5], &peer_id))
            return false;

        if(out_trackerfile != nullptr)
        {
            size_t filesize = stoul(args[1]);

            PeerInfo pinf;
            pinf.net_identity = peer_id;
            pinf.start_byte = 0;
            pinf.end_byte = filesize;
            pinf.time_stamp = time(NULL);

            vector<PeerInfo> pinfs;
            pinfs.push_back(pinf);

            *out_trackerfile = TrackerFile(
                args[0],
                filesize,
                args[2],
                args[3],
                pinfs
            );
        }

        return true;
    }

    /**
     * Attempts to parse one line of a tracker file being read from an input stream
     * @param stream The stream to scan characters through
     * @param out_key A reference to the parsed key
     * @param out_values A reference to all parsed values
     * @return true if the line was parsed correctly; otherwise, false
     */
    bool try_parse_line(istream& stream, string& out_key, vector<string>& out_values)
    {
        string next_str;

        // Initialize outputs
        out_key = "";
        out_values = vector<string>();

        bool empty_line = true;
        char next_c, last_c = '\0';
        bool parseable = true;

        while(stream.get(next_c))
        {
            if(next_c == '\n' || next_c == '\r')
            {
                // End of the line, stop reading characters
                break;
            }
            else if(next_c == TrackerFile::CH_COMMENT)
            {
                // Read remaining characters until next newline
                parseable = false;
            }

            if(parseable)
            {
                if(next_c == TrackerFile::CH_KEY_DELIMITER)
                {
                    if(out_key.empty())
                    {
                        out_key = next_str;
                    }
                    else
                    {
                        out_values.push_back(next_str);
                    }

                    next_str = "";
                }
                else if(!isspace(next_c))
                {
                    next_str += next_c;
                }
                empty_line = false;
                //else if(last_c != TrackerFile::CH_KEY_DELIMITER && out_values.empty())
                //{
                //    // Spaces only valid after first delimiter
                //    return false;
                //}
            }
            
            // Save last read character before reading next one
            last_c = next_c;
        }

        // Add last string onto value set
        if(!next_str.empty())
        {
            if(out_key.empty())
                return false;

            out_values.push_back(next_str);
        }

        // Only a key and equals sign are required for a line to be considered correct
        if(!empty_line && out_key.empty())
            return false;

        return true;
    }

    const int PINF_IND_PORT = 0;
    const int PINF_IND_BYTE_START = 1;
    const int PINF_IND_BYTE_END = 2;
    const int PINF_IND_TIMESTAMP = 3;

    ///
    bool TrackerFile::try_parse_from_stream(istream& stream, TrackerFile* out_trackerfile)
    {
        if(!stream.good())
        {
            // Stream is not readable
            //if(out_trackerfile != nullptr)
            //    *out_trackerfile = nullopt;
            return false;
        }

        optional<string> filename = nullopt;
        optional<size_t> filesize = nullopt;
        optional<string> description = nullopt;
        optional<string> md5 = nullopt;
        vector<PeerInfo> peers;

        string key;
        vector<string> values;

        PeerInfo next_peer;

        bool allRequiredFields = false;
        bool descriptionKeyPresent = false;

        while(!stream.eof())
        {
            if(!try_parse_line(stream, key, values))
            {
                // Malformed line
                return false;
            }

            // Skip line
            if(key.empty() && values.empty())
                continue;

            if(key == KEY_FILENAME)
            {
                // Filename is required
                if(values.empty())
                    return false;

                // Filename
                filename = values[0];

                if(filesize.has_value() && md5.has_value() && descriptionKeyPresent)
                    allRequiredFields = true;
            }
            else if(key == KEY_FILESIZE)
            {
                // Filesize is required
                if(values.empty())
                    return false;

                // Filesize
                filesize = stoul(values[0]);

                if(filename.has_value() && md5.has_value() && descriptionKeyPresent)
                    allRequiredFields = true;
            }
            else if(key == KEY_DESCRIPTION)
            {
                // Description (optional)
                if(!values.empty())
                    description = values[0];

                descriptionKeyPresent = true;
                if(filename.has_value() && filesize.has_value() && md5.has_value())
                    allRequiredFields = true;
            }
            else if(key == KEY_MD5)
            {
                // MD5 hash is required
                if(values.empty())
                    return false;

                // MD5 hash
                md5 = values[0];

                if(filename.has_value() && filesize.has_value() && descriptionKeyPresent)
                    allRequiredFields = true;
            }
            else if(allRequiredFields && values.size() == 4)
            {
                // Verify that the IP address and port strings are valid
                peer_identity peer_id;
                if(peer_identity::try_create_from_strings(key, values[0], &peer_id))
                    return false;

                // Peer information
                next_peer = PeerInfo{
                    peer_id,
                    (size_t)stoi(values[PINF_IND_BYTE_START]),
                    (size_t)stoi(values[PINF_IND_BYTE_END]),
                    stol(values[PINF_IND_TIMESTAMP])
                };

                peers.push_back(next_peer);
                next_peer = PeerInfo();
            }
            else {
                // Invalid key
                return false;
            }
        }

        if(!allRequiredFields)
        {
            // At least one missing required field
            //if(out_trackerfile != nullptr)
            //    *out_trackerfile = nullopt;
            return false;
        }

        if(out_trackerfile != nullptr)
        {
            *out_trackerfile = TrackerFile(
                filename.value(),
                filesize.value(),
                description,
                md5.value(),
                peers
            );
        }
        
        return true;
    }

    /**
     * Attempts to write a line of a tracker file containing a key-value pair to an output stream
     * @param stream The stream to write the line to
     * @param key A reference to the key to be written
     * @param value The string representation of the value to be written
     * @return true if the line was able to be written; otherwise, false
     */
    bool try_write_kvp(ostream& stream, const string& key, string&& value)
    {
        stream.write(key.c_str(), key.length());
        stream.put(TrackerFile::CH_KEY_DELIMITER);
        stream.put(' ');
        stream.write(value.c_str(), value.length());
        stream.put('\n');

        return !stream.fail();
    }

    /**
     * Attempts to write a commented line to an output stream
     * @param stream The stream to write the comment to
     * @param comment The characters that follow the comment delimiter ('#')
     * @return true if the commented line was able to be written; otherwise, false
     */
    bool try_write_comment(ostream& stream, string&& comment)
    {
        stream.put(TrackerFile::CH_COMMENT);
        stream.write(comment.c_str(), comment.length());
        stream.put('\n');

        return !stream.fail();
    }

    /**
     * Attempts to write a line of a tracker file containing peer information to an output stream
     * @param stream The stream to write the line to
     * @param peer The peer information to be written
     * @return true if the line containing peer information was able to be written; otherwise, false
     */
    bool try_write_peerinfo(ostream& stream, PeerInfo& peer)
    {
        // IP Address
        string ipv4 = peer.net_identity.get_ipv4_address_string();
        stream.write(ipv4.c_str(), ipv4.length());
        stream.put(TrackerFile::CH_KEY_DELIMITER);

        // Port
        string num_str = to_string(peer.net_identity.get_port());
        stream.write(num_str.c_str(), num_str.length());
        stream.put(TrackerFile::CH_KEY_DELIMITER);
        
        // Start Byte
        num_str = to_string(peer.start_byte);
        stream.write(num_str.c_str(), num_str.length());
        stream.put(TrackerFile::CH_KEY_DELIMITER);
        
        // End Byte
        num_str = to_string(peer.end_byte);
        stream.write(num_str.c_str(), num_str.length());
        stream.put(TrackerFile::CH_KEY_DELIMITER);

        // Timestamp
        num_str = to_string(peer.time_stamp);
        stream.write(num_str.c_str(), num_str.length());

        return !stream.fail();
    }

    ///
    bool TrackerFile::try_write_to_stream(ostream& stream) const
    {
        if(!stream.good())
        {
            // Stream is not writable
            return false;
        }

        // Filename
        if(!try_write_kvp(stream, KEY_FILENAME, this -> get_filename()))
            return false;

        // Filesize
        if(!try_write_kvp(stream, KEY_FILESIZE, to_string(this -> get_filesize())))
            return false;

        // Description (optional, defaults to empty)
        if(!try_write_kvp(stream, KEY_DESCRIPTION, this -> get_description().value_or("")))
            return false;

        // MD5 hash
        if(!try_write_kvp(stream, KEY_MD5, this -> get_md5()))
            return false;

        // Peer list comment
        if(!try_write_comment(stream, "list of peers follows next"))
            return false;

        // Peer information
        for(std::pair<const peer_identity, PeerInfo> pinf : this -> peers)
        {
            if(!try_write_peerinfo(stream, pinf.second))
                return false;
            stream.put('\n');
        }

        return true;
    }

    ///
    string TrackerFile::get_filename() const { return this -> filename; }

    ///
    size_t TrackerFile::get_filesize() const { return this -> filesize; }

    ///
    optional<string> TrackerFile::get_description() const { return this -> description; }

    ///
    string TrackerFile::get_md5() const { return this -> md5; }

    ///
    vector<PeerInfo> TrackerFile::get_peers() const
    {
        vector<PeerInfo> peers;
        peers.reserve(this -> peers.size());

        for(pair<const peer_identity, PeerInfo> peer : this -> peers)
            peers.push_back(peer.second);
        return peers;
    }

    ///
    string TrackerFile::get_quick_string()
    {
        if(this -> quickstring.empty())
            this -> quickstring = this -> filename + " " + to_string(this -> filesize) + " " + this -> md5;

        return this -> quickstring;
    }

    ///
    string TrackerFile::get_tracker_filename(optional<string> shared_directory) const
    {
        string result = this -> filename + FILE_EXTENSION;
        if(shared_directory.has_value() && !shared_directory -> empty())
            result = shared_directory.value() + "/" + result;
        return result;
    }

    ///
    optional<PeerInfo> TrackerFile::try_get_peer(peer_identity&& peer_identity) const
    {
        auto peer_it = this -> peers.find(peer_identity);
        if(peer_it != this -> peers.end())
        {
            return peer_it -> second;
        }
        return nullopt;
    }

    ///
    optional<PeerInfo> TrackerFile::try_get_peer(const string& peer_addr, const uint16_t& peer_port) const
    {
        peer_identity peer_id;
        if(!peer_identity::try_create_from_ip_string(peer_addr, peer_port, &peer_id))
            return nullopt;

        return this -> try_get_peer(std::move(peer_id));
    }

    ///
    bool TrackerFile::try_add_peer(PeerInfo&& peer)
    {
        // Don't add it if it already exists
        if(this -> peers.find(peer.net_identity) == this -> peers.end())
        {
            this -> peers.insert_or_assign(peer.net_identity, peer);
            return true;
        }

        return false;
    }

    ///
    bool TrackerFile::try_add_peer(const PeerInfo& peer)
    {
        // Convert reference to rvalue format
        return try_add_peer(PeerInfo(peer));
    }

    ///
    bool TrackerFile::try_remove_peer(peer_identity&& peer_identity)
    {
        // Don't remove it if it doesn't exists
        auto peer_it = this -> peers.find(peer_identity);
        if(peer_it != this -> peers.end())
        {
            this -> peers.erase(peer_it);
            return true;
        }

        return false;
    }

    ///
    bool TrackerFile::try_remove_peer(const string& peer_addr, const uint16_t& peer_port)
    {
        peer_identity peer_id;
        if(!peer_identity::try_create_from_ip_string(peer_addr, peer_port, &peer_id))
            return false;
        
        // Convert reference to rvalue format
        return this -> try_remove_peer(std::move(peer_id));
    }

    ///
    bool TrackerFile::try_update_peer(PeerInfo&& peer)
    {
        // Don't update it if it doesn't exist
        if(this -> peers.find(peer.net_identity) != this -> peers.end())
        {
            this -> peers[peer.net_identity] = std::move(peer);
            return true;
        }

        return false;
    }

    ///
    bool TrackerFile::try_update_peer(const PeerInfo& peer)
    {
        // Don't update it if it doesn't exist
        if(this -> peers.find(peer.net_identity) != this -> peers.end())
        {
            PeerInfo& old_peer = this -> peers[peer.net_identity];
            old_peer.start_byte = peer.start_byte;
            old_peer.end_byte = peer.end_byte;
            old_peer.time_stamp = peer.time_stamp;
            return true;
        }

        return false;
    }
}