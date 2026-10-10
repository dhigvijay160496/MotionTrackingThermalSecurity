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


## Official resources

- [Zephyr Getting Started Guide](https://docs.zephyrproject.org/latest/develop/getting_started/)
- [Zephyr board documentation](https://docs.zephyrproject.org/latest/boards/index.html)
- [Zephyr West documentation](https://docs.zephyrproject.org/latest/develop/west/index.html)
- [Zephyr SDK releases](https://github.com/zephyrproject-rtos/sdk-ng/releases)
- [SEGGER J-Link downloads](https://www.segger.com/downloads/jlink/)
