# FTP window

## What it does

A two-pane FTP client: your files on the left, the server's on the right. The command-line
twin is [`ftp`](../shell/ftp.md). It speaks plain FTP (passive mode, binary): nothing is
encrypted, so the password and the files cross the network in the clear. Don't use it over
networks you don't trust. The Start menu has it under Internet > FTP.

```
ftpwin [ftp://[user[:password]@]host[:port][/path]]
```

With no argument the window opens not connected; press **Connect...** (Ctrl+K). With a URL
it connects at once and lists the URL's folder (the server's start folder when the URL has
no path). A URL with a user but no password opens the Connect dialog with the password
field focused. A bad URL or extra arguments print a usage line and exit 2. Without the
window manager it prints `ftpwin: can't reach the window manager: ...` and exits 1.

The window's title is `host - FTP` when connected and `FTP` otherwise.

## How to use it

### Bookmarks

The **Bookmarks** menu saves a server and folder and connects to it again in one pick.

- **Add Bookmark** (Ctrl+B, dim until connected) asks for a name (first suggestion: the host
  and the folder, `ftp.x.org/pub`) and saves the bookmark's URL: `ftp://[user[:password]@]host[:port]/folder`.
  An anonymous login has no user and port 21 is left out. A login with a user saves its
  password too, **in plain text**: opening the bookmark then logs in without the Connect dialog.
  `.ftp-bookmarks` is readable by anyone with the SD card (FAT has no permissions); delete a
  bookmark to forget its password. A bookmark whose password stopped working fails with the
  login error: delete it and add it again. Bookmarks saved before this have no password and
  still ask. On screen (menu, Organize, prompts) the password is never shown.
- **Organize Bookmarks...** edits (name and description), reorders and deletes them, and
  **Open** connects to the selected one. The dialog shows the selected bookmark's URL (without
  the password) and description under the list.
- Below a separator the menu lists the first 30 bookmarks by name (the URL without `ftp://` when
  a name is empty; a long name is cut with `...`); with more, a last item **More...** opens
  Organize. At most 100 bookmarks fit; adding one more says `100 bookmarks: delete some first`.
- Picking one on the server already open (same host, port and user) lists its folder; on another
  it closes the session and logs in as the URL says, asking for the password when the URL has a
  user but no password. A password written by hand in the URL is used. While a request or
  transfer runs the pick only says `busy: ...` in the status line. A URL that does not parse
  shows `Bad bookmark: URL`.

They live in `$HOME/.ftp-bookmarks` (`/sd/home/.ftp-bookmarks`), a text file, one line per
bookmark: the URL, a tab, the name and, optionally, another tab and a description. Without a usable `$HOME` the bookmark items are dim and
`ftpwin` logs `ftpwin: no HOME: bookmarks off`.

The first time (no `$HOME/.ftp-bookmarks` yet) the list is the eleven defaults from
`/sys/etc/ftp/bookmarks`, in the ROM: MOD music (Modland, NVG), the demoscene, Sinclair and
Commodore archives, text files, books by author, Project Gutenberg, Usenet FAQs, the RFCs and a
small test server (Rebex, whose demo password is in its URL), each with a description. `ftpwin`
logs `ftpwin: bookmarks: defaults from /sys/etc/ftp/bookmarks`. Loading writes nothing: the first
change (add, edit, delete, move) saves the whole list to `$HOME`, so a default you delete stays
deleted. To get the defaults back, delete `$HOME/.ftp-bookmarks`. Some folders are huge (Modland's
`Protracker/` has about 7,400 folders): the listing may take a while.

### The Connect dialog

Host, Port (21), User and Password. An empty user logs in as `anonymous`. The host, port
and user of the last successful login are remembered in the settings `ftp.host`, `ftp.port`
and `ftp.user` and filled in next time; **the password is never kept**.
A login that fails shows the server's message in a box, and the window stays not connected.

### Opening files

A double click or Enter on a file opens it in the program the [Files](files.md) app would
pick (its "Opening" list). A local file opens at once. A remote file is first downloaded to
a temporary folder, `/tmp/ftpwin` when the RAM drive exists, else `/sd/tmp/ftpwin`, and opens
when the download ends; Stop cancels it and nothing opens. The copy keeps the remote name and
replaces an older one without asking.

- A file over 1 MB first asks `Download NAME (size) to open it?`. A file whose size the
  server does not tell is not asked about.
- A file bigger than the free space of that drive is refused, and the message points to the
  **<** Download button to copy it somewhere else.
- While a transfer or listing runs, a double click on a remote file only says "Busy: wait or
  press Stop".
- ftpwin empties its temporary folders when it starts, never while it runs, since an editor may
  still have a copy open.
- Edits to the copy are not uploaded: save it somewhere and upload it with **>**.

### The panes

Both panes list folders first, then files, by name without regard to case, with the Name
and Size columns. The label above each pane shows its folder (`Local: /sd/home`,
`host: /pub`). A `..` row goes up; a double click or Enter on a folder opens it, and on a file opens the file (see "Opening files"). Select
several rows with Ctrl+click or Shift+click.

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
| > Upload, < Download | Ctrl+U, Ctrl+D | Copy the selected files across (see below). |

### Copying files

Select files in one pane and press the button between the panes that points the way:
**>** uploads the selected local files to the folder shown on the right, **<** downloads the
selected remote files into the folder shown on the left (also Transfer > Upload, Ctrl+U, and
Download, Ctrl+D). A button is dim until its pane has a selected file and the window is
connected and idle. You can also **drag** the selected rows from one pane to the other (a
copy, never a move); drop on a folder row to copy into that folder, elsewhere to copy into the
folder the pane shows.

**Folders** are copied with everything inside. Before a download starts the window lists the
server's folders one by one (`Scanning NAME... 12 files`; Stop works here too) and makes the
matching folders on this side; an upload makes the folders on the server first. A folder that
already exists is merged, and each existing file inside asks the question below (when
uploading, files inside a folder that already exists on the server are replaced without
asking: the window has not listed them). Links on the server are not followed: they are skipped
and counted (`2 links skipped` in the summary). Folders deeper than 16 levels are left out
(`1 folder too deep`).

The files go **one at a time**, in the order of the list. If a target file already exists you
are asked `NAME exists. Replace it?`: **Yes** replaces it, **No** skips that file, **Cancel**
queues nothing more (what was already queued still goes). While a file moves the status line
reads `Downloading NAME (2 of 5)  123 KB / 456 KB  27%  45 KB/s`; afterwards it shows
`5 files, 1.2 MB in 9 s`, or `3 files done, 1 failed: NAME: the reason`. A file that fails
does not stop the others. After a download the left pane is read again; after an upload, the
right one.

**Stop** (the Refresh button while something runs, or Esc) cancels the file being copied and
drops the rest of the queue. A download that was stopped or failed leaves no partial file.
The window uses one connection for everything, so while a transfer runs the right pane
cannot be browsed (`busy: transfer running`); the left one can. Closing the window during a
transfer asks `A transfer is running. Stop it and quit?`.

### New Folder, Rename, Delete (the server's side)

File > New Folder (Ctrl+Shift+N), Rename (F2) and Delete (Del), also in the right-click menu
of the right pane, act on the server. They are dim when not connected, while something runs,
or without a suitable selection (`..` never counts; Rename needs exactly one row). New Folder
and Rename ask for a name (no `/`; Rename keeps the entry in its folder). Delete asks
`Delete N items?`; folders are emptied and removed (the window lists them first, as for a
download, and Stop works). Each one reads the right pane again. The local pane only
navigates and receives files; use the [File Manager](files.md) for local changes.

The Help menu opens this page. Each request writes one line to the program's standard error
(`ftpwin: LIST /pub: 12 entries`, `ftpwin: GET /pub/a: 1234 bytes`, `ftpwin: PUT /x: error text`), which is the window manager's log when started from the
Start menu.
