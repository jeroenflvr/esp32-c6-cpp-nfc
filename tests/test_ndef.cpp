// The checks call the functions under test inside assert(), so it must stay enabled.
#undef NDEBUG

#include "../main/ndef.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

int main()
{
    uint8_t memory[ndef::memory_size] = {0x03, 0x00, 0xfe};
    uint8_t output[ndef::memory_size];
    uint8_t data[ndef::max_message_size];
    size_t start = 0;
    for (size_t i = 0; i < sizeof(data); ++i) {
        data[i] = static_cast<uint8_t>(i);
    }

    for (size_t length : {size_t(0), size_t(1), size_t(2), size_t(3),
                          size_t(4), size_t(141), size_t(142)}) {
        assert(ndef::prepare_write(memory, data, length, output, start) == ndef::Result::ok);
        assert(start == 0);
        const uint8_t *message = nullptr;
        size_t actual = 0;
        assert(ndef::read(output, message, actual) == ndef::Result::ok);
        assert(actual == length);
        assert(std::memcmp(message, data, length) == 0);
        if (length < ndef::max_message_size) {
            assert(output[2 + length] == 0xfe);
        }
    }
    assert(ndef::prepare_write(memory, data, 143, output, start) == ndef::Result::too_large);
    memory[0] = 0x04;
    assert(ndef::prepare_write(memory, data, 2, output, start) == ndef::Result::unsupported);
    memory[0] = 0x03;
    memory[1] = 143;
    assert(ndef::prepare_write(memory, data, 2, output, start) == ndef::Result::malformed);
    memory[1] = 0;
    memory[2] = 0x04;
    assert(ndef::prepare_write(memory, data, 2, output, start) == ndef::Result::unsupported);
    memory[2] = 0;
    memory[3] = 0x04;
    assert(ndef::prepare_write(memory, data, 2, output, start) == ndef::Result::unsupported);

    // NXP factory layout: Lock Control TLV before an empty NDEF TLV.
    uint8_t factory[ndef::memory_size] = {0x01, 0x03, 0xa0, 0x0c, 0x34, 0x03, 0x00, 0xfe};
    assert(ndef::prepare_write(factory, data, 137, output, start) == ndef::Result::ok);
    assert(start == 5 && std::memcmp(output, factory, 5) == 0);
    const uint8_t *written = nullptr;
    size_t written_length = 0;
    assert(ndef::read(output, written, written_length) == ndef::Result::ok);
    assert(written == output + 7 && written_length == 137);
    assert(std::memcmp(written, data, 137) == 0);
    assert(ndef::prepare_write(factory, data, 138, output, start) == ndef::Result::too_large);
    factory[0] = 0xfe;
    assert(ndef::prepare_write(factory, data, 2, output, start) == ndef::Result::unsupported);

    uint8_t alternate[ndef::memory_size] = {0x00, 0x01, 0x01, 0x42, 0x03, 0x02, 0xaa, 0xbb, 0xfe};
    const uint8_t *message = nullptr;
    size_t length = 0;
    assert(ndef::read(alternate, message, length) == ndef::Result::ok);
    assert(length == 2 && message[0] == 0xaa && message[1] == 0xbb);
    alternate[5] = 0xff;
    alternate[6] = 0x01;
    alternate[7] = 0x00;
    assert(ndef::read(alternate, message, length) == ndef::Result::malformed);
}
