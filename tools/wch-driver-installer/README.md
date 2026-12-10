# WCH Driver Installer Helper

`wch-driver-installer.exe` is the only process elevated by the CH375 Sigrok
driver. It accepts only the compiled-in `wch-ch375-x64` entry ID. At build time
the driver manifest is converted to fixed file paths, sizes and SHA-256 values;
the helper checks these and the full manifest digest before it starts the
vendor's fixed `SETUP.EXE /S` command. It then calls the system
`UpdateDriverForPlugAndPlayDevicesW` API for the fixed
`USB\VID_1A86&PID_5537` hardware ID and packaged `CH375WDM.INF`, using forced
and noninteractive installation flags.

The helper does not accept an INF path, working directory, executable name or
additional installer arguments. It returns nonzero on validation, launch,
timeout, or driver-update failure. The parent Sigrok process decides success
only after a fresh PnP probe reports `CH375_A64` with problem code 0. Successful
installation is silent; failed or incomplete installation is reported once in
the parent process.
