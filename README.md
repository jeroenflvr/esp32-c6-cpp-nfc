# esp32-c6-cpp-nfc

Native ESP-IDF firmware for a XIAO ESP32-C6 and an RC522 reader. A PC sends
USB serial commands to read and write NDEF messages on NTAG213 tags. The
ESP32-C5 build retains the original LED blink example from the [template](https://github.com/jeroenflvr/xiao-esp32-starter).

## Wiring

| RC522 | XIAO ESP32-C6 | GPIO |
|---|---|---|
| 3.3V | 3V3 (not 5V) | |
| GND | GND | |
| RST | D2 | 2 |
| SDA (SPI chip select) | D3 | 21 |
| SCK | D8 | 19 |
| MISO | D9 | 20 |
| MOSI | D10 | 18 |
| IRQ | not connected | |

## Prerequisites

Install [Task](https://taskfile.dev/installation/), Git and Python 3.10 or
newer (including its `venv` support). On Windows, ensure `python` and `git`
are on PATH; use PowerShell or Command Prompt. On Linux and macOS the command
is `python3`. ESP-IDF does not support spaces in the project or IDF paths.

Install the host prerequisites for your system from Espressif's
[setup guide](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32c5/get-started/linux-macos-setup-legacy.html).
For example, Debian/Ubuntu may require `python3-venv`, `libffi-dev`,
`libssl-dev` and `libusb-1.0-0`; macOS requires Xcode Command Line Tools.
Windows users should follow the next section instead.

### Windows: install the ESP-IDF Installation Manager (EIM) with winget

Espressif's [Windows guide](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32c5/get-started/windows-setup.html)
recommends the EIM command-line tool, which checks and installs the Windows
host prerequisites (Git, Python, USB drivers). It is distributed through
[winget](https://learn.microsoft.com/windows/package-manager/winget/), which
ships with Windows 10 (1809 or newer) and Windows 11 as the "App Installer".

1. Open a regular (non-administrator) 64-bit **PowerShell** window; EIM does
   not support the x86 PowerShell. Install the CLI package:

   ```powershell
   winget install --id Espressif.EIM-CLI --exact
   ```

   Accept the source agreement if prompted. winget also installs Git
   (`Git.Git`) when it is missing, because the package depends on it.
   `Espressif.EIM` is the separate GUI package; this project only needs the CLI.

2. **Close that window and open a new PowerShell window.** The package is
   portable: winget places `eim.exe` under
   `%LOCALAPPDATA%\Microsoft\WinGet\Packages\Espressif.EIM-CLI_...` and adds
   that folder to your user `PATH`, which only takes effect in newly opened
   shells. Then verify:

   ```powershell
   eim --version
   ```

3. Install Python 3.10 or newer if `python --version` fails, for example
   `winget install --id Python.Python.3.12 --exact`, and make sure the
   installer added it to `PATH`. Again, open a new shell afterwards.

4. Optionally install Espressif's USB serial drivers if Windows does not
   create a COM port when the board is plugged in (driver installation needs
   administrator approval):

   ```powershell
   eim install-drivers
   ```

Do **not** run `eim install`: `task setup` downloads the pinned ESP-IDF
v6.1.1 into this project's `.tools/` directory itself, so a system-wide
ESP-IDF from EIM is not used and is not required. Keep EIM current with
`winget upgrade --id Espressif.EIM-CLI --exact`.

```text
task setup
task build
task flash PORT=COM3
```

`task setup` downloads ESP-IDF and installs its required compilers, build
tools and Python packages for both chips into the project's ignored `.tools/`
directory. It may take several minutes and needs internet access and disk
space. Rerun it to repair missing tool installations. Task, Git, Python and
the operating-system packages above must be installed first.

The default board is ESP32-C6. Select a port if necessary; to build the
original C5 LED example, select that board explicitly:

```text
task build
task flash BOARD=esp32c6 PORT=COM3
task flash:monitor BOARD=esp32c5 PORT=/dev/ttyACM0
```

Port autodetection is used if `PORT` is omitted. Linux users may need serial
device permissions. Use a USB data cable; if flashing fails, hold BOOT while
pressing RESET, release BOOT, then retry. Exit the monitor with Ctrl+].

`task --list` shows all commands. Install the PC dependencies below before
running `task test`.
`task menuconfig BOARD=esp32c6` changes
that board's configuration; `task clean` cleans its build. Builds and
`sdkconfig` files are isolated under `build/esp32c5` and `build/esp32c6`.
Configuration there is local and ignored: use `sdkconfig.defaults` and the
per-target defaults to share project configuration. Changing defaults does not
override settings already saved in a board's `sdkconfig`. On an existing C6
configuration, use `task menuconfig BOARD=esp32c6` to select the default UART
as the primary console and **None** as the secondary console; the NFC protocol
needs exclusive use of USB Serial/JTAG.

The default configuration enables ESP-IDF's performance compiler optimization,
uses 8 MB flash for C5 and 4 MB for C6, and leaves other IDF defaults intact.
The minimal build includes only declared component dependencies. The RC522
component is downloaded automatically during the first build.

## PC utility

Install the PC dependency with `python -m pip install -r requirements.txt`.
Flash the C6, close any serial monitor, and hold one NTAG213 at the reader.
For example, on Windows (replace `COM3` with the device's port):

```powershell
python scripts\nfc.py --port COM3 ping
python scripts\nfc.py --port COM3 read
python scripts\nfc.py --port COM3 read-text
python scripts\nfc.py --port COM3 read-uri
python scripts\nfc.py --port COM3 write-text 04010203040506 "Hello"
python scripts\nfc.py --port COM3 write-hex 04010203040506 D101055402656E4869
```

Use the UID printed by `read`, not the example UID. `read` prints JSON with
`uid` and `ndef_hex`; `write-hex` accepts an entire encoded NDEF message,
not just its payload. The firmware treats those bytes as opaque and does not
validate NDEF records. `write-text` creates one UTF-8 English text record;
`read-text` prints the text of each text record on the tag, one per line, and
fails if there is none. `read-uri` does the same for URI records, expanding
the prefix code (for example `04` to `https://`).
An NDEF message can contain at most 142 bytes (135 bytes of text for
`write-text`), less any space used by TLVs before the NDEF TLV (137 bytes
with the NXP factory Lock Control TLV).

Only already NDEF-formatted, unprotected NTAG213 tags are supported; no
formatting, password authentication, lock-bit changes, or other tag families
are supported. Reads accept Type 2 TLVs. Writes keep any NULL, Lock Control
and Memory Control TLVs before the NDEF TLV (as on factory-formatted NXP
tags) and reject other TLVs before the terminator. A write
replaces the existing message, checks the UID, and verifies the result. Keep
the tag still until the reply: removing it or losing power mid-write can leave
an empty or partially updated tag. Back up data before writing.

## NDEF quick reference

An NTAG213 stores its user memory as a list of TLV (type, length, value)
blocks. Each block is a 1-byte type, a 1-byte length (or `FF` and a 2-byte
length), then that many value bytes:

| Type | Block |
|---|---|
| `00` | NULL padding (no length byte) |
| `01` | Lock Control |
| `02` | Memory Control |
| `03` | NDEF message: the bytes `read` returns and `write-hex` takes |
| `FE` | Terminator (no length byte) |

For example, a factory-formatted NXP tag holding the `https://nes.rocks` link:

```text
01 03 A0 0C 34 | 03 0E D1 01 0A 55 04 6E 65 73 2E 72 6F 63 6B 73 | FE
Lock Control   | NDEF TLV with a 14-byte message                 | Terminator
```

The firmware handles these TLVs. You only supply the NDEF message, which is
a list of records. A single short record is laid out as:

| Bytes | Field | Value |
|---|---|---|
| 1 | Header | `D1`: only record (MB and ME set), short record, well-known type |
| 1 | Type length | `01` |
| 1 | Payload length | Payload size in bytes |
| 1 | Type | `54` (`T`, text) or `55` (`U`, URI) |
| n | Payload | See below |

Text payload: a status byte with the language-code length (`02`), the
language code (`656E`, `en`), then UTF-8 text. `write-text` builds this
record, so `Hi` becomes `D101055402656E4869`.

URI payload: a prefix code followed by the rest of the URI. Common codes are
`00` (no prefix), `01` `http://www.`, `02` `https://www.`, `03` `http://`,
`04` `https://`, `05` `tel:` and `06` `mailto:`. For `https://nes.rocks`:

```powershell
python -c "u = 'nes.rocks'.encode(); print((b'\xd1\x01' + bytes([len(u) + 1]) + b'U\x04' + u).hex().upper())"
python scripts\nfc.py --port COM3 write-hex 04010203040506 D1010A55046E65732E726F636B73
```

References:

- [NFC Forum specifications](https://nfc-forum.org/build/specifications):
  NDEF, the Text and URI record types, and the Type 2 Tag specification
  (TLV blocks).
- [NXP NTAG213/215/216 datasheet](https://www.nxp.com/docs/en/data-sheet/NTAG213_215_216.pdf):
  memory map, capability container and the factory NDEF layout.
- [Adafruit NDEF overview](https://learn.adafruit.com/adafruit-pn532-rfid-nfc/ndef):
  an introduction to records and URI prefix codes.

## Serial protocol

The USB Serial/JTAG port uses ASCII lines terminated with LF (CRLF is also
accepted), at 115200 baud. Send one command and wait for its single reply
before sending the next. Hex is case-insensitive; replies use uppercase hex.
No asynchronous tag events are sent.

| Request | Successful reply |
|---|---|
| `PING` | `OK PONG` |
| `READ` | `OK <14-digit-uid> <ndef-hex>` |
| `WRITE <14-digit-uid> <ndef-hex>` | `OK` |

An empty message has an empty final field, including the preceding space.
Errors are `ERR <code>`: `COMMAND`, `ARGUMENT`, `TOO_LONG`, `BUSY`,
`NO_TAG`, `TAG_TYPE`, `UID`, `CAPABILITY`, `LAYOUT`, `MALFORMED`,
`TOO_LARGE`, `IO`, `VERIFY`, or `INTERNAL`. An `IO` or `VERIFY` error on a
write does not guarantee that the tag is unchanged. Normal firmware logging
uses the UART console, not the USB protocol port.

`NO_TAG` means the RC522 has not detected a tag, not that the tag is empty.
Keep the reader away from metal surfaces such as a laptop chassis, which
detune its antenna so that tags no longer respond.

The C6 has an antenna switch that native applications using Wi-Fi must
configure: GPIO3 low enables it; GPIO14 selects the onboard antenna when low
or the external antenna when high. Consult the board documentation for your
hardware before enabling the radio.

Board references: [C5](https://wiki.seeedstudio.com/xiao_esp32c5_getting_started/)
and [C6](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started/).
