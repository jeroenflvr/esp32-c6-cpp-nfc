#include "sdkconfig.h"

#if !CONFIG_IDF_TARGET_ESP32C6
#error "This project supports ESP32-C6 only"
#endif

#include "ndef.h"

#include <cstdio>
#include <cstring>

#include "driver/rc522_spi.h"
#include "driver/usb_serial_jtag.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "picc/rc522_nxp.h"
#include "rc522.h"

namespace {
constexpr char tag[] = "nfc";
constexpr size_t max_line = 320;
constexpr char write_prefix[] = "WRITE ";
constexpr size_t write_prefix_length = sizeof(write_prefix) - 1;
constexpr TickType_t usb_timeout = pdMS_TO_TICKS(1000);
constexpr TickType_t scanner_timeout = pdMS_TO_TICKS(5000);

// NTAG213 layout: capability container on page 3, user memory from page 4.
constexpr size_t ntag_uid_size = 7;
constexpr size_t page_size = RC522_NXP_PAGE_SIZE;
constexpr size_t read_size = 4 * page_size;
constexpr uint8_t capability_page = 3;
constexpr uint8_t first_data_page = 4;
static_assert(ndef::memory_size % read_size == 0);
static_assert(max_line >= 3 + 2 * ntag_uid_size + 1 + 2 * ndef::max_message_size);

rc522_handle_t scanner = nullptr;
SemaphoreHandle_t scanner_mutex = nullptr;
rc522_picc_t *current_picc = nullptr;

void on_card(void *, esp_event_base_t, int32_t, void *data)
{
    auto *event = static_cast<rc522_picc_state_changed_event_t *>(data);
    auto *card = event->picc;
    if (card->state == RC522_PICC_STATE_ACTIVE || card->state == RC522_PICC_STATE_ACTIVE_H) {
        if (card->type == RC522_PICC_TYPE_MIFARE_UL) {
            const esp_err_t error = rc522_nxp_get_type(scanner, card, &card->type);
            if (error != ESP_OK) {
                ESP_LOGW(tag, "Tag identification failed: %s", esp_err_to_name(error));
            }
        }
        current_picc = card;
    } else if (card->state == RC522_PICC_STATE_IDLE) {
        current_picc = nullptr;
    }
}

int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool decode_hex(const char *text, uint8_t *bytes, size_t capacity, size_t &length)
{
    const size_t chars = std::strlen(text);
    if (chars % 2 != 0 || chars / 2 > capacity) {
        return false;
    }
    length = chars / 2;
    for (size_t i = 0; i < length; ++i) {
        const int hi = hex_digit(text[2 * i]);
        const int lo = hex_digit(text[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        bytes[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

void encode_hex(const uint8_t *bytes, size_t length, char *out)
{
    constexpr char digits[] = "0123456789ABCDEF";
    for (size_t i = 0; i < length; ++i) {
        out[2 * i] = digits[bytes[i] >> 4];
        out[2 * i + 1] = digits[bytes[i] & 0x0f];
    }
    out[2 * length] = '\0';
}

void reply(const char *text)
{
    const size_t length = std::strlen(text);
    if (usb_serial_jtag_write_bytes(text, length, usb_timeout) != static_cast<int>(length) ||
        usb_serial_jtag_write_bytes("\n", 1, usb_timeout) != 1) {
        ESP_LOGE(tag, "USB reply failed");
    }
}

const char *result_error(ndef::Result result)
{
    switch (result) {
    case ndef::Result::ok:
        return nullptr;
    case ndef::Result::unsupported:
        return "LAYOUT";
    case ndef::Result::malformed:
        return "MALFORMED";
    case ndef::Result::too_large:
        return "TOO_LARGE";
    }
    return "INTERNAL";
}

const char *read_memory(rc522_picc_t *card, bool writing, uint8_t (&memory)[ndef::memory_size])
{
    uint8_t block[read_size];
    if (rc522_nxp_read(scanner, card, capability_page, block) != ESP_OK) {
        return "IO";
    }
    if (block[0] != 0xe1 || (block[1] >> 4) != 1 || block[2] != 0x12 ||
        (block[3] >> 4) != 0 || (writing && (block[3] & 0x0f) != 0)) {
        return "CAPABILITY";
    }
    for (size_t offset = 0; offset < ndef::memory_size; offset += read_size) {
        const auto page = static_cast<uint8_t>(first_data_page + offset / page_size);
        if (rc522_nxp_read(scanner, card, page, block) != ESP_OK) {
            return "IO";
        }
        std::memcpy(memory + offset, block, read_size);
    }
    return nullptr;
}

// `page` is relative to the start of user memory.
const char *write_page(rc522_picc_t *card, size_t page, const uint8_t *data)
{
    const auto address = static_cast<uint8_t>(first_data_page + page);
    if (rc522_nxp_write(scanner, card, address, data) != ESP_OK) {
        return "IO";
    }
    return nullptr;
}

const char *write_message(rc522_picc_t *card, const uint8_t (&output)[ndef::memory_size],
                          size_t start, size_t length)
{
    // Empty the NDEF TLV first and set its real length last, so an interrupted
    // write leaves an empty message rather than a truncated one.
    const size_t first = start / page_size;
    const size_t last = (start + 1) / page_size;
    const size_t header_offset = first * page_size;
    const size_t header_size = (last - first + 1) * page_size;
    uint8_t header[2 * page_size];
    std::memcpy(header, output + header_offset, header_size);
    for (size_t i = start + 1 - header_offset; i < header_size; ++i) {
        header[i] = 0;
    }
    if (start + 2 - header_offset < header_size) {
        header[start + 2 - header_offset] = ndef::tlv_terminator;
    }

    const char *error = nullptr;
    for (size_t page = first; !error && page <= last; ++page) {
        error = write_page(card, page, header + (page - first) * page_size);
    }
    const size_t end = start + 2 + length;
    for (size_t page = last + 1; !error && page * page_size <= end && page * page_size < ndef::memory_size;
         ++page) {
        error = write_page(card, page, output + page * page_size);
    }
    for (size_t page = first; !error && page <= last; ++page) {
        error = write_page(card, page, output + page * page_size);
    }
    if (error) {
        return error;
    }

    uint8_t verify[ndef::memory_size];
    error = read_memory(card, false, verify);
    if (error) {
        return error;
    }
    const size_t used = end < ndef::memory_size ? end + 1 : ndef::memory_size;
    if (std::memcmp(output, verify, used) != 0) {
        return "VERIFY";
    }
    return nullptr;
}

void command(char *line)
{
    if (std::strcmp(line, "PING") == 0) {
        reply("OK PONG");
        return;
    }
    const bool writing = std::strncmp(line, write_prefix, write_prefix_length) == 0;
    if (!writing && std::strcmp(line, "READ") != 0) {
        reply("ERR COMMAND");
        return;
    }

    uint8_t expected_uid[RC522_PICC_UID_SIZE_MAX];
    uint8_t input[ndef::max_message_size];
    size_t uid_length = 0;
    size_t input_length = 0;
    if (writing) {
        char *uid = line + write_prefix_length;
        char *payload = std::strchr(uid, ' ');
        if (!payload) {
            reply("ERR ARGUMENT");
            return;
        }
        *payload++ = '\0';
        if (std::strlen(payload) > 2 * sizeof(input)) {
            reply("ERR TOO_LARGE");
            return;
        }
        if (!decode_hex(uid, expected_uid, sizeof(expected_uid), uid_length) ||
            uid_length != ntag_uid_size || !decode_hex(payload, input, sizeof(input), input_length)) {
            reply("ERR ARGUMENT");
            return;
        }
    }

    if (xSemaphoreTake(scanner_mutex, scanner_timeout) != pdTRUE) {
        reply("ERR BUSY");
        return;
    }
    const char *error = nullptr;
    char response[max_line + 1] = {};
    uint8_t memory[ndef::memory_size];
    rc522_picc_t *card = current_picc;
    if (!card) {
        error = "NO_TAG";
    } else if (card->type != RC522_PICC_TYPE_NTAG213 || card->uid.length != ntag_uid_size) {
        error = "TAG_TYPE";
    } else if (writing && std::memcmp(expected_uid, card->uid.value, uid_length) != 0) {
        error = "UID";
    } else {
        error = read_memory(card, writing, memory);
    }

    if (!error && writing) {
        uint8_t output[ndef::memory_size];
        size_t start = 0;
        error = result_error(ndef::prepare_write(memory, input, input_length, output, start));
        if (!error) {
            error = write_message(card, output, start, input_length);
        }
        if (!error) {
            std::snprintf(response, sizeof(response), "OK");
        }
    } else if (!error) {
        const uint8_t *message = nullptr;
        size_t length = 0;
        error = result_error(ndef::read(memory, message, length));
        if (!error) {
            char uid[2 * RC522_PICC_UID_SIZE_MAX + 1];
            encode_hex(card->uid.value, card->uid.length, uid);
            const int prefix = std::snprintf(response, sizeof(response), "OK %s ", uid);
            encode_hex(message, length, response + prefix);
        }
    }
    xSemaphoreGive(scanner_mutex);
    if (error) {
        std::snprintf(response, sizeof(response), "ERR %s", error);
    }
    reply(response);
}

class LineReader {
public:
    void feed(char c)
    {
        if (c == '\n') {
            finish_line();
        } else if (!is_valid(c)) {
            invalid_ = true;
        } else if (overflow_ || used_ == max_line) {
            overflow_ = true;
        } else {
            line_[used_++] = c;
        }
    }

private:
    static bool is_valid(char c)
    {
        return c != '\0' && static_cast<unsigned char>(c) <= 0x7f;
    }

    void finish_line()
    {
        if (overflow_) {
            reply("ERR TOO_LONG");
        } else if (invalid_) {
            reply("ERR ARGUMENT");
        } else {
            if (used_ > 0 && line_[used_ - 1] == '\r') {
                --used_;
            }
            line_[used_] = '\0';
            command(line_);
        }
        used_ = 0;
        overflow_ = false;
        invalid_ = false;
    }

    char line_[max_line + 1] = {};
    size_t used_ = 0;
    bool overflow_ = false;
    bool invalid_ = false;
};
} // namespace

extern "C" void app_main()
{
    usb_serial_jtag_driver_config_t usb_config = {};
    usb_config.tx_buffer_size = 512;
    usb_config.rx_buffer_size = 512;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb_config));

    scanner_mutex = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(scanner_mutex ? ESP_OK : ESP_ERR_NO_MEM);

    spi_bus_config_t bus = {};
    bus.miso_io_num = 20;
    bus.mosi_io_num = 18;
    bus.sclk_io_num = 19;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    rc522_spi_config_t spi = {};
    spi.host_id = SPI2_HOST;
    spi.bus_config = &bus;
    spi.dev_config.spics_io_num = 21;
    spi.rst_io_num = GPIO_NUM_2;
    rc522_driver_handle_t driver = nullptr;
    ESP_ERROR_CHECK(rc522_spi_create(&spi, &driver));
    ESP_ERROR_CHECK(rc522_driver_install(driver));

    rc522_config_t config = {};
    config.driver = driver;
    config.task_mutex = scanner_mutex;
    config.task_stack_size = 4096;
    ESP_ERROR_CHECK(rc522_create(&config, &scanner));
    ESP_ERROR_CHECK(rc522_register_events(scanner, RC522_EVENT_PICC_STATE_CHANGED, on_card, nullptr));
    ESP_ERROR_CHECK(rc522_start(scanner));

    LineReader reader;
    while (true) {
        char c = 0;
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) == 1) {
            reader.feed(c);
        }
    }
}
