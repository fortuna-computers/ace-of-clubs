# Wi-Fi configuration

![screenshot: the Wi-Fi window: the status (connected; network, address, signal, MAC), the Wi-Fi on box, Forget, the scanned networks with signal and channel, Scan and Connect (network names hidden)](img/wificonf.png)

The window version of the [`wifi`](../shell/wifi.md) command. It opens from the
Wi-Fi menu in the menu bar: **Configure...**.

## What it does

It shows the Wi-Fi status (state, network, addresses and the board's MAC
address), scans for networks, joins one, and switches the radio on and off.

## How to use it

- The **Wi-Fi on** box switches the radio on or off.
- **Scan** looks for networks (it takes about two seconds; the window stays
  live) and fills the list. Pick one and press **Connect...**: for a secured
  network it asks for the password.
- **Forget** removes the saved network (after a Yes/No question).

If the setting cannot be saved (no SD card), the window says it will not last a
reboot.
