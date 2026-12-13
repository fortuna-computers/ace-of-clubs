# wifi

Join and leave Wi-Fi networks. See [Wi-Fi and network](../../network.md).

## Synopsis

```
wifi [status]
wifi scan
wifi connect [SSID [PASSWORD]]
wifi on | off | forget
```

## Description

- `wifi` or `wifi status`: the state (`off`, `idle`, `connecting`,
  `connected`), the network, and the addresses.
- `wifi scan`: the networks around, strongest first.
- `wifi connect`: join a network and wait up to 20 seconds for an address.
  With no SSID it shows a scan to pick from; without a PASSWORD, for a secured
  network, it asks for one (typing is not shown). The network is saved and
  joined again at boot.
- `wifi on`, `wifi off`: switch the radio on or off. The choice (`wifi.enabled`)
  is kept across boots.
- `wifi forget`: remove the saved network.

## Examples

```sh
wifi scan
wifi connect MyNetwork
```

## Oddities

If the setting cannot be saved (no SD card), the command says it will not last
a reboot.
