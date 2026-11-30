JK BMS C++/WinRT native widget - BUILD SOURCE ONLY
This is an uncompiled, untested replacement for the pairing-dependent C application.
Requires Windows 10 version 2004 or later (or Windows 11), Bluetooth LE and a recent Windows SDK.
On Windows install Visual Studio 2022 Build Tools with Desktop development with C++ and Windows 10/11 SDK. Open the x64 Native Tools Command Prompt and run Build_x64.bat in this directory.
If successfully built, run JK_BMS_WinRT_x64.exe. Close the phone/browser/Python BMS connection first. Do not pair the BMS in Windows settings. Scan, select your BMS and connect.
The app subscribes to FFE1 notifications and sends only JK02 0x96/0x97 monitoring requests; it does not change protection settings. The decoder follows the working Python version. It clears stale readings. Performance and hardware compatibility are not verified.
References: https://learn.microsoft.com/en-us/windows/apps/develop/devices-sensors/gatt-client ; https://learn.microsoft.com/en-us/uwp/api/windows.devices.bluetooth.bluetoothledevice.frombluetoothaddressasync
