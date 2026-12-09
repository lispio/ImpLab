# Imp Lab — development environment setup (Linux)

*[Wersja polska](getting-started.md)*

This guide takes you from a clean system to building and flashing a sample Zephyr application on the
**Seeed XIAO ESP32-C6** board, and running it without a board (`native_sim`).

## Assumptions

- **OS:** Ubuntu 24.04 LTS (x86_64). On other distributions the package names in step 1 may differ.
- **Already installed:** VS Code only. This guide installs everything else.
- **Zephyr version:** v4.5.0 (set in [`west.yml`](../west.yml)).
- **Disk space:** a few GB (Zephyr, modules, toolchain).
- **Internet connection** during the whole installation.

## Workspace

The Imp Lab repo and Zephyr live **side by side** in one **workspace directory**. You choose its name and
location. In commands it is called `implab-ws`, in descriptions `<workspace>`. Nothing from Zephyr ends up
in the Imp Lab repo.

```text
<workspace>/
├── .venv/                # Python virtual environment
├── .west/                # west configuration (created automatically)
├── ImpLab/               # Imp Lab repo, contains west.yml; the only place with project code
├── zephyr/               # Zephyr RTOS (fetched by west)
├── modules/              # Zephyr modules: HAL Espressif, LVGL, mbedTLS, … (fetched by west)
├── bootloader/           # MCUboot (fetched by west, not used by the firmware)
└── build/                # build output
```

The versions and modules that get fetched are defined in `ImpLab/west.yml`. Do not edit `zephyr/`,
`modules/` or `bootloader/` by hand, because `west update` may overwrite them.

**From step 4 on, run all commands in the workspace directory** unless stated otherwise.

---

## 1. System packages

```sh
sudo apt update
sudo apt install --no-install-recommends git cmake ninja-build gperf ccache dfu-util \
  device-tree-compiler wget python3-dev python3-venv python3-tk xz-utils file make \
  gcc gcc-multilib g++-multilib libsdl2-dev libmagic1
```

Check:

```sh
cmake --version    # 3.28 or newer required
python3 --version  # 3.12 recommended
dtc --version      # 1.4.6 or newer required
```

## 2. Access to the board's USB port

When connected over USB-C, the XIAO ESP32-C6 shows up as `/dev/ttyACM<n>`. The number depends on other
connected devices, so the stable name `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_…` is more reliable.

To flash firmware without `sudo`, your user must be in the `dialout` group:

```sh
sudo usermod -aG dialout $USER
```

**Log out and log back in** (or reboot) for the change to take effect. Check:

```sh
groups    # the list should include: dialout
```

## 3. Workspace and the Imp Lab repo

In a location of your choice (e.g. your home directory), create the workspace and clone the repo into it:

```sh
mkdir implab-ws
cd implab-ws
git clone https://github.com/lispio/ImpLab.git
```

## 4. Python environment and west

```sh
python3 -m venv .venv
source .venv/bin/activate
pip install west "ninja>=1.13"
```

`ninja` from PyPI is newer than the system one; from 1.13 it follows Twister's build limit (step 10,
"Load on the PC").

Check:

```sh
west --version
ninja --version    # 1.13 or newer
```

**Activate the environment in every new terminal** before working on the project:

```sh
cd <workspace>
source .venv/bin/activate
```

(The VS Code terminal does this automatically, see step 10.)

## 5. Fetch Zephyr and modules

```sh
west init -l ImpLab
west update
```

- `west init -l ImpLab` creates the west workspace from the manifest in the Imp Lab repo.
- `west update` fetches Zephyr and the modules listed in `ImpLab/west.yml`. This can take from a few
  to a dozen or so minutes.

## 6. Python dependencies and registering Zephyr with CMake

```sh
west packages pip --install
west zephyr-export
```

## 7. Toolchain (Zephyr SDK)

The ESP32-C6 is a RISC-V chip, so the `riscv64-zephyr-elf` toolchain is all you need:

```sh
cd zephyr
west sdk install -t riscv64-zephyr-elf
cd ..
```

The SDK is installed in your home directory. Toolchains for other boards can be added later; see
`west sdk install --help`.

Building without a board (`native_sim`) does not need the SDK. It uses the system `gcc` from step 1.

## 8. Espressif binary blobs

Radio support (Wi-Fi, BLE) on ESP32 requires the vendor's binary files:

```sh
west blobs fetch hal_espressif
```

## 9. Test: sample application

### 9.1 Without a board (`native_sim`)

```sh
west build -p -b native_sim zephyr/samples/hello_world -d build/sim
./build/sim/zephyr/zephyr.exe
```

Expected output includes the line:

```text
Hello World! native_sim/native
```

Stop it with `Ctrl+C`.

### 9.2 On the XIAO ESP32-C6 board

Connect the board over USB-C.

```sh
west build -p -b xiao_esp32c6/esp32c6/hpcore zephyr/samples/hello_world -d build/xiao
west flash -d build/xiao
(cd build/xiao && west espressif monitor)
```

- `west flash` and `west espressif monitor` find the port with the ESP32-C6 chip on their own. The search
  resets the board.
- `west espressif monitor` has no option to select the build directory. It looks in `./build` or in the
  current directory, so the monitor is started from inside `build/xiao`. The parentheses return the
  terminal to the workspace after the monitor exits. The monitor then finds `zephyr.elf` on its own.
- You can also set the port manually with `-p`, preferably using the stable name:

  ```sh
  ls -l /dev/serial/by-id/    # board: usb-Espressif_USB_JTAG_serial_debug_unit_…
  (cd build/xiao && west espressif monitor -p /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_*)
  ```

Expected monitor output includes the lines:

```text
*** Booting Zephyr OS build v4.5.0 ***
Hello World! xiao_esp32c6/esp32c6/hpcore
```

If you don't see them, press **RESET** on the board. The application may have printed its output before
the monitor connected.

Before that you will see `SHA-256 comparison failed … Attempting to boot anyway...`. It is expected at every
start: the board boots without the MCUboot bootloader ("ESP Simple boot"), the image is built without a SHA-256
digest, and the chip's ROM compares one anyway and boots the image.

Exit the monitor with `Ctrl+]`.

### 9.3 Several boards connected at once

Each board has a stable, unique name in `/dev/serial/by-id/` that contains the chip's MAC address:

```sh
ls -l /dev/serial/by-id/
```

```text
usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00 -> ../../ttyACM1
usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:02-if00 -> ../../ttyACM2
```

The `ttyACM` number can change every time you plug a board in; the MAC-based name does not. It lets you
always identify a specific board (e.g. with a label showing the end of its MAC).

Auto-detection in `west flash` and `west espressif monitor` picks the **first** ESP32-C6 board it finds.
With several boards connected, specify the port:

```sh
west flash -d build/xiao --esp-device /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00
(cd build/xiao && west espressif monitor -p /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00)
```

When working with one board for a while, you can set the port once for the whole terminal. `west flash`
reads the `ESPTOOL_PORT` variable; the monitor does not, so it gets it through `-p`:

```sh
export ESPTOOL_PORT=/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00
west flash -d build/xiao
(cd build/xiao && west espressif monitor -p $ESPTOOL_PORT)
```

In VS Code, the tasks from step 10.6 let you pick the board from a list.

## 10. VS Code

1. **Open the folder** `<workspace>/ImpLab` (File → Open Folder).
2. **Install the recommended extensions** (listed in [`.vscode/extensions.json`](../.vscode/extensions.json)):

   | Name | Publisher | Identifier |
   |---|---|---|
   | C/C++ | Microsoft | `ms-vscode.cpptools` |
   | Python | Microsoft | `ms-python.python` |
   | YAML | Red Hat | `redhat.vscode-yaml` |
   | CMake | twxs | `twxs.cmake` |
   | nRF DeviceTree | Nordic Semiconductor | `nordic-semiconductor.nrf-devicetree` |
   | nRF Kconfig | Nordic Semiconductor | `nordic-semiconductor.nrf-kconfig` |
   | Serial Monitor | Microsoft | `ms-vscode.vscode-serial-monitor` |
   | Tasks | actboy168 | `actboy168.tasks` |

   Use any one of these four methods:
   - click **Install** in the notification VS Code shows after opening the folder;
   - `Ctrl+Shift+X`, type `@recommended`, then click the cloud icon next to *Workspace Recommendations*
     (*Install Workspace Recommended Extensions*);
   - one at a time: `Ctrl+Shift+X`, type `@id:` followed by the identifier, e.g. `@id:ms-vscode.cpptools`;
   - from a terminal, in the `ImpLab` directory:

     ```sh
     python3 -c 'import json; print("\n".join(json.load(open(".vscode/extensions.json"))["recommendations"]))' \
       | xargs -L1 code --install-extension
     ```
3. **Disable PlatformIO and ESP-IDF for this workspace** if they are installed: right-click the extension,
   then *Disable (Workspace)*. Both take over C/C++ IntelliSense and the serial port, which conflicts with Zephyr.
4. **Select the Python interpreter**: `Ctrl+Shift+P`, then *Python: Select Interpreter*, then `../.venv/bin/python`.
   From then on, the VS Code terminal activates the environment from step 4 automatically.
5. Code completion and navigation in C use the `compile_commands.json` file, which every build generates.
   The project settings ([`.vscode/settings.json`](../.vscode/settings.json)) point to the build from step 9.2
   (`../build/xiao`, relative to `ImpLab`).
6. **Tasks.** [`.vscode/tasks.json`](../.vscode/tasks.json) is part of the repo, so VS Code loads it
   automatically when you open the folder; there is nothing to add. With the *Tasks* extension, the tasks
   appear as buttons in the bottom status bar:

   | Button | Task | What it does |
   |---|---|---|
   | **Imp Lab** | — | opens the list of all project tasks |
   | **Boards** | `Imp Lab: list boards` | shows connected Espressif boards and their ports |
   | **Build** | `Imp Lab: build (XIAO ESP32-C6)` | shows the list of applications: *Imp Nexus*, *Imp Nexus + web page and own network (web.conf)* (with the add-on), *Imp Nexus without a screen: web page, card reader and AHT10 (web.conf, headless.conf, headless.overlay)* (the version without a screen), *Imp Nexus + web.conf, measurement: memory and stacks in the log (stacks.conf, web_probe.conf)* (a measurement build), *Imp Nexus, measurement: stacks in the log (stacks.conf)*, *Imp Nexus, measurement: TLS client memory (tls_probe.conf)*, the node types (e.g. *node IL-TH1 (temperature and humidity, AHT10)*) and their measurement variants (*node IL-TH1, measurement: link every minute (link.conf)*: the link report every minute, *node IL-TH1, measurement: stacks in the log (stacks.conf)*); what each entry turns on: [build variants](firmware.en.md#build-variants); builds the chosen one into `build/xiao`. A new node type is added to the `app` list in `tasks.json` |
   | **UI on PC** | `Imp Lab: UI on PC` | builds Imp Nexus for `native_sim/native/64` and opens its screen (480×320) in a window; the mouse acts as touch; to stop: close the window or press `Ctrl+C` in the task terminal |
   | **Test** | `Imp Lab: test (native_sim)` | runs Twister: tests on `native_sim` and builds the applications for all boards (results in `build/twister`), then checks the memory budget (RAM ≤ 90%, libc heap for mbedTLS at least 72 KB, image fits the update slot) and compares the [codes](codes.en.md) with `errors.h` |
   | **Analyze** | `Imp Lab: analyze` | static analysis of Imp Lab code with the GCC analyzer (results in `build/analyze`); reports findings in Imp Lab code only |
   | **Coverage** | `Imp Lab: coverage` | the tests on `native_sim` with coverage and an HTML report of Imp Lab code (`build/coverage/report/index.html`); separate from **Test**, as it takes longer. `gcovr` comes with Zephyr's requirements ([coverage](firmware.en.md#test-coverage)) |
   | **Test on board** | `Imp Lab: test on board` | flashes the tests to the selected board and reads the results (in `build/twister-board`); flash the application again afterwards (**Flash**) |
   | **Flash** | `Imp Lab: flash` | flashes `build/xiao` to the selected board |
   | **Monitor** | `Imp Lab: monitor` | opens the monitor for the selected board |
   | **Flash + Monitor** | `Imp Lab: flash + monitor` | flashes and then opens the monitor for the same board |

   Without the extension, run the same tasks with `Ctrl+Shift+P`, then *Tasks: Run Task* (the build task
   also with `Ctrl+Shift+B`). Button labels and icons are set by `options.statusbar` in `tasks.json`; the
   label of the list button by `tasks.statusbar.select.label` in `settings.json`.

   - Tasks run in the workspace directory and use the Python environment from `.venv` on their own; you
     don't need to activate it.
   - The board is selected by [`scripts/select-board.sh`](../scripts/select-board.sh). With one board
     connected, it picks it automatically. With several, it shows a list in the task terminal:

     ```text
     1) usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:01-if00
     2) usb-Espressif_USB_JTAG_serial_debug_unit_58:E6:C5:00:00:02-if00
     Select a board (number):
     ```

     Type the number and press `Enter` (click into the task terminal first if it isn't focused).
   - Exit the monitor as usual with `Ctrl+]`.
   - **Load on the PC.** The **Test**, **Analyze**, **Coverage** and **Test on board** tasks run at low priority
     (`nice -n 19`). When you work in other programs meanwhile, the tasks give way and take longer. When the PC does
     nothing else, they run at full speed. They also build at most `IMPLAB_JOBS` things at once, by default half of the
     CPU cores rounded up (`(nproc + 1) / 2`, e.g. 3 with 5 cores, [`scripts/jobs.sh`](../scripts/jobs.sh)). To use
     another number on a given PC, set it in your shell's startup file (`~/.profile` for bash, `~/.zshrc` for zsh):

     ```sh
     export IMPLAB_JOBS=8
     ```

     VS Code reads it at start, so close and reopen VS Code after a change. A lower number loads the CPU
     less and uses less RAM, but the tests take longer. A higher one (at most the number of cores) is
     faster, but the PC may slow down meanwhile. With little RAM, choose a lower number. The same variable
     works when running from a terminal, e.g. `IMPLAB_JOBS=4 ImpLab/scripts/analyze.sh`. The limit covers
     all Twister builds together only with `ninja` 1.13 or newer (step 4); with an older one each build
     uses all cores.
   - To bind a task to a key, open *File → Preferences → Keyboard Shortcuts*, click the
     *Open Keyboard Shortcuts (JSON)* icon and add, e.g.:

     ```json
     { "key": "ctrl+alt+f", "command": "workbench.action.tasks.runTask", "args": "Imp Lab: flash + monitor" }
     ```

### Results of the Test and Analyze tasks

A task's result is at the end of its terminal. `terminated with exit code: 1` means something needs
fixing. The cause is **further up** in the output, not in the last lines: those show only the last
project. Without that line (or with `exit code: 0`) everything passed.

#### Analyze

Every project (application or test) has its own block, e.g.:

```text
== app/nodes/IL-TH1
   not analyzed (build stopped in Zephyr or a module, not ours): src/bignum_core.c adv.c
   /home/.../ImpLab/lib/node/node.c:229:85: warning: stack-based buffer over-read [CWE-126] [-Wanalyzer-out-of-bounds]
   (findings in Zephyr and modules, not ours: 4)
```

| Line | Meaning | What to do |
|---|---|---|
| `no findings in Imp Lab code` | no findings in Imp Lab code | nothing |
| `.../ImpLab/<file>:<line>:<column>: warning: ...` | an analyzer finding in Imp Lab code; the analysis fails | fix it, steps below |
| `build failed, see <log>` | the project did not build with the analyzer (a compile error, not an analyzer finding) | open the given log and look for the first `error:`; **Test** usually shows the same error |
| `not analyzed (build stopped in Zephyr or a module, not ours): ...` | a Zephyr or module file did not build with the analyzer: the analyzer itself crashed (e.g. `adv.c`, Bluetooth in Zephyr) or the module turns analyzer findings into errors (mbedTLS builds with `-Werror`, e.g. `bignum_core.c`, `asn1write.c`); the Imp Lab files are checked, and normal builds are not affected | nothing; after a Zephyr or SDK update, check whether the list of files changed |
| `(findings in Zephyr and modules, not ours: N)` | findings in Zephyr and module code, only counted | nothing |

A finding in Imp Lab code:

1. Open the project's log `build/analyze/<project>.log`; `/` in the name becomes `_`, e.g. `app/nodes/IL-TH1`
   → `build/analyze/app_nodes_IL-TH1.log` (in VS Code: `Ctrl+P` and the file name).
2. Search (`Ctrl+F`) for the place from the finding, e.g. `node.c:229`. Below it the analyzer shows the
   **event path** `(1)`, `(2)`, …: which `if` branches it took and how many times it went through a loop
   before it reached the problem. At the end, `note:` lines describe it, e.g. the size of the array and
   which byte is read.
3. Follow that path in the code and decide whether it can happen:
   - **it can**: it is a real bug. Fix it and, if possible, add a test that would catch it;
   - **it cannot**, because code in another file guards it or the loop never turns that many times:
     the analyzer sees one file at a time and gets lost in loops with a variable number of turns. First
     show it the condition right there in a simple way (e.g. a constant bound in the loop condition, a
     check before use) and add a comment why. If that does not help, switch off **only that one**
     warning and **only in that place** (`#pragma GCC diagnostic push` / `ignored "-W..."` / `pop`; the
     warning's name is in square brackets in the finding), with a comment why it is a false alarm.
     Example: `implab_node_measure()` in [`lib/node/node.c`](../lib/node/node.c). Never switch warnings
     off for a whole file or project.
4. Run **Analyze** again. The project's block should say `no findings in Imp Lab code`.

The line number is from the file at the time of the analysis; after changes to the file it may move.

#### Test

At the end there is Twister's summary, e.g.:

```text
INFO    - 17 of 30 executed test configurations passed (56.67%), 5 built (not run), 0 failed, 8 errored, ...
INFO    - The following issues were found (showing the top 10 items):
INFO    - 1) implab.nexus on xiao_esp32c6/esp32c6/hpcore (zephyr/gnu) error (Build failure - error: ...)
```

- `failed`: the test built and ran, but a test case did not pass;
- `errored`: it did not build (a compile, Kconfig or CMake error);
- `built (not run)`: builds for the board, normal (on the board, **Test on board** runs the tests);
- `filtered`: the scenario does not apply to that platform, normal.

On an error:

1. The list `The following issues were found` gives the scenario, the platform and a short reason. The
   full logs are in the scenario's directory in `build/twister/<platform>/.../<scenario>/`. Twister
   prints its path further up, in the line `INFO - .../build.log` of that scenario.
2. `build.log` (a build error): look for the **first** `error:`, as later ones are often only its
   consequences. With `CMake Error ... kconfig.cmake` the cause is further up, in the lines from
   `kconfig.py` (e.g. `Dependency loop`, an unknown option).
3. `handler.log` (a test did not pass): look for `FAIL`; next to it are the test case's name, the file and
   the line of the assertion that failed.
4. One scenario can be rerun on its own, faster than everything. The end of the output gives the
   command, e.g. `west twister -p native_sim/native -s implab.lib.sensors`.

After Twister, `check-budget.sh` checks the memory budget: `OK` for each item, or, when it does not fit, `OVER LIMIT`
(RAM), `TOO SMALL` (the libc heap below 72 KB, too little for mbedTLS) or `DOES NOT FIT` (the image in the update slot).
Then the memory use has to go down (stacks, buffers, disabled options); the budget is described in
[firmware](firmware.en.md).

At the end `check-codes.py` compares the list of [codes](codes.en.md) with `include/implab/errors.h` and ends with
`OK` or a list of differences (a missing code, another text, a weight). Then the table in `doc/codes.md` and
`doc/codes.en.md` or the text in `errors.h` has to be corrected.

---

## 11. ImpFamiliar (optional)

ImpFamiliar (`familiar`) is a command-line tool in the folder [`familiar/`](../familiar/) of this repo: the same work
as the VS Code tasks (build, flash, monitor, tests, checks) from any terminal, with your own collection of boards and
their roles. It has its own license (Apache-2.0) and its own documentation:
[getting started](../familiar/doc/getting-started.md). The VS Code tasks stay as they are; familiar is an addition.

Install it into the Python environment of the workspace (step 4), in the workspace directory:

```sh
source .venv/bin/activate
pip install -e ImpLab/familiar
cd ImpLab
familiar doctor               # is everything there: programs, paths, access to the ports
familiar run                  # the commands of Imp Lab, from ImpLab/familiar.toml
familiar run build --list     # the build variants, the same as the list of the Build task
```

[`familiar.toml`](../familiar.toml) is the Imp Lab configuration of familiar: the build variants, the commands and
the board type of the XIAO ESP32-C6. The build variants are listed in it and in the Build task; `familiar run check`
compares both lists (`scripts/check-variants.py`), with the other checks of the repo.

## First start

From a ready environment (steps 1–10) to the first readings on the card. You need: a XIAO ESP32-C6 with the display
module (Imp Nexus), a second XIAO ESP32-C6 with an AHT10 sensor (the node) and an SD card.

1. **SD card:** format it on a computer as FAT32 (MBR or without a partition table). Imp Nexus never formats the card
   itself ([card](devices.en.md#writing)).
2. **Imp Nexus, hardware:** connect the display module according to the pin assignment and insert the card
   ([hardware, Imp Nexus](hardware.en.md#imp-nexus)).
3. **Imp Nexus, firmware:** the **Build** task, entry *Imp Nexus*, then **Flash + Monitor** ([step 10](#10-vs-code)). The
   version with the local page: step 9.
4. **Imp Nexus, first setup:** on the screen the time zone and time (or Wi-Fi, then the time comes from SNTP), the PIN
   and Imp Nexus's name ([first setup](devices.en.md#first-setup)).
5. **Node, hardware:** AHT10 to 3V3, GND, SDA (D4) and SCL (D5) ([hardware, node](hardware.en.md#node-il-th1)).
6. **Node, firmware:** the **Build** task, entry *node IL-TH1 (temperature and humidity, AHT10)*, then
   **Flash + Monitor**. Note the `node_uuid` from the log at start; the LED blinks, as the node waits to be joined.
7. **Joining:** on Imp Nexus *Settings → Nodes → Add node* (a 2 min window) and choose the node with the same
   `node_uuid` as in the log ([joining](devices.en.md#joining-a-node)). The LED goes off.
8. **Readings:** the node's tile on the Home screen ([Home screen](devices.en.md#home-screen)); the data on the card in
   `IMPLAB/DATA/<year>/<date>.CSV`, the events in `IMPLAB/EVENTS.CSV`
   ([card format](card.en.md#2-the-card-and-the-files)).
9. **Optional local page:** build the entry *Imp Nexus + web page and own network (web.conf)* and turn on
   *Settings → Network → Web page*. The browser warns about the self-signed certificate; compare its fingerprint with
   the screen ([local page](devices.en.md#local-page)).

When something does not work: [environment problems](#troubleshooting), [join errors](devices.en.md#join-errors),
[codes](codes.en.md).

## Daily work

```sh
cd <workspace>
source .venv/bin/activate    # in a regular terminal (automatic in VS Code)
west update                  # after every change to west.yml
```

## Troubleshooting

| Symptom | Fix |
|---|---|
| `west: command not found` | Python environment not active; in the workspace run `source .venv/bin/activate` |
| `Permission denied: /dev/ttyACM…` | user not in the `dialout` group, or you didn't log in again (step 2) |
| board missing from `ls -l /dev/serial/by-id/` after connecting | try another USB-C cable (some are charge-only) or another USB port |
| flashed the wrong board (several connected) | specify the port (step 9.3) or use the tasks from step 10.6 |
| `Port … is in use by another program` | another program, usually the monitor, has the board's port open; close it (`Ctrl+]`); only one program can use the port at a time |
| task: `Permission denied` for `select-board.sh` | the script is not executable: `chmod +x ImpLab/scripts/select-board.sh` |
| monitor shows logs that don't come from the board | the given port belongs to another device; check `ls -l /dev/serial/by-id/` or omit `-p` |
| after flashing, the board doesn't start the application (stays in download mode) | `west flash -d build/xiao --reset-type watchdog-reset` |
| flashing fails | hold **BOOT**, press and release **RESET**, release **BOOT**, then run `west flash` again |
| `could not find build configuration` from `west espressif monitor` | monitor started outside the build directory; use `(cd build/xiao && west espressif monitor)` |
| a new file in `boards/` (e.g. `<board>.conf`) has no effect | an incremental build does not notice new configuration files; build from scratch: `west build -p …` (or delete the build directory) |
| missing binary blobs error when building for ESP32 | step 8, `west blobs fetch hal_espressif` |

## Changing the Zephyr version

1. Change `revision` in `ImpLab/west.yml`.
2. Run:

   ```sh
   west update
   west packages pip --install
   west blobs fetch hal_espressif
   ```

3. If the new version needs a different SDK (see `zephyr/SDK_VERSION`), install it as in step 7.
4. Build the sample from step 9 and check it on the board.
5. Check whether the switched-off analyzer warnings are still needed (a newer GCC analyzes code better):

   ```sh
   grep -rn "pragma GCC diagnostic ignored" ImpLab/lib ImpLab/app
   ```

   Remove the pragma and run **Analyze**; if the finding does not come back, leave it removed.
