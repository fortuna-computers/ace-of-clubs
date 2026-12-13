# Documentation standard

The user documentation lives in `doc/` and follows this standard. It is read in two
places from the same files:
- **On the computer**: the Help application (9.12) shows the pages with a tree of the
  sections on the left. The pages are rendered by the Markdown view widget (9.2.18).
- **On the web**: the `doc/` folder browsed on GitHub, linked from the project webpage (12.1).

Documentation is in English. Titles are short.

## Keeping it in sync

Documentation is always kept in sync with development:
- **DEVELOP** updates the reference pages (API functions, programs, apps) for anything it
  adds or changes, in the same commit as the code.
- **DOCUMENTATION** sessions (`/doc`) write and update the guides, overviews and theory pages.

## Tree

Documentation is organized as a tree, and the folders follow it. Each page is one `.md`
file (a leaf of the tree).

- Every folder has an `index.md`: a short introduction and an **ordered list of links**
  to its children (pages and subfolders). The order of that list is the order shown in
  the Help app's tree, and on GitHub it is the folder's landing page.
- File names are short, lowercase, with `-` between words, and **unique across `doc/`**,
  so search by name (9.12) finds one page.
- Links are relative (`../posix/stdio.md`, `#return-value`), so they work both on the
  computer and on GitHub.

## Rendering limits

Pages must look right in the Markdown view widget as well as on GitHub:
- No raw HTML (it is shown as text) and no Mermaid.
- Diagrams are ASCII art in code blocks.
- Images (screenshots) show only on the web: on the computer the widget shows `[alt]`.
  Always write alt text that is useful on its own. Images go in an `img/` folder next to
  the page and are not packed into the `/sys` ROM disk.
- Keep tables narrow (few columns, short cells) and code lines at most 80 columns.

## Kinds of page

**Theory** (an overview or a concept): explanatory text, with ASCII diagrams where they
help.

**Reference** (an API function, a program, an app): follows a standard similar to
https://devdocs.io/c/algorithm/bsearch, but much less dense. No "See also" or references
section. Templates:

Function (Ace of Clubs API, or a POSIX function that behaves differently):

    # name
    ## Synopsis
    C prototype, with its #include. Lua prototype, when a Lua binding exists.
    ## Description
    ## Parameters
    ## Return value
    ## Notes
    Only when there is something to note (limits, differences from POSIX).
    ## Example
    C, and Lua when a binding exists.

Shell program:

    # name
    ## Synopsis
    ## Description
    ## Options
    ## Examples
    ## Oddities
    Only when it differs from the usual Unix tool.

GUI application:

    # Name
    ![screenshot: <what it shows>](img/name.png)
    ## What it does
    ## How to use it
    ## Keys

**Lua.** Lua prototypes and examples are given only where a Lua binding exists (today:
the `posix` and `ace` modules). Where none exists, the page shows C only.

**POSIX.** The standard C and POSIX functions are not documented one by one: one page per
header (`stdio.h`, `unistd.h`, ...) lists the functions that are supported and what
differs. A function gets its own page only when it behaves differently from POSIX. Every
Ace of Clubs specific function gets its own page.

**Screenshots** where they help: user pages on GUI applications, the GUI library's
widgets.

## Examples

Examples are small programs that each show one specific thing, in C and in Lua (when a
binding exists). For example: send data over I2C, get the time, build a simple window.
There can be many of them.

They are real files in `doc/examples/` that the build compiles, so they can't go stale.
Each example page shows its file and explains it.

## Topics

- **User documentation**
  - Overview: the project, the hardware, the GUI and the shell
  - Getting started: first boot, keyboard, the shell and the GUI
  - Files and volumes: `/sys`, `/sd`, the SD card
  - Configuration: the `/etc` files
  - Wi-Fi and network
  - Applications
    - Ace of Clubs GUI applications
    - Ace of Clubs shell applications
    - POSIX applications (sbase tools, vi, Lua)
  - kshell
  - Oddities: what is different in Ace of Clubs from other computers
- **Developer documentation**
  - Getting started: the SDK, building a program, running it from the SD card
  - POSIX APIs (one page per header, see above)
  - Ace of Clubs APIs
  - GUI development (with a visual index of the widgets)
  - Examples (see above)
- **Ace of Clubs internals**
  - Kernel overview
  - Boot sequence
  - Memory: internal RAM and PSRAM
  - Processes and the program loader
  - File systems: ROM disk and FAT
  - IPC
  - Kernel drivers
  - Kernel modules
  - Graphics card and its SPI protocol
  - Networking
  - Build and tests
  - Hardware and pinout
