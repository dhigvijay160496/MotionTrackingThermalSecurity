# Zephyr RTOS Development Environment — Silicon Labs EFR32xG24 (Windows)

This repository documents the Windows setup for developing and flashing **Zephyr RTOS** applications on a **Silicon Labs EFR32xG24** development kit using **West**, **Zephyr SDK**, **Visual Studio Code**, and **SEGGER J-Link**.


## 1. System requirements

- Windows 10/11 and **PowerShell**
- Internet connection and sufficient disk space (Zephyr repositories and SDK can take several GB)
- Silicon Labs EFR32xG24 development board, appropriate USB data cable
- Windows package manager `winget`

All terminal commands below are **PowerShell commands** (not Command Prompt commands). Use a new PowerShell window after installing packages to pick up changes to `PATH`.

## 2. Install prerequisites — completed

Check `winget`:

```powershell
winget --version
```

Install the Zephyr prerequisites:

```powershell
winget install Kitware.CMake Ninja-build.Ninja oss-winget.gperf Python.Python.3.12 Git.Git oss-winget.dtc wget 7zip.7zip
```

You may be asked to accept installation agreements. Confirm Python 3.12:

```powershell
py -3.12 --version
```

## 3. Create Python virtual environment and install West — completed

Create the Zephyr workspace directory and virtual environment:

```powershell
cd $HOME
py -3.12 -m venv zephyrproject\.venv
```

Allow locally generated PowerShell activation scripts to run for the current user (only if activation is blocked):

```powershell
Set-ExecutionPolicy -ExecutionPolicy RemoteSigned -Scope CurrentUser
```

Activate the environment:

```powershell
.\zephyrproject\.venv\Scripts\Activate.ps1
```

The terminal prompt should show `(.venv)`. Install and verify West:

```powershell
python -m pip install west
west --version
```

**Verified in this setup:** `west` **v1.5.0**.

> **For subsequent PowerShell sessions:** activate the environment again:
>
> ```powershell
> cd $HOME\zephyrproject
> .\.venv\Scripts\Activate.ps1
> ```

## 4. Download Zephyr RTOS and modules — completed

With the virtual environment active, initialize Zephyr within the existing workspace:

```powershell
west init -m https://github.com/zephyrproject-rtos/zephyr "$HOME\zephyrproject"
```

Download the Zephyr modules, including the Silicon Labs hardware abstraction layer:

```powershell
cd $HOME\zephyrproject
west update
```

Check the retrieved repositories:

```powershell
west list
```

> `west update` downloads multiple repositories and can take several minutes.

## 5. Install Zephyr Python requirements and SDK — completed

Activate the virtual environment if necessary:

```powershell
cd $HOME\zephyrproject
.\.venv\Scripts\Activate.ps1
```

Install required Python packages as provided by West:

```powershell
python -m pip install @((west packages pip) -split ' ')
```

Export Zephyr's CMake package:

```powershell
west zephyr-export
```

Install the Zephyr SDK:

```powershell
cd $HOME\zephyrproject\zephyr
west sdk install
```

### 5.1 Fix for the 7-Zip `PATH` error (encountered and resolved)

During this setup, the SDK downloaded and extracted, but setup originally failed with:

```text
Zephyr SDK setup requires '7z' to be installed and available in the PATH.
FATAL ERROR: command "C:\<>\zephyr-sdk-1.0.1\setup.cmd /c" failed
```

Even though 7-Zip was installed, its executable was not on `PATH`. For the **current PowerShell session**, run:

```powershell
$env:Path += ";C:\Program Files\7-Zip"
7z
```

If the SDK has already been extracted, finish setup using the actual SDK version directory:

```powershell
& "$HOME\zephyr-sdk-1.0.1\setup.cmd" /c
west sdk install
```

Note: `$env:Path += ...` changes only the **current terminal session**, not the permanent Windows user/system `PATH`. If needed in future terminals, add `C:\Program Files\7-Zip` to Windows Environment Variables.

Verify SDK discovery:

```powershell
west sdk list
```

If your West release does not implement `west sdk list`, inspect its supported options or list SDK directories:

```powershell
west sdk install --help
Get-ChildItem "$HOME" -Directory -Filter "zephyr-sdk*"
```

**Verified in this setup:** Zephyr SDK **1.0.1**, SDK host tools installed, and `arm-zephyr-eabi` installed (ARM Cortex-M toolchain required for EFR32xG24).

## 6. Install and configure Visual Studio Code — completed

Install VS Code (if not already installed):

```powershell
winget install Microsoft.VisualStudioCode
```

In VS Code, open **Extensions** (`Ctrl+Shift+X`) and install:

| Extension | Purpose |
| --- | --- |
| **C/C++** (Microsoft) | C language support and IntelliSense |
| **CMake Tools** (Microsoft) | CMake project integration |
| **Cortex-Debug** | ARM Cortex-M debug integration |

Open **File > Open Folder** and select:

```text
C:\<>\zephyrproject
```

The path above reflects the machine used for this setup. Other users should substitute their own profile path (typically `$HOME\zephyrproject`).

### 6.1 Verify supported EFR32xG24 board targets

In an activated Zephyr PowerShell environment:

```powershell
cd $HOME\zephyrproject
west boards | Select-String "xg24"
```

Observed output:

```text
xg24_dk2601b
xg24_ek2703a
xg24_rb4186c
xg24_rb4187c
xg24_rb4188a
```

**Do not assume the board is `xg24_rb4187c` yet.** First check the **BRD number** printed on the removable Silicon Labs radio board. The `xg24_rb4187c` target is a likely candidate for a BRD4187C board.

## 7. Hardware connection and SEGGER J-Link — completed

### 7.1 Board identification

| Hardware | Verified value |
| --- | --- |
| Carrier board | BRD4002A Rev A07 |
| Removable radio board | BRD4187C Rev A01 |
| SoC family | EFR32MG24 / Cortex-M33 |
| Zephyr target | `xg24_rb4187c` |
| J-Link serial number | `440366770` |
| Virtual serial port on this PC | `COM3` |

The USB connection is through the mainboard's **DEBUG** USB port. Use a USB data cable.

### 7.2 Install SEGGER J-Link

Install **J-Link Software and Documentation Pack** for Windows from:
https://www.segger.com/downloads/jlink/

To locate the installed J-Link Commander:

```powershell
Get-ChildItem "C:\Program Files\SEGGER" -Filter JLink.exe -Recurse |
    Select-Object -ExpandProperty FullName
```

Launch J-Link Commander:

```powershell
& (Get-ChildItem "C:\Program Files\SEGGER" -Filter JLink.exe -Recurse |
    Select-Object -First 1 -ExpandProperty FullName)
```

### 7.3 Fix: Windows recognized USB, but J-Link Commander found no probe

The initial hardware query was too narrow: Windows displayed a generic **USB Composite Device** and **USB Serial Device (COM3)** instead of a device with `J-Link` in its name. This command showed the USB vendor ID `VID_1366`:

```powershell
Get-PnpDevice -PresentOnly |
    Where-Object { $_.InstanceId -match 'VID_1366' } |
    Format-Table FriendlyName, Status, InstanceId -AutoSize
```

At first, the `VID_1366&PID_0105&MI_02` **BULK interface** showed **Error**, even though COM3 worked. The SEGGER driver installer resolved this problem.

Close J-Link Commander, open PowerShell **as Administrator**, find the driver installer:

```powershell
Get-ChildItem "C:\Program Files\SEGGER" -Filter InstDrivers.exe -Recurse |
    Select-Object -ExpandProperty FullName
```

Run it:

```powershell
$driver = Get-ChildItem "C:\Program Files\SEGGER" -Filter InstDrivers.exe -Recurse |
    Select-Object -First 1
Start-Process -FilePath $driver.FullName -Verb RunAs -Wait
```

Reconnect the board, then check:

```powershell
Get-PnpDevice -PresentOnly |
    Where-Object { $_.InstanceId -match 'VID_1366' } |
    Format-Table FriendlyName, Status -AutoSize
```

**Verified after repair:**

```text
J-Link driver              OK
USB Composite Device       OK
JLink CDC UART Port (COM3) OK
```

### 7.4 Verify MCU connection in J-Link Commander

Launch J-Link Commander, then enter the following at its interactive prompts:

```text
J-Link> connect
Device> EFR32MG24B220F1536IM48
TIF> S
Speed> 4000
```

`S` selects **SWD**, and `4000` is the interface speed in kHz. Successful output included:

```text
Connecting to J-Link ...O.K.
J-Link S/N: 440366770
VTref=3.284V
Connected to:
  Device Family: Mighty Gecko
Found Cortex-M33 r0p4, Little endian.
Cortex-M33 identified.
```

The output also warned that the onboard J-Link uses firmware module V2 versus V3. **The target connection succeeded despite the warning**; update debugger firmware only if needed and by following the official Silicon Labs/SEGGER procedure.

Exit J-Link Commander before flashing:

```text
J-Link> exit
```

## 8. Hello World: build, flash, and serial verification — completed

### 8.1 Build the official sample

Open PowerShell, activate the virtual environment if necessary, and enter the Zephyr repository:

```powershell
cd $HOME\zephyrproject
.\.venv\Scripts\Activate.ps1
cd $HOME\zephyrproject\zephyr
```

Build:

```powershell
west build -b xg24_rb4187c samples/hello_world -p always
```

**Verified versions:** Zephyr `4.5.0-rc1` (checkout build `v4.5.0-rc1-470-ge989541ec34f`), West `1.5.0`, Zephyr SDK `1.0.1`, GCC ARM `14.3.0`.

The build completed all **182/182** steps. Reported memory usage:

| Region | Used | Capacity | Utilization |
| --- | ---: | ---: | ---: |
| Flash | 26,304 B | 1,536 KB | 1.67% |
| RAM | 4,184 B | 256 KB | 1.60% |

Build output includes `build/zephyr/zephyr.elf` and `build/zephyr/zephyr.hex`. A missing *Ccache* notice did not prevent compilation.

### 8.2 Flash firmware with J-Link

With the board connected and J-Link Commander closed, run:

```powershell
cd $HOME\zephyrproject\zephyr
west flash -r jlink
```

**Verified output:**

```text
-- west flash: rebuilding
ninja: no work to do.
-- west flash: using runner jlink
reset after flashing requested
JLink version: 9.84
Flashing file: C:<>zephyrproject\zephyr\build\zephyr\zephyr.hex
```

The flash command returned without an error. **Flashing overwrites firmware already stored on the board.**

### 8.3 Observe Hello World on UART

Install a serial terminal inside the Python virtual environment:

```powershell
python -m pip install pyserial
```

Connect to the board's virtual COM port (`COM3` on this PC) at **115200 baud, 8N1**:

```powershell
python -m serial.tools.miniterm COM3 115200
```

Press the mainboard's **RESET** button if the message doesn't appear immediately.

**Actual verified output:**

```text
*** Booting Zephyr OS build v4.5.0-rc1-470-ge989541ec34f ***
Hello World! xg24_rb4187c/efr32mg24b220f1536im48
```

A leading NUL character (`␀`) was observed once at reset; Hello World printed normally. Exit miniterm with **Ctrl+]**.

**Result: Zephyr firmware was successfully compiled, flashed, booted, and verified over UART on physical hardware.**

## 8A. Next: GPIO LED Blinky (planned; not tested yet)

Close miniterm before reusing the board, then build Zephyr's official Blinky sample in its own build directory:

```powershell
cd $HOME\zephyrproject\zephyr
west build -b xg24_rb4187c samples/basic/blinky -d build/blinky -p always
```

**Do not mark Blinky as verified until the build succeeds and the physical LED is observed blinking.** Once the build passes, flash from the matching build directory:

```powershell
west flash -d build/blinky -r jlink
```

Planned follow-up modules: GPIO LED, button input and interrupts; timers and PWM; UART, I2C, SPI, ADC; Zephyr threads and synchronization; watchdog, low-power modes, and wireless as supported by the hardware.

## 9. Troubleshooting and checks

Run these from an activated virtual environment:

```powershell
py -3.12 --version
west --version
west list
west sdk list
west boards | Select-String "xg24"
```

- **`west` not found:** activate `$HOME\zephyrproject\.venv` again and ensure `west` is installed in that venv.
- **`7z` not found:** add `C:\Program Files\7-Zip` to your PowerShell `PATH` (see Section 5.1).
- **Board target not found:** run `west update` and verify the checked-out Zephyr version and board identifiers.
- **Board not detected:** try a USB data cable and check the correct debug port, Windows Device Manager, and SEGGER drivers.
- **J-Link Commander reports no USB probe:** inspect `VID_1366` device status and repair the SEGGER driver if the BULK interface shows `Error` (Section 7.3).
- **No UART output:** ensure `COM3` is the current port, run miniterm at 115200 baud, and press RESET (Section 8.3).


## Official resources

- [Zephyr Getting Started Guide](https://docs.zephyrproject.org/latest/develop/getting_started/)
- [Zephyr board documentation](https://docs.zephyrproject.org/latest/boards/index.html)
- [Zephyr West documentation](https://docs.zephyrproject.org/latest/develop/west/index.html)
- [Zephyr SDK releases](https://github.com/zephyrproject-rtos/sdk-ng/releases)
- [SEGGER J-Link downloads](https://www.segger.com/downloads/jlink/)
