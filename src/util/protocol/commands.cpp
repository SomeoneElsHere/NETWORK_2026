#include "commands.hpp"

#include "util/strings.hpp"

using namespace std;

namespace peer_to_peer
{
    ///
    bool command_instance::try_write_to(ostream& to_str) const
    {
        to_str.put(CH_COMMAND_OPEN);
        write_string_to(to_str, this -> name);
        if(!this -> arguments.empty())
        {
            for(string arg : this -> arguments)
            {
                to_str.put(' ');
                write_string_to(to_str, arg);
            }
        }

        to_str.put(CH_COMMAND_CLOSE);
        return to_str.good();
    }

    ///
    string command_instance::as_string() const
    {
        string str = CH_COMMAND_OPEN + this -> name;

        if(!this -> arguments.empty())
        {
            for(string arg : this -> arguments)
            {
                str += ' ' + arg;
            }
        }

        return str + CH_COMMAND_CLOSE;
    }

    ///
    EncapsulatedMessageQueue::EncapsulatedMessageQueue() :
        queue_lock(),
        msg_queue(),
        msg_receiver(),
        encapsulated(false)
    {}

    ///
    bool EncapsulatedMessageQueue::has_message() { return !this -> msg_queue.empty(); }

    ///
    void EncapsulatedMessageQueue::parse_raw_string(const char* raw_string, const size_t& string_length)
    {
        this -> queue_lock.lock();

        const char* current_char = raw_string;
        for(size_t i = 0; i < string_length; i ++)
        {
            char c = current_char[i];
            
            if(encapsulated)
            {
                this -> msg_receiver.put(c);
                if(c == CH_COMMAND_CLOSE)
                {
                    this -> encapsulated = false;
                    this -> msg_queue.push_back(this -> msg_receiver.str());
                    this -> msg_receiver.str(string());
                }
            }
            else if(c == CH_COMMAND_OPEN)
            {
                this -> encapsulated = true;
                this -> msg_receiver.put(c);
            }
        }

        this -> queue_lock.unlock();
    }

    ///
    bool EncapsulatedMessageQueue::try_dequeue_message(string* out_message)
    {
        if(this -> msg_queue.empty())
            return false;

        this -> queue_lock.lock();
        string msg = this -> msg_queue.front();
        this -> msg_queue.erase(this -> msg_queue.begin());
        this -> queue_lock.unlock();

        if(out_message != nullptr)
        {
            if(decapsulate_v2(msg))
                *out_message = msg;
        }

        return true;
    }

    ///
    int EncapsulatedMessageQueue::try_dequeue_command(command_instance* out_command)
    {
        if(this -> msg_queue.empty())
            return 0;

        this -> queue_lock.lock();
        string msg = this -> msg_queue.front();
        this -> msg_queue.erase(this -> msg_queue.begin());
        this -> queue_lock.unlock();

        if(!try_get_command(msg.c_str(), msg.length(), out_command))
            return -1;

        return 1;
    }

    ///
    bool try_get_command(const char buffer[], size_t length, command_instance* out_command)
    {
        string cmd_str;
        if(try_get_command_str(buffer, length, &cmd_str))
        {
            vector<string> raw_args;
            if(str_to_args(cmd_str, raw_args) && raw_args.size() > 0)
            {
                if(out_command != nullptr)
                {
                    string name = raw_args[0];
                    raw_args.erase(raw_args.begin());
                    *out_command = std::move(command_instance{
                        name,
                        raw_args
                    });
                }

                return true;
            }
        }

        return false;
    }

    ///
    bool try_get_command_str(const char buffer[], size_t length, string* out_cmd_str)
    {
        // Check if buffer starts with command opener char
        //string raw_cmd_string(buffer, length);
        //if(decapsulate(raw_cmd_string))
        if(buffer[0] == CH_COMMAND_OPEN)
        {
            //if(out_cmd_str != nullptr)
            //    *out_cmd_str = raw_cmd_string;//string(buffer + sizeof(char), end - 1);
            //
            //return true;
            int end = length - 1;//raw_cmd_string.length() - 1;
            bool foundCloser = false;
            while(end > 0)
            {
                //string f = "Checking character '";
                //f += buffer[end];
                //f += "'.";

                //_debug_print(std::move(f));
                if(buffer[end] == CH_COMMAND_CLOSE)
                {
                    foundCloser = true;
                    break;
                }
                else if(!isspace(buffer[end]) && buffer[end] != '\0') // Uncomment this to allow space characters in command string outside of opener/closer
                    break;

                end --;
            }

            if(foundCloser)
            {
                if(out_cmd_str != nullptr)
                    *out_cmd_str = string(buffer + sizeof(char), end - 1);
                
                return true;
            }
        }

        return false;
    }

    ///
    bool command_compare(const string& command_str, const string& command_name, size_t* out_cutoff_index)
    {
        int cutoff_index = 0;
        if(out_cutoff_index != nullptr)
            *out_cutoff_index = cutoff_index;

        for(int i = 0; i < command_name.length(); i ++)
        {
            if(i >= command_str.length())
                return false;

            // Space-like characters needn't match 100%
            if(isspace(command_str[i]) && isspace(command_name[i]))
                continue;

            if(command_str[i] != command_name[i])
                return false;
        }

        cutoff_index = command_name.length();

        // Uncomment to disallow a space after command name if nothing comes after that space
        /*if(command_str.length() == command_name.length() + 1)
            return false;
        else*/ if(command_str.length() > command_name.length() + 1)
        {
            if(!isspace(command_str[command_name.length()]))
                return false;

            cutoff_index ++;
        }

        if(out_cutoff_index != nullptr)
        {
            *out_cutoff_index = cutoff_index;

            // Skip next space
            //if(isspace(command_str[command_name.length()]))
            //    *out_cutoff_index += 1;
        }

        return true;
    }

    /* Adapted from Jankatay's "util.hpp" */

    ///
    string encapsulate(const string& msg) {
        return CH_COMMAND_OPEN + msg + CH_COMMAND_CLOSE + '\n';
    }

    ///
    string encapsulate(string&& msg) {
        string val = string(msg.length() + 3, '\0'); // 3 = <, >, \n
        val[0] = CH_COMMAND_OPEN;
        val.replace(1, msg.length(), msg, 0, msg.length());
        val[val.length() - 2] = CH_COMMAND_CLOSE;
        val[val.length() - 1] = '\n';
        return val;
    }

    /// 
    bool decapsulate(string& msg) {
      // '<'
      if(msg.empty()) return false;
      if(msg.front() != CH_COMMAND_OPEN) return false;
      msg.erase(0, 1);

      // '\n'
      if(msg.empty()) return false;
      if(msg.back() != '\n') return false;
      msg.pop_back();

      // '>'
      if(msg.empty()) return false;
      if(msg.back() != CH_COMMAND_CLOSE) return false;
      msg.pop_back();

      // success
      return true;
    }

    /// 
    bool decapsulate_v2(string& msg) {
      // '<'
      if(msg.empty()) return false;
      if(msg.front() != CH_COMMAND_OPEN) return false;
      msg.erase(0, 1);

      // '\n'
      if(msg.empty()) return false;
      if(msg.back() == '\n')
        msg.pop_back();

      // '>'
      if(msg.empty()) return false;
      if(msg.back() != CH_COMMAND_CLOSE) return false;
      msg.pop_back();

      // success
      return true;
    }
}