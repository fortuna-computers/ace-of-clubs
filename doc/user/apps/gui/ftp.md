# FTP window

A two-pane FTP client: your files on the left, the server's on the right. The command-line
twin is [`ftp`](../shell/ftp.md). It speaks plain FTP (passive mode, binary): nothing is
encrypted, so the password and the files cross the network in the clear. Don't use it over
networks you don't trust.

## Usage

```
ftpwin [ftp://[user[:password]@]host[:port][/path]]
```

With no argument the window opens not connected; press **Connect...** (Ctrl+K). With a URL
it connects at once and lists the URL's folder (the server's start folder when the URL has
no path). A URL with a user but no password opens the Connect dialog with the password
field focused. A bad URL or extra arguments print a usage line and exit 2. Without the
window manager it prints `ftpwin: can't reach the window manager: ...` and exits 1.

The window's title is `host - FTP` when connected and `FTP` otherwise.

## The Connect dialog

Host, Port (21), User and Password. An empty user logs in as `anonymous`. The host, port
and user of the last successful login are remembered in the settings `ftp.host`, `ftp.port`
and `ftp.user` and filled in next time; **the password is never kept**.
A login that fails shows the server's message in a box, and the window stays not connected.

## The panes

Both panes list folders first, then files, by name without regard to case, with the Name,
Size and Modified columns. The label above each pane shows its folder (`Local: /sd/home`,
`host: /pub`). A `..` row goes up; a double click or Enter on a folder opens it. Files do
nothing yet in this version.

The local pane starts in `$HOME`. The remote pane lists with `MLSD` when the server has it
and with `LIST` otherwise. While a listing runs the status line says `Listing PATH...` and
the **Refresh** button reads **Stop**; Stop (or Esc from the View menu) cancels it, and
the next request logs in again if the cancel cost the connection.

| Button | Key | What it does |
|---|---|---|
| Connect... | Ctrl+K | Ask for a server and log in. |
| Disconnect | | Close the connection. |
| Up | Alt+Up | Go to the parent folder of the pane that has the focus. |
| Refresh / Stop | F5 / Esc | Read both folders again; while a request runs, cancel it. |

The Help menu opens this page. Each request writes one line to the program's standard error
(`ftpwin: LIST /pub: 12 entries`), which is the window manager's log when started from the
Start menu.
