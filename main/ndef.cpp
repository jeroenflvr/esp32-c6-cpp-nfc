#include "ndef.h"

#include <cstring>

namespace ndef {
Result read(const uint8_t (&memory)[memory_size], const uint8_t *&message, size_t &length)
{
    size_t pos = 0;
    while (pos < memory_size) {
        const uint8_t type = memory[pos++];
        if (type == 0x00) continue;
        if (type == 0xfe) return Result::unsupported;
        if (pos == memory_size) return Result::malformed;
        size_t size = memory[pos++];
        if (size == 0xff) {
            if (pos + 2 > memory_size) return Result::malformed;
            size = (static_cast<size_t>(memory[pos]) << 8) | memory[pos + 1];
            pos += 2;
        }
        if (size > memory_size - pos) return Result::malformed;
        if (type == 0x03) {
            message = memory + pos;
            length = size;
            return Result::ok;
        }
        pos += size;
    }
    return Result::unsupported;
}

Result prepare_write(const uint8_t (&memory)[memory_size], const uint8_t *message,
                     size_t length, uint8_t (&output)[memory_size], size_t &start)
{
    if (length > max_message_size) return Result::too_large;
    // Keep NULL, Lock Control and Memory Control TLVs that precede the NDEF TLV.
    size_t pos = 0;
    while (pos < memory_size && memory[pos] != 0x03) {
        if (memory[pos] == 0x00) {
            ++pos;
            continue;
        }
        if (memory[pos] != 0x01 && memory[pos] != 0x02) return Result::unsupported;
        if (pos + 1 == memory_size) return Result::malformed;
        if (memory[pos + 1] == 0xff) return Result::unsupported;
        pos += 2 + memory[pos + 1];
    }
    if (pos > memory_size) return Result::malformed;
    if (pos == memory_size) return Result::unsupported;
    if (pos + 1 == memory_size) return Result::malformed;
    if (memory[pos + 1] == 0xff) return Result::unsupported;
    const size_t old_end = pos + 2 + memory[pos + 1];
    if (old_end > memory_size) return Result::malformed;
    // A terminator makes the remaining bytes irrelevant; without one, reject other TLVs.
    for (size_t i = old_end; i < memory_size && memory[i] != 0xfe; ++i) {
        if (memory[i] != 0x00) return Result::unsupported;
    }
    if (length > memory_size - pos - 2) return Result::too_large;
    std::memset(output, 0, memory_size);
    std::memcpy(output, memory, pos);
    output[pos] = 0x03;
    output[pos + 1] = static_cast<uint8_t>(length);
    if (length) std::memcpy(output + pos + 2, message, length);
    if (pos + 2 + length < memory_size) output[pos + 2 + length] = 0xfe;
    start = pos;
    return Result::ok;
}
}
