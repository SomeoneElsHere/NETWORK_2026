#include "test_macros.hpp"

#include "md5_strings.cpp"
#include "peer_management.cpp"
#include "tracker_file_io.cpp"
#include "file_segmentation.cpp"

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
    try
    {
        while(true)
        {
            PROMPT("Enter test (or 'exit' to exit): ");

            if(input == "exit")
                break;
            else if(TEST_FUNCTIONS.find(input) == TEST_FUNCTIONS.end())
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
            int return_code = TEST_FUNCTIONS.find(input) -> second();
            cout << "Return code was " << return_code << endl;
        }

        return 0;
    }
    catch(exception e)
    {
        cerr << "An exception occurred: " << e.what() << endl;
        return 254;
    }
    catch(...)
    {
        cerr << "An unknown fatal error occurred." << endl;
        return 253;
    }
}