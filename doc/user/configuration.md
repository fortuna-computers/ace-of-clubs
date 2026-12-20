# Configuration

## Settings: `system.conf`

Settings are kept in a text file with sections:

```
[wifi]
hostname = ace-of-clubs

[ntp]
server = pool.ntp.org
```

There are two files:

- `/sys/etc/system.conf`: the built-in defaults, part of the firmware.
- `/sd/etc/system.conf`: yours. A key here counts instead of the one built in;
  a key left out keeps the built-in value.

Format: `[section]` names (letters, digits, `_`, `-`), `key = value` lines
(spaces around the value are dropped; no quotes), and `#` comments only at the
start of a line. A bad line is skipped and logged.

Use the `config` command ([config](apps/shell/config.md)) to read and change
them without editing the file:

```sh
config                          # every setting and where it comes from
config get wifi.hostname
config set clock.utc_offset -03:00
config unset clock.utc_offset
```

Settings are read when the program that uses them needs them; some, such as
`init.session`, only at boot.

### The settings

| Setting | Default | Meaning |
|---|---|---|
| `init.session` | `wm` | what `init` starts: `wm` (window manager and shell) or `sh` (shell only) |
| `fs.tmp_size` | `1M` | the size of the RAM drive `/tmp` that `init` creates at boot: 64K to 4M (`K` and `M` suffixes); empty or `0`: no drive ([ramdisk](apps/shell/ramdisk.md); Settings, [RAM drive page](apps/gui/settings.md#ram-drive)) |
| `init.services` | empty | the services `init` starts at boot, separated by spaces ([init](apps/shell/init.md#services)) |
| `services.NAME` | `telnetd`, `httpd`, `sshd` | a service: the command `init` runs for `NAME`, at most 8 ([init](apps/shell/init.md#services)) |
| `remote.password` | not set | the password of the remote-access servers (`telnetd`, `httpd`, `sshd`); 1 to 64 bytes, required by `telnetd` and `httpd` (`sshd` also takes keys: it needs a password or an `authorized_keys` file) |
| `remote.allow` | `lan` | who may connect to them: `lan` (127/8, 10/8, 172.16/12, 192.168/16, 169.254/16) or `any` |
| `httpd.port` | `80` | the port of the file server ([httpd](apps/shell/httpd.md)) |
| `sshd.port` | `22` | the port of the SSH server ([sshd](apps/shell/sshd.md)) |
| `gpu.clock_khz` | not set | the SPI clock of the graphics card link in kHz (100 to 80000); not set: the clock the card advertises. Too high a clock garbles the screen: remove the setting to go back |
| `wifi.enabled` | `yes` | `no` keeps the radio off across boots |
| `wifi.hostname` | `ace-of-clubs` | the name given to the router (DHCP) |
| `clock.utc_offset` | not set | minutes east of UTC as `+HH:MM` / `-HH:MM`; the zone of the clock: not set means UTC |
| `ntp.enabled` | `yes` | set the clock from the network |
| `ntp.server` | `pool.ntp.org` | the NTP server |
| `ntp.interval` | `3600` | seconds between syncs (15 or more) |
| `ssh.user` | not set | the user name `ssh` logs in as when the command line gives none ([ssh](apps/shell/ssh.md)) |
| `gopher.home` | `gopher://gopher.floodgap.com/` | the page `gopher` opens with no URL |
| `weather.units` | `metric` | `weather`'s units: `metric` (°C, km/h, mm) or `imperial` (°F, mph, inch) |
| `news.api_key` | `test` | the Guardian API key for `news` (the shared `test` key may be refused: get a free one, [News](apps/gui/news.md)) |
| `wm.*` | see below | the window manager's theme |
| `ui.*` | see below | colors of widgets in GUI programs |
| `term.*` | see below | the `term` program: `font`, `fg`, `bg`, `scrollback` |
| `<program>.text_theme` | `light` or `dark` | the [text theme](text-themes.md) of a program with a text view (`notepad`, `mdview`, `help`, `web`, `gopherwin`, `gemini`, `wiki`, `rss`, `news`, `mail`); View > Theme... sets it |
| `ide.*` | see the IDE page | the IDE's settings, written by its Edit > Settings ([IDE](apps/gui/ide.md)) |
| `frotz.*` | `font` | the `frotz` program: `font` (0-4, or the path of an `.fvf` font file; saved from View > Font...) |
| `notepad.*` | `wrap`, `statusbar` | the `notepad` program: `wrap`, `statusbar` (it saves them when changed from its menus; the font is in the text theme) |

The built-in file `/sys/etc/system.conf` lists every key, with a comment each.
The Wi-Fi network name and password are not in `system.conf`: `wifi connect`
and the Wi-Fi configuration window save them in the board's flash memory.

### The theme

`wm.*` and `ui.*` keys are colors, as numbers 0-15 from the graphics card's
16-color palette, plus a few choices (`wm.desktop_pattern`: `none`, `dots` or
`checker`; `wm.font`: 0-4; `wm.clock_format`: a `strftime` format such as
`%H:%M`; `wm.show_monitor`: `yes` or `no`, the system monitor panel on the
desktop, with its colors `wm.monitor` (graphs, bar and text) and
`wm.monitor_back` (a color, or `none` for the desktop's plain color); `wm.public_ip_url`: the `http://` address the panel asks for the public IP, empty for no lookup; `wm.screensaver`: the [screen saver](apps/gui/screensaver.md)'s file name in `scrsavers/`, or `none`, and `wm.screensaver_minutes`: minutes idle before it starts, default 10, 0 for off). The comments of `/sys/etc/system.conf` list every key. Apply a change
with `wm reload`, or change them in the [Settings](apps/gui/settings.md)
window, which also offers ready-made themes.

### Themes

The [Settings](apps/gui/settings.md) app's Appearance page offers ready-made
themes: files `NAME.conf` in `/sys/etc/themes` (built in: `classic`, `dark` and
`high-contrast`) and in `/sd/etc/themes` (yours; a file named like a built-in
one replaces it). A theme has the same shape as `system.conf`: the `[wm]` and
`[ui]` keys of the list above, except the desktop's and `clock_format`, which
have their own pages; a key left out keeps its current value. To make one,
copy a built-in file from `/sys/etc/themes` to `/sd/etc/themes/mine.conf`, edit
the colors (0-15, see [the palette](../developer/formats.md#the-palette)) and
pick it in Settings.

## The shell's start file: `.shrc`

An interactive `sh` runs `$HOME/.shrc` (`/sd/home/.shrc`) line by line before
the first prompt: a good place for aliases and variables.

```sh
alias ll='ls -l'
PATH=$PATH:/sd/mytools
```

A failing line is reported as `sh: FILE:LINE: ...` and the next one runs; the
file can never lock you out.

## The Start menu: `start.menu`

The programs in the window manager's Start menu come from two files read each
time the menu opens: `/sys/etc/start.menu` (built in) and `/sd/etc/start.menu`
(yours). Your top-level entries come after the built-in ones, and a section
named as a built-in one adds to it.

```
# Label = command line
Terminal = /sys/wm/term

[Demos]
Widgets demo = /sys/demos/uidemo
-
```

- `Label = /absolute/path arg arg`: an entry. The first word is an absolute
  path; arguments are split on spaces (no quotes).
- `[Name]`: a submenu with the entries below it.
- `[]`: top-level entries again, from this line on. The menu follows the order
  in which entries and sections first appear, so `[]` puts single entries (the
  built-in Settings and Help) after the submenus.
- `-`: a separator.
- Labels are at most 40 bytes. Programs started here write to the window
  manager's log.
