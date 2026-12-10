#include "config.hpp"

#include <cstdint>
#include <fstream>

using namespace std;

namespace peer_to_peer::tracker
{
    ///
    optional<TrackerServerConfig> try_parse_sconfig(const string& filename)
    {
        ifstream fileStream(filename);
        if(!fileStream.is_open())
        {
            // Failed to open the specified file for reading
            return nullopt;
        }

        uint16_t intPort;
        string strDirectory;
        int deadPeerTimeout = 900;
        try
        {
            string strPort;

            // Port Number
            getline(fileStream, strPort);
            intPort = stoi(strPort);

            // Shared Directory
            getline(fileStream, strDirectory);

            // Dead peer timeout (optional third line; 15 minutes by default per the specification)
            string strTimeout;
            if(getline(fileStream, strTimeout) && !strTimeout.empty())
                deadPeerTimeout = stoi(strTimeout);
        }
        catch (...) 
        {
            // One of the options could not be parsed correctly
            fileStream.close();
            return nullopt;
        }

        fileStream.close();
        return TrackerServerConfig{
            intPort,
            strDirectory,
            deadPeerTimeout
        };
    }
}