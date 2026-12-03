#include "test_macros.hpp"

#include "file_transfer.cpp"
#include "md5_strings.cpp"
#include "peer_management.cpp"
#include "tracker_file_io.cpp"

#include <map>
#include <string>

using namespace std;
using namespace testing;

static const map<string, int(*)()> TEST_FUNCTIONS = {
    {"tracker_file_reading", tracker_file_reading},
    {"tracker_file_writing", tracker_file_writing},
    {"md5_strings", md5_strings},
    {"peer_management", peer_management},
    {"file_sender", file_sender},
    {"file_receiver", file_receiver}
};

int md5_strings();

/// Program used for testing utility methods and other code without peer/tracker
int main()
{
    PROMPT("Enter test: ");
    if(TEST_FUNCTIONS.find(input) == TEST_FUNCTIONS.end())
    {
        string err_msg = "Invalid test function name. Valid test functions include:\n";

        bool needs_sep = false;
        for(auto key_pair = TEST_FUNCTIONS.begin(); key_pair != TEST_FUNCTIONS.end(); key_pair++)
        {
            if(needs_sep)
                err_msg += ",\n";

            err_msg += key_pair -> first;
            needs_sep = true;
        }
        cerr << err_msg << endl;
        return 255;
    }
    return TEST_FUNCTIONS.find(input) -> second();
}