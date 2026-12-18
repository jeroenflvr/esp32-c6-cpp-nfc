#pragma once

#include <cstddef>
#include <cstdint>

namespace ndef {
constexpr size_t memory_size = 144;
constexpr size_t max_message_size = 142;

enum class Result { ok, unsupported, malformed, too_large };

Result read(const uint8_t (&memory)[memory_size], const uint8_t *&message, size_t &length);
Result prepare_write(const uint8_t (&memory)[memory_size], const uint8_t *message,
                     size_t length, uint8_t (&output)[memory_size], size_t &start);
}
