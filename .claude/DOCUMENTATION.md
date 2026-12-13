# Documentation standard

The user documentation lives in `doc/` and follows this standard. `doc/` is the **single
source of truth**: every other place that shows the documentation is built from it, never
edited on its own.
- **On the web**: the `doc/` folder browsed on GitHub, linked from the project webpage (12.1).
- **On the computer** (later): once the Help application (9.12) is complete, the build
  copies `doc/` into the firmware. The Help app shows the pages with a tree of the sections
  on the left, rendered by the Markdown view widget (9.2.18).

Documentation is in English. Titles are short.

## Keeping it in sync

Documentation is always kept in sync with development, and writing it is DEVELOP's job
(`/dev`), because it needs the code and may need build changes (the examples):
- A code change updates the pages it affects (API, programs, apps, internals) in the same
  commit.
- New pages and larger rewrites are roadmap tasks (12.2 and later), planned and developed
  like code.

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
- Images (screenshots, the schematic) go in an `img/` folder next to the page. For now
  the Help app shows only their alt text as a placeholder, so always write alt text that
  is useful on its own. A format the computer can show may be added later.
- Keep tables narrow (few columns, short cells) and code lines at most 80 columns.

## Kinds of page

**Theory** (an overview or a concept): explanatory text, with ASCII diagrams where they
help.

**Reference** (an API header, a program, an app): follows a standard similar to
https://devdocs.io/c/algorithm/bsearch, but much less dense. No "See also" or references
section.

**APIs are documented by header, not by function.** One page per header, both for POSIX
and standard C headers (`stdio.h`, `unistd.h`, ...) and for Ace of Clubs' own headers. A
header page starts with a short introduction and a list of its functions:
- POSIX and standard C headers: the list says what is supported and what is not. Only
  the functions that behave differently from POSIX get a section of their own.
- Ace of Clubs headers: every function gets a section.

Templates:

Header page:

    # stdio.h
    What the header is for, in a few lines.
    ## Functions
    List of the functions (for POSIX: supported or not, one line each).
    ## name
    One section per documented function:
    ### Synopsis
    C prototype. Lua prototype, when a Lua binding exists.
    ### Description
    ### Parameters
    ### Return value
    ### Notes
    Only when there is something to note (limits, differences from POSIX).
    ### Example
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

**Lua.** Document the Lua bindings that exist today (the `posix` and `ace` modules).
Where a function has no binding, the page shows C only. When a binding is added, the
change that adds it updates the page.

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
  - POSIX APIs (one page per header)
  - Ace of Clubs APIs (one page per header)
  - GUI development (with a visual index of the widgets)
  - Examples (see above)
- **Ace of Clubs internals**
  - Hardware: what the computer is made of (ESP32-S3 N16R8, SD card, real-time clock,
    the graphics card link, UART and USB ports, power, buttons), the schematic (an
    image of `schematic.pdf`, the KiCad files in `schematic/`) and an explanation of it,
    block by block, with the pinout
  - Kernel overview
  - Boot sequence
  - Memory: internal RAM and PSRAM
  - Processes and the program loader
  - File systems: ROM disk and FAT
  - IPC
  - Kernel drivers
  - Kernel modules
  - Graphics card: a brief overview (what it does, how it is connected), then a link to
    its project page, https://github.com/fortuna-computers/fortuna-graphics-card
  - Networking
  - Build system
