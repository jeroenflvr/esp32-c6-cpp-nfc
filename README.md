# XIAO ESP32-C5 / ESP32-C6 starter

Native C++ firmware using ESP-IDF v6.1.1, the stable release when this
starter was created. It blinks the onboard user LED every half second:
GPIO27 on the XIAO ESP32-C5 and GPIO15 on the XIAO ESP32-C6. Both LEDs are
active-low. There is no Arduino runtime or network stack in the application.

<!-- template:start -->
## Create your project from this template

This repository is a GitHub template. Click **Use this template** >
**Create a new repository** on GitHub, or run
`gh repo create my-project --template jeroenflvr/xiao-esp32-starter --clone`.
Then, in the new repository:

```text
task init
```

`task init` renames the CMake project (and therefore the firmware binary) and
the README title to the folder name, with characters other than letters,
digits, `_` and `-` replaced by `_`. Pass a name explicitly with
`task init NAME=my_project`. It also removes this section. It runs only once:
it refuses to rename a project that is no longer called `xiao_starter`.
Review and commit the changes, then continue with the prerequisites below.

<!-- template:end -->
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
task flash:monitor
```

`task setup` downloads ESP-IDF and installs its required compilers, build
tools and Python packages for both chips into the project's ignored `.tools/`
directory. It may take several minutes and needs internet access and disk
space. Rerun it to repair missing tool installations. Task, Git, Python and
the operating-system packages above must be installed first.

The default board is ESP32-C5. Select the ESP32-C6 and, if necessary, a port:

```text
task build BOARD=esp32c6
task flash:monitor BOARD=esp32c6 PORT=COM3
task flash:monitor BOARD=esp32c5 PORT=/dev/ttyACM0
```

Port autodetection is used if `PORT` is omitted. Linux users may need serial
device permissions. Use a USB data cable; if flashing fails, hold BOOT while
pressing RESET, release BOOT, then retry. Exit the monitor with Ctrl+].

`task --list` shows all commands. `task test` checks the launcher.
`task menuconfig BOARD=esp32c6` changes
that board's configuration; `task clean` cleans its build. Builds and
`sdkconfig` files are isolated under `build/esp32c5` and `build/esp32c6`.
Configuration there is local and ignored: use `sdkconfig.defaults` and the
per-target defaults to share project configuration. Changing defaults does not
override settings already saved in a board's `sdkconfig`.

The default configuration enables ESP-IDF's performance compiler optimization,
uses 8 MB flash for C5 and 4 MB for C6, and leaves other IDF defaults intact.
This is a starting point, not a performance benchmark; measure and tune for
your application. The minimal build includes only declared component
dependencies. Edit `main/main.cpp` and `main/CMakeLists.txt` to add code and
ESP-IDF component dependencies.

The C6 has an antenna switch that native applications using Wi-Fi must
configure: GPIO3 low enables it; GPIO14 selects the onboard antenna when low
or the external antenna when high. Consult the board documentation for your
hardware before enabling the radio.

Board references: [C5](https://wiki.seeedstudio.com/xiao_esp32c5_getting_started/)
and [C6](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started/).
