#include "sdkconfig.h"

#if !CONFIG_IDF_TARGET_ESP32C6
#error "This project supports ESP32-C6 only"
#endif

#include <cstdio>
#include <cstring>

#include "driver/rc522_spi.h"
#include "driver/usb_serial_jtag.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "picc/rc522_nxp.h"
#include "rc522.h"
#include "ndef.h"

namespace {
constexpr char tag[] = "nfc";
constexpr size_t max_line = 320;
rc522_handle_t scanner;
SemaphoreHandle_t scanner_mutex;
rc522_picc_t *current_picc;

void on_card(void *, esp_event_base_t, int32_t, void *data)
{
    auto *event = static_cast<rc522_picc_state_changed_event_t *>(data);
    auto *card = event->picc;
    if (card->state == RC522_PICC_STATE_ACTIVE || card->state == RC522_PICC_STATE_ACTIVE_H) {
        if (card->type == RC522_PICC_TYPE_MIFARE_UL) {
            esp_err_t error = rc522_nxp_get_type(scanner, card, &card->type);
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
    size_t chars = std::strlen(text);
    if (chars % 2 != 0 || chars / 2 > capacity) {
        return false;
    }
    length = chars / 2;
    for (size_t i = 0; i < length; ++i) {
        int hi = hex_digit(text[2 * i]);
        int lo = hex_digit(text[2 * i + 1]);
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
        out[2 * i + 1] = digits[bytes[i] & 15];
    }
    out[2 * length] = '\0';
}

const char *read_memory(rc522_picc_t *card, bool writing, uint8_t (&memory)[ndef::memory_size])
{
    uint8_t block[16];
    if (rc522_nxp_read(scanner, card, 3, block) != ESP_OK) {
        return "IO";
    }
    if (block[0] != 0xe1 || (block[1] >> 4) != 1 || block[2] != 0x12 ||
        (block[3] >> 4) != 0 || (writing && (block[3] & 0x0f) != 0)) {
        return "CAPABILITY";
    }
    for (uint8_t page = 4; page <= 36; page += 4) {
        if (rc522_nxp_read(scanner, card, page, block) != ESP_OK) {
            return "IO";
        }
        std::memcpy(memory + (page - 4) * 4, block, sizeof(block));
    }
    return nullptr;
}

const char *result_error(ndef::Result result)
{
    switch (result) {
    case ndef::Result::ok: return nullptr;
    case ndef::Result::unsupported: return "LAYOUT";
    case ndef::Result::malformed: return "MALFORMED";
    case ndef::Result::too_large: return "TOO_LARGE";
    }
    return "INTERNAL";
}

void reply(const char *text)
{
    size_t length = std::strlen(text);
    if (usb_serial_jtag_write_bytes(text, length, pdMS_TO_TICKS(1000)) != static_cast<int>(length) ||
        usb_serial_jtag_write_bytes("\n", 1, pdMS_TO_TICKS(1000)) != 1) {
        ESP_LOGE(tag, "USB reply failed");
    }
}

void command(char *line)
{
    if (std::strcmp(line, "PING") == 0) {
        reply("OK PONG");
        return;
    }
    bool writing = std::strncmp(line, "WRITE ", 6) == 0;
    if (!writing && std::strcmp(line, "READ") != 0) {
        reply("ERR COMMAND");
        return;
    }

    uint8_t expected_uid[10], input[ndef::max_message_size];
    size_t uid_length = 0, input_length = 0;
    if (writing) {
        char *uid = line + 6;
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
            uid_length != 7 || !decode_hex(payload, input, sizeof(input), input_length)) {
            reply("ERR ARGUMENT");
            return;
        }
    }

    if (xSemaphoreTake(scanner_mutex, pdMS_TO_TICKS(5000)) != pdTRUE) {
        reply("ERR BUSY");
        return;
    }
    const char *error = nullptr;
    char response[max_line + 1] = {};
    uint8_t memory[ndef::memory_size];
    rc522_picc_t *card = current_picc;
    if (!card) {
        error = "NO_TAG";
    } else if (card->type != RC522_PICC_TYPE_NTAG213 || card->uid.length != 7) {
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
            // Empty the NDEF TLV first and set its real length last, so an interrupted
            // write leaves an empty message rather than a truncated one.
            const size_t first = start / 4, last = (start + 1) / 4;
            const size_t header_size = (last - first + 1) * 4;
            uint8_t header[8];
            std::memcpy(header, output + first * 4, header_size);
            for (size_t i = start + 1 - first * 4; i < header_size; ++i) {
                header[i] = 0;
            }
            if (start + 2 - first * 4 < header_size) {
                header[start + 2 - first * 4] = 0xfe;
            }
            for (size_t page = first; !error && page <= last; ++page) {
                if (rc522_nxp_write(scanner, card, 4 + page, header + (page - first) * 4) != ESP_OK) {
                    error = "IO";
                }
            }
            const size_t end = start + 2 + input_length;
            for (size_t page = last + 1; !error && page * 4 <= end && page * 4 < sizeof(output); ++page) {
                if (rc522_nxp_write(scanner, card, 4 + page, output + page * 4) != ESP_OK) {
                    error = "IO";
                }
            }
            for (size_t page = first; !error && page <= last; ++page) {
                if (rc522_nxp_write(scanner, card, 4 + page, output + page * 4) != ESP_OK) {
                    error = "IO";
                }
            }
            if (!error) {
                uint8_t verify[ndef::memory_size];
                error = read_memory(card, false, verify);
                size_t used = end < sizeof(output) ? end + 1 : sizeof(output);
                if (!error && std::memcmp(output, verify, used) != 0) {
                    error = "VERIFY";
                }
            }
        }
        if (!error) {
            std::strcpy(response, "OK");
        }
    } else if (!error) {
        const uint8_t *message = nullptr;
        size_t length = 0;
        error = result_error(ndef::read(memory, message, length));
        if (!error) {
            std::strcpy(response, "OK ");
            encode_hex(card->uid.value, card->uid.length, response + 3);
            std::strcat(response, " ");
            encode_hex(message, length, response + std::strlen(response));
        }
    }
    xSemaphoreGive(scanner_mutex);
    if (error) {
        std::snprintf(response, sizeof(response), "ERR %s", error);
    }
    reply(response);
}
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

    char line_[max_line + 1];
    size_t used_ = 0;
    bool overflow_ = false;
    bool invalid_ = false;
};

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
    rc522_driver_handle_t driver;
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
        char c;
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) == 1) {
            reader.feed(c);
        }
    }
}
