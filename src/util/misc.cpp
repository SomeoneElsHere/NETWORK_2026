#include "misc.hpp"

#include <filesystem>
#include <mutex>

#ifdef DEBUG_PRINT
#include <iostream>
#endif

using namespace std;
using namespace filesystem;

namespace peer_to_peer
{
    ///
    void _debug_print(const string& text)
    {
        #ifdef DEBUG_PRINT
        cout << "[DEBUG] " << text << endl;
        #endif
    }

    ///
    void _debug_print(string&& text)
    {
        #ifdef DEBUG_PRINT
        cout << "[DEBUG] " << text << endl;
        #endif
    }

    ///
    bool fails_with_errno(bool fail_condition, int* error_code)
    {
        if(fail_condition && error_code != nullptr)
            *error_code = errno;
      
        return fail_condition;
    }

    ///
    void wait_and_dispose_thread(thread*& t)
    {
        if(t == nullptr)
            return;

        // Wait for thread to complete
        mutex guardian;
        guardian.lock();
        if(t -> joinable())
        {
            t -> join();
        }

        delete t;
        t = nullptr;
        guardian.unlock();
    }

    ///
    bool try_exists_or_create_directory(const string& directory)
    {
        if(exists(directory))
        {
            if(!is_directory(directory))
            {
                _debug_print("An entry for '"+ directory +"' exists, but it is not a directory.");
                return false;
            }
        }
        else {
            _debug_print("'" + directory + "' does not exist. Attempting to create it...");
            if(!create_directory(directory))
            {
                _debug_print("Failed to create directory.");
                return false;
            }
        }

        return true;
    }
}