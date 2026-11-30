# JK BMS Windows Widget – Bluetooth Battery Monitor for Windows 10/11

[![Download latest EXE](https://img.shields.io/badge/Download-Windows%20x64%20EXE-22c55e?style=for-the-badge&logo=windows)](https://github.com/smruchira/JK_BMS_Windows_Widget/releases/latest/download/JK_BMS_WinRT_x64.exe)

[![Latest release](https://img.shields.io/github/v/release/smruchira/JK_BMS_Windows_Widget)](https://github.com/smruchira/JK_BMS_Windows_Widget/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/smruchira/JK_BMS_Windows_Widget/total)](https://github.com/smruchira/JK_BMS_Windows_Widget/releases/latest)
[![Build](https://github.com/smruchira/JK_BMS_Windows_Widget/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/smruchira/JK_BMS_Windows_Widget/actions/workflows/build.yml)
![Platform](https://img.shields.io/badge/Windows-x64-blue)
![Language](https://img.shields.io/badge/C%2B%2B-WinRT-blue)
![Bluetooth](https://img.shields.io/badge/Bluetooth-LE-0078D4)


<img width="305" height="230" alt="image" src="https://github.com/user-attachments/assets/c51c2eef-2740-4b35-97ff-91458d798876" />

<img width="1920" height="1080" alt="image" src="https://github.com/user-attachments/assets/4a38b54d-beb6-4a52-b2e1-6ed8973a7871" />


A lightweight, portable **JK BMS Bluetooth battery monitor for Windows**. View real-time battery state of charge (SOC), pack voltage, current, power and cell voltage difference in a compact desktop widget. Connect directly to a compatible Jikong (JK) smart battery management system over Bluetooth Low Energy (BLE), without manually pairing in Windows, a phone, USB adapter, Python or browser.

Built in native C++/WinRT with a Win32 interface, the widget is designed for low resource usage on Windows laptops and desktops. Useful for monitoring compatible DIY LiFePO4 battery packs, solar energy storage and off-grid battery systems.

## Download JK BMS Windows software

**[Download the latest portable Windows x64 executable](https://github.com/smruchira/JK_BMS_Windows_Widget/releases/latest/download/JK_BMS_WinRT_x64.exe)**

Alternatively, visit [GitHub Releases](https://github.com/smruchira/JK_BMS_Windows_Widget/releases) and download `JK_BMS_WinRT_x64.exe` from the Assets section. No installer is required. A SHA-256 checksum is provided with each automated release.

## Features

- Direct Bluetooth LE connection using Windows Runtime APIs; no manual Windows pairing required.
- Real-time JK BMS battery data, refreshed on the desktop approximately once per second.
- Large SOC percentage with a battery progress bar.
- Remaining and total battery capacity (Ah).
- Pack voltage, average cell voltage and active cell count.
- Signed charging/discharging current (A), calculated power (W) and idle/charging/discharging status.
- Cell voltage difference (delta, mV) and current limit utilization when available.
- Compact 244 × 184 logical-pixel, frameless dark widget with rounded corners.
- Drag to reposition, optional always-on-top mode and expandable Bluetooth controls.
- Automatic reconnection during a monitoring session; stale readings are hidden.
- Native Win32 rendering, no browser engine, Python runtime or continuous animations.
- Read-only monitoring requests; no battery settings or firmware updates.

## Desktop widget

Example readings (illustrative, not a screenshot):

```text
JK BMS         LIVE       ... ×
STATE OF CHARGE
100%         104.5 / 105.0 Ah
                        Idle
[============================]
PACK VOLTAGE          CURRENT
53.55 V               -0.4 A
Avg 3.347 V           -21 W
Delta 3 mV | 16 cells
0% of 150 A limit
```

## System requirements and compatibility

| Requirement | Details |
| --- | --- |
| Operating system | Windows 10/11, 64-bit; Windows 10 22H2 or newer recommended |
| Bluetooth | Working Bluetooth Low Energy adapter and Windows driver |
| BMS | Compatible JK BMS using the JK02 BLE protocol (32-cell-layout data frames) |
| Installation | Portable EXE; no Python, browser or separate C++ runtime installation |
| Internet | Not required for live battery monitoring after download |

The compact native widget has been reported working on Windows with the JK-B2A24S15P, hardware V18A / firmware V18.00. Other JK BMS models and firmware versions may use different packet layouts and are not confirmed compatible. This is not a universal BMS monitor; Daly, JBD and other protocols are not supported by the current decoder. Windows 11 and other model combinations have not been independently tested here.

## How to connect JK BMS to a Windows PC

1. Download the latest EXE from Releases.
2. Enable Bluetooth on your PC. Make sure the BMS is powered and in Bluetooth range.
3. Disconnect other monitoring apps, including the JK BMS mobile app or a browser-based BLE monitor.
4. Launch `JK_BMS_WinRT_x64.exe`. The widget scans for nearby BLE devices automatically.
5. Select your JK BMS from the dropdown, then click **Connect**. Do not manually pair it in Windows Bluetooth settings.
6. The connection controls collapse and the live dashboard appears once readings arrive.

### Widget controls

| Action | Control |
| --- | --- |
| Move the widget | Drag the widget body |
| Show/hide Bluetooth controls | Click the three-dot menu |
| Keep above other windows | Right-click → Always on top |
| Disconnect | Open connection controls → Disconnect |
| Close | Click × or right-click → Exit widget |

## Troubleshooting

**BMS not visible?** Close the phone or browser monitor, check Bluetooth is enabled, move closer to the battery and click Scan again. Some devices advertise without a recognizable name. Only select a device you own and recognize.

**Connected but no data?** Wait for valid readings, check the BMS model and firmware, and try reconnecting. Older or different firmware can use unsupported data frames. Report the model, hardware and firmware version in an issue.

**Windows SmartScreen warning?** The release is not digitally signed. Download only from this repository, inspect the source if desired and verify the checksum before deciding whether to run the application. Do not disable Windows security protections.

**Where is the taskbar icon?** The compact widget uses a tool window and does not show a normal taskbar button. Use the widget's own close button or right-click menu.

To verify the downloaded file with PowerShell:

```powershell
Get-FileHash .\JK_BMS_WinRT_x64.exe -Algorithm SHA256
```

Compare the result with `JK_BMS_WinRT_x64.exe.sha256` in the same release. A matching hash verifies file consistency with the published checksum; it does not replace a digital signature.

## Build from source

Requirements: Visual Studio 2022 with Desktop development with C++, an x64 MSVC toolchain and Windows SDK including C++/WinRT headers.

Open the x64 Native Tools Command Prompt for VS 2022, clone this repository and run the included build script (if present):

```cmd
git clone https://github.com/smruchira/JK_BMS_Windows_Widget.git
cd JK_BMS_Windows_Widget
Build_x64.bat
```

Or build via GitHub Actions. The workflow compiles the x64 executable, uploads a build artifact and publishes a versioned GitHub Release with the portable EXE and SHA-256 checksum after a successful build on `main`. It uses the repository's built-in `GITHUB_TOKEN` rather than a personal access token.

The native widget uses `BluetoothLEAdvertisementWatcher` for discovery, `BluetoothLEDevice` and GATT for connection/notifications, and the JK02 protocol for battery data decoding. It calculates power from pack voltage and current. Actual CPU usage and RAM consumption depend on the PC and Bluetooth driver; formal performance benchmarks have not been published.

## Feedback and contributions

Report bugs or suggest improvements through [GitHub Issues](https://github.com/smruchira/JK_BMS_Windows_Widget/issues). Include Windows version, BMS model, hardware/firmware version and a description of the problem. Redact Bluetooth addresses or other private information from logs and screenshots.

If the widget is useful, consider starring the repository.

## Disclaimer

Independent community project; not affiliated with or endorsed by JK BMS / Jikong. This software is for monitoring only, not a safety controller or substitute for the BMS protections. Always follow battery and manufacturer safety guidance. Source and binaries are provided subject to any license explicitly included in this repository.
