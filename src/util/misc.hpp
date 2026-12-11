#pragma once

#include <chrono>
#include <string>
#include <thread>

using namespace std;
using namespace std::chrono;

namespace peer_to_peer
{
    /**
     * A duration of time used for thread loops
     */
    typedef duration<long, ratio<1, 1000>> loop_rate_t;

    /**
     * If the DEBUG_PRINT macro is set, prints a string to the standard output.
     * Otherwise, does nothing.
     * @param text A reference to the string to be printed
     */
    void _debug_print(const string& text);
    
    /**
     * If the DEBUG_PRINT macro is set, prints a string to the standard output.
     * Otherwise, does nothing.
     * @param text The rvalue string to be printed
     */
    void _debug_print(string&& text);
    
    /**
     * Evaluates a boolean representing a failure condition and, if true, sets an error code pointer if one was specified
     * @param fail_condition The result of the failure condition
     * @param error_code The memory location to store the error code, if the failure condition passes
     * @return The value of the failure condition
     */
    bool fails_with_errno(bool fail_condition, int* error_code);

    /**
     * Joins a heap-allocated thread, if possible.
     * Afterwards, destroy the heap-allocated thread and replace the pointer value with nullptr.
     * @param t The pointer at which the thread to join and then delete is stored.
     */
    void wait_and_dispose_thread(thread*& t);

    /**
     * Checks if a directory exists. If it doesn't, attempts to create it.
     * @param directory The directory to ensure exists
     * @return false if the directory does not exist and could not be created (or if a regular file with the directory's name existed); otherwise, true
     */
    bool try_exists_or_create_directory(const string& directory);
}