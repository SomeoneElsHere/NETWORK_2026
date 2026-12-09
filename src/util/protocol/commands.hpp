#pragma once

#include <mutex>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

namespace peer_to_peer
{   
    /// The character used to denote the beginning of a command string
    static constexpr char CH_COMMAND_OPEN = '<';

    /// The character used to denote the ending of a command string
    static constexpr char CH_COMMAND_CLOSE = '>';

    /// The string used as a prefix for response for commands such as REQ LIST and GET
    static const string COMMAND_RESPONSE_PREFIX = "REP ";

    /// The result string for a command that is successfully executed
    static const string COMMAND_RESULT_SUCCESS = "succ";

    /// The result string for a command that failed for a file-related reason
    static const string COMMAND_RESULT_FILE_ERROR = "ferr";

    /// The result string for a command that failed for a non-file-related reason
    static const string COMMAND_RESULT_FAIL = "fail";

    /// The command string for GET requests
    static const string COMMAND_GET = "GET";

    /// A command issued by a user and parsed from a string
    typedef struct command_instance
    {
        /// The name of the command that was sent
        string name;

        /// A pointer to the arguments of the command that were sent
        vector<string> arguments;

        /**
         * Attempts to write the string representation of this command instance to an output stream
         * @param to_str The output stream to write to
         * @return true if the stream was successfully written to; otherwise, false
         */
        bool try_write_to(ostream& to_str) const;

        /**
         * Creates the string representation of this command instance
         * @return The string representation of this command instance
         */
        string as_string() const;

    } command_instance;

    /**
     * An object that takes in raw strings sent over networking and converts them into separated "message" strings
     */
    class EncapsulatedMessageQueue
    {
        private:
            /// The mutex used to ensure that received messages aren't interfered with
            mutex queue_lock;

            /// The object that stores message data
            vector<string> msg_queue;

            /// The object that receives raw character inputs and turns them into messages
            ostringstream msg_receiver;

            /// Whether the message receiver is currently positioned within a pair of angled-brackets
            bool encapsulated;

        public:
            /**
             * Instantiates a new, empty encapsulated message queue
             */
            EncapsulatedMessageQueue();

            /**
             * Determines whether this message queue has messages to be dequeued
             * @return true if at least one message is present
             */
            bool has_message();

            /**
             * Parses a raw string as individual, encapsulated messages
             * @param raw_string A pointer to the buffer containing the raw message string to parse
             * @param string_length The number of characters present in the raw message string
             */
            void parse_raw_string(const char* raw_string, const size_t& string_length);

            /**
             * Dequeues a message, if there is one
             * @param out_message The location in memory to store the dequeued message, if one is found; pass nullptr to discard the dequeued message string
             * @return true if there was a message to be dequeued; otherwise, false
             */
            bool try_dequeue_message(string* out_message);

            /**
             * Dequeues a message, if there is one, and attempts to parse it as a command
             * @param out_command The location in memory to store the command instance, if one is found and parsed; pass nullptr to discard the dequeued message string
             * @return 1 if a message was dequeued and parsed as a command instance without issue; 0 if there was no message to be dequeued; -1 if a message was to be dequeued but was unable to be parsed as a message
             */
            int try_dequeue_command(command_instance* out_command);
    };

    /**
     * Attempts to parse a command instance from a raw char buffer
     * @param buffer The buffer to attempt to parse a command instance from
     * @param length The length of the buffer
     * @param out_command The memory location to store the parsed command instance; pass nullptr to skip creation of the command instance
     * @return true if the span of characters contained in the specified buffer and length follows the expected format of a command string (<command_name args...>); otherwise, false
     */
    bool try_get_command(const char buffer[], size_t length, command_instance* out_command);

    /**
     * Attempts to parse a command string from a raw char buffer
     * @param buffer The buffer to attempt to parse a command string from
     * @param length The length of the buffer
     * @param out_cmd_str The memory location to store the parsed command string; pass nullptr to skip creation of the command string
     * @return true if the span of characters defined by the specified buffer and length follows the expected format of a command string (<command_name args...>); otherwise, false
     */
    bool try_get_command_str(const char buffer[], size_t length, string* out_cmd_str);

    ///**
    // * Utility method used to compare a command string with a given command name
    // * @param command_str The user-provided command string to check
    // * @param command_name The name of the command being checked for
    // * @param out_cutoff_index The memory location to store the index in the specified command string at which the first character after all characters in the specified command name occur.
    // * Stores 0 if the command name was not found.
    // * Does not store anything if nullptr is passed.
    // * @return true if the command string starts with the specified command name; otherwise, false
    // */
    //bool command_compare(const string& command_str, const string& command_name, size_t* out_cutoff_index);

    /* Adapted from Jankatay's "util.hpp" */

    /**
     * Encapsulates a string with angled brackets as per protocol.
     * @param msg The string to be encapsulated
     * @return The encapsulated string ("msg" -> "<msg>\n")
     */
    string encapsulate(const string& msg);

    /**
     * Encapsulates an rvalue string with angled brackets as per protocol.
     * @param msg The rvalue string to be encapsulated
     * @return The encapsulated string ("msg" -> "<msg>\n")
     */
    string encapsulate(string&& msg);

    /**
     * Decapsulates a string surrounded with angled brackets as per protocol.
     * @param msg A reference to the string to be decapsulated, will replace value with decapsulated string if successful
     * ("<msg>\n" -> "msg", "<>\n" is accepted)
     * @return true if the string was decapsulated properly; otherwise, false
     */
    bool decapsulate(string& msg);

    /**
     * Decapsulates a string surrounded with angled brackets as per protocol.
     * @param msg A reference to the string to be decapsulated, will replace value with decapsulated string if successful
     * ("<msg>\n" -> "msg", "<>\n" is accepted, newline is removed if present but is not required)
     * @return true if the string was decapsulated properly; otherwise, false
     */
    bool decapsulate_v2(string& msg);
}