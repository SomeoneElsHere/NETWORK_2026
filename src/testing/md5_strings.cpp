#include "test_macros.hpp"

#include "util/md5.hpp"

#include <fstream>
#include <iostream>
#include <optional>
#include <string>

using namespace std;
using namespace peer_to_peer;

namespace testing
{
    /// Test method that demonstrates the ability to compute the MD5 hash of a string and streams
    int md5_strings()
    {
        // MD5 Hash
        PROMPT("Filename (for MD5 hash): ");
        string md5_hash = md5_of_file(input);

        cout << "Hash of string: " << md5_hash << endl;

        const string fname = "temp";
        ofstream fileStream(fname);
        if(!fileStream.is_open())
        {
            // Failed to open the specified file for reading
            return 2;
        }

        fileStream.write(input.c_str(), input.length());
        fileStream.close();

        optional<string> md5Str = md5_of_file(fname);
        if(md5Str.has_value())
            cout << "Hash of file: " << md5Str.value() << endl;
        else
        {
            cout << "File could not be converted to MD5 hash." << endl;
            return 1;
        }

        return 0;
    }
}