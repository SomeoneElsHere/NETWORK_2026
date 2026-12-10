#include "md5.hpp"

// C++ Standard Library
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace std;
using namespace std::filesystem;

namespace peer_to_peer
{
    namespace
    {
        /*
         * MD5 message-digest algorithm (RFC 1321).
         *
         * Self-contained implementation, so the project needs no third-party library
         * (an earlier revision linked against the pre-compiled libmd, which the project
         * guidelines do not allow in a submission: no compiled object files).
         * A message is processed in 64-byte blocks; the 128-bit digest is written as
         * 32 lowercase hexadecimal digits, the same textual form "md5sum" prints.
         */

        /// Number of bytes processed per MD5 block
        constexpr size_t BLOCK_LENGTH = 64;

        /// Number of bytes in an MD5 digest
        constexpr size_t DIGEST_LENGTH = 16;

        /// Bytes read from a file at a time while hashing it
        constexpr size_t FILE_CHUNK_SIZE = 65536;

        /// Running state of one MD5 computation
        struct MD5Context
        {
            /// The four 32-bit registers of the digest
            uint32_t state[4];

            /// Total number of message bytes processed so far (the padding needs the bit count)
            uint64_t count;

            /// Bytes of the not-yet-processed (incomplete) block
            uint8_t buffer[BLOCK_LENGTH];

            /// Number of valid bytes currently held in the buffer
            size_t buffered;
        };

        /// Round constants: K[i] = floor(2^32 * |sin(i + 1)|), i = 0..63 (RFC 1321, step 4)
        constexpr uint32_t K[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee,
            0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
            0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa,
            0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
            0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
            0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
            0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039,
            0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
            0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
        };

        /// Left-rotation amounts of each round's four steps (RFC 1321, step 4)
        constexpr uint32_t S[64] = {
            7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
            5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
            4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
            6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
        };

        /// Index of the block word used by step i of the transform (RFC 1321, step 4)
        constexpr size_t G[64] = {
             0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15,
             1,  6, 11,  0,  5, 10, 15,  4,  9, 14,  3,  8, 13,  2,  7, 12,
             5,  8, 11, 14,  1,  4,  7, 10, 13,  0,  3,  6,  9, 12, 15,  2,
             0,  7, 14,  5, 12,  3, 10,  1,  8, 15,  6, 13,  4, 11,  2,  9
        };

        ///
        uint32_t rotate_left(uint32_t value, uint32_t bits)
        {
            return (value << bits) | (value >> (32 - bits));
        }

        ///
        void md5_transform(MD5Context& context, const uint8_t block[BLOCK_LENGTH])
        {
            // The block is read as sixteen 32-bit little-endian words
            uint32_t M[16];
            for(size_t j = 0; j < 16; j ++)
                M[j] = (uint32_t)block[4 * j]
                     | ((uint32_t)block[4 * j + 1] << 8)
                     | ((uint32_t)block[4 * j + 2] << 16)
                     | ((uint32_t)block[4 * j + 3] << 24);

            uint32_t A = context.state[0];
            uint32_t B = context.state[1];
            uint32_t C = context.state[2];
            uint32_t D = context.state[3];

            for(size_t i = 0; i < 64; i ++)
            {
                uint32_t F;
                if(i < 16)       F = (B & C) | (~B & D);          // round 1
                else if(i < 32)  F = (D & B) | (~D & C);          // round 2
                else if(i < 48)  F = B ^ C ^ D;                   // round 3
                else             F = C ^ (B | ~D);                // round 4

                F += A + K[i] + M[G[i]];
                A = D;
                D = C;
                C = B;
                B += rotate_left(F, S[i]);
            }

            context.state[0] += A;
            context.state[1] += B;
            context.state[2] += C;
            context.state[3] += D;
        }

        ///
        void md5_init(MD5Context& context)
        {
            // The four registers start at the constants of RFC 1321, step 3
            context.state[0] = 0x67452301;
            context.state[1] = 0xefcdab89;
            context.state[2] = 0x98badcfe;
            context.state[3] = 0x10325476;
            context.count = 0;
            context.buffered = 0;
        }

        ///
        void md5_update(MD5Context& context, const uint8_t* data, size_t length)
        {
            context.count += length;

            // Complete a partially-filled block first
            if(context.buffered > 0)
            {
                size_t needed = BLOCK_LENGTH - context.buffered;
                size_t taken = min(needed, length);
                memcpy(context.buffer + context.buffered, data, taken);
                context.buffered += taken;
                data += taken;
                length -= taken;

                if(context.buffered == BLOCK_LENGTH)
                {
                    md5_transform(context, context.buffer);
                    context.buffered = 0;
                }
            }

            // Whole blocks directly from the caller's data
            while(length >= BLOCK_LENGTH)
            {
                md5_transform(context, data);
                data += BLOCK_LENGTH;
                length -= BLOCK_LENGTH;
            }

            // Keep the remaining partial block
            if(length > 0)
            {
                memcpy(context.buffer, data, length);
                context.buffered = length;
            }
        }

        ///
        void md5_final(MD5Context& context, uint8_t digest[DIGEST_LENGTH])
        {
            // Padding: a single 1 bit (0x80), zeros up to 56 bytes, then the 64-bit
            // little-endian bit count of the message (RFC 1321, step 1)
            uint64_t bit_count = context.count * 8; // taken before the padding changes the count
            uint8_t padding[BLOCK_LENGTH * 2] = {0};
            padding[0] = 0x80;
            size_t pad_length = (context.buffered < 56) ? 56 - context.buffered
                                                        : 120 - context.buffered;
            md5_update(context, padding, pad_length);

            uint8_t length_bytes[8];
            for(size_t j = 0; j < 8; j ++)
                length_bytes[j] = (uint8_t)(bit_count >> (8 * j));
            md5_update(context, length_bytes, 8);

            // The digest is the register contents, serialized little-endian per register
            for(size_t j = 0; j < 4; j ++)
                for(size_t k = 0; k < 4; k ++)
                    digest[4 * j + k] = (uint8_t)(context.state[j] >> (8 * k));
        }

        ///
        string to_hex_string(const uint8_t digest[DIGEST_LENGTH])
        {
            static const char HEX_DIGITS[] = "0123456789abcdef";
            string result(DIGEST_LENGTH * 2, '\0');
            for(size_t j = 0; j < DIGEST_LENGTH; j ++)
            {
                result[2 * j] = HEX_DIGITS[digest[j] >> 4];
                result[2 * j + 1] = HEX_DIGITS[digest[j] & 0x0f];
            }
            return result;
        }

        ///
        optional<string> md5_of_bytes(const uint8_t* data, size_t length)
        {
            MD5Context context;
            md5_init(context);
            md5_update(context, data, length);

            uint8_t digest[DIGEST_LENGTH];
            md5_final(context, digest);
            return to_hex_string(digest);
        }
    }

    ///
    optional<string> md5_of_file(const char* file)
    {
        // The file is hashed in chunks, so files of any size are supported
        ifstream stream(file, ios::binary);
        if(!stream.is_open())
            return nullopt;

        MD5Context context;
        md5_init(context);

        vector<uint8_t> buffer(FILE_CHUNK_SIZE);
        while(stream)
        {
            stream.read(reinterpret_cast<char*>(buffer.data()), (streamsize)buffer.size());
            if(stream.gcount() > 0)
                md5_update(context, buffer.data(), (size_t)stream.gcount());
        }

        if(!stream.eof())
        {
            // A read error (rather than the end of the file) interrupted the hashing
            return nullopt;
        }

        uint8_t digest[DIGEST_LENGTH];
        md5_final(context, digest);
        return to_hex_string(digest);
    }

    ///
    optional<string> md5_of_file(string file) { return md5_of_file(file.c_str()); }

    ///
    optional<string> md5_of_file(path& file) { return md5_of_file(file.string()); }

    ///
    optional<string> md5_of_string(const char* text, size_t length)
    {
        return md5_of_bytes(reinterpret_cast<const uint8_t*>(text), length);
    }

    ///
    optional<string> md5_of_string(string text) { return md5_of_string(text.c_str(), text.length()); }

    ///
    bool valid_md5(string& alleged_md5)
    {
        // A valid MD5 checksum has exactly 32 hexadecimal digits
        if(alleged_md5.length() != 32)
            return false;

        for(char c : alleged_md5)
        {
            bool decimal = (c >= '0' && c <= '9');
            bool lower = (c >= 'a' && c <= 'f');
            bool upper = (c >= 'A' && c <= 'F');
            if(!decimal && !lower && !upper)
                return false;
        }

        return true;
    }
}
