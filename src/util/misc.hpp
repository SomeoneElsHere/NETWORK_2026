#pragma once

#include <optional>
#include <string>
#include <thread>
#include <chrono>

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
     * Checks if a fail condition passed, and if it did, sets an error code pointer if one was specified
     * @param fail_condition The result of the fail condition
     * @param error_code The memory location to store the error code, if the fail condition passes
     * @return false if fail_condition is true; otherwise, true
     */
    bool check_for_error(bool fail_condition, int* error_code);

    /**
     * Joins a heap-allocated thread, if possible.
     * Afterwards, destroy the heap-allocated thread and replace the pointer value with nullptr.
     * @param t The pointer at which the thread to join and then delete is stored.
     */
    void wait_and_dispose_thread(thread*& t);
}