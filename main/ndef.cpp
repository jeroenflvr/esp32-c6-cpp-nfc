#include "ndef.h"

#include <cstring>

namespace ndef {
namespace {
constexpr uint8_t tlv_null = 0x00;
constexpr uint8_t tlv_lock_control = 0x01;
constexpr uint8_t tlv_memory_control = 0x02;
constexpr uint8_t tlv_ndef = 0x03;
constexpr uint8_t tlv_terminator = 0xfe;
constexpr uint8_t long_length = 0xff;
}

Result read(const uint8_t (&memory)[memory_size], const uint8_t *&message, size_t &length)
{
    size_t pos = 0;
    while (pos < memory_size) {
        const uint8_t type = memory[pos++];
        if (type == tlv_null) {
            continue;
        }
        if (type == tlv_terminator) {
            return Result::unsupported;
        }
        if (pos == memory_size) {
            return Result::malformed;
        }

        size_t size = memory[pos++];
        if (size == long_length) {
            if (pos + 2 > memory_size) {
                return Result::malformed;
            }
            size = (static_cast<size_t>(memory[pos]) << 8) | memory[pos + 1];
            pos += 2;
        }
        if (size > memory_size - pos) {
            return Result::malformed;
        }

        if (type == tlv_ndef) {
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
    if (length > max_message_size) {
        return Result::too_large;
    }

    // Keep NULL, Lock Control and Memory Control TLVs that precede the NDEF TLV.
    size_t pos = 0;
    while (pos < memory_size && memory[pos] != tlv_ndef) {
        const uint8_t type = memory[pos];
        if (type == tlv_null) {
            ++pos;
        } else if (type != tlv_lock_control && type != tlv_memory_control) {
            return Result::unsupported;
        } else if (pos + 1 == memory_size) {
            return Result::malformed;
        } else if (memory[pos + 1] == long_length) {
            return Result::unsupported;
        } else {
            pos += 2 + memory[pos + 1];
        }
    }

    if (pos > memory_size) {
        return Result::malformed;
    }
    if (pos == memory_size) {
        return Result::unsupported;
    }
    if (pos + 1 == memory_size) {
        return Result::malformed;
    }
    if (memory[pos + 1] == long_length) {
        return Result::unsupported;
    }
    const size_t old_end = pos + 2 + memory[pos + 1];
    if (old_end > memory_size) {
        return Result::malformed;
    }

    // A terminator makes the remaining bytes irrelevant; without one, reject other TLVs.
    for (size_t i = old_end; i < memory_size && memory[i] != tlv_terminator; ++i) {
        if (memory[i] != tlv_null) {
            return Result::unsupported;
        }
    }
    if (length > memory_size - pos - 2) {
        return Result::too_large;
    }

    std::memset(output, 0, memory_size);
    std::memcpy(output, memory, pos);
    output[pos] = tlv_ndef;
    output[pos + 1] = static_cast<uint8_t>(length);
    if (length > 0) {
        std::memcpy(output + pos + 2, message, length);
    }
    if (pos + 2 + length < memory_size) {
        output[pos + 2 + length] = tlv_terminator;
    }
    start = pos;
    return Result::ok;
}
}