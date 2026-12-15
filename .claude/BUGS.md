- init
  - not starting in graphic environment

- GUI
  - There's a general flicker, example, when I move the mouse over the main menu options, they all flicker, this applies in general to the GUI overall
  - Sometimes the application menu doesn't open anymore (actually quickly opens and closes on a single click), when that happens, it happens to the dialogs as well
  - File dialogs shoud show a folder "..", which has the same function as the "Up" button
  - On radio boxes, when selecting another radio the previous one stays selected (hashed line around)

- Menu
  - Reorganize menu as this:
    - About Ace of Clubs (window is blank)
    - ---
    - Accessories: Calculator, Notepad, Music Player
    - Programming: Terminal, IDE, Synthesizer, Pixel editor, Hex Editor, I2C bus
    - Games: ...
    - Settings
    - Help
    - (remove demos from list)
    - ---
    - (remove kshell)
    - Quit GUI (only if started manually)
    - Restart... (window is blank)
    - Turn off... (window is blank)
  - Window list icon should show a small number with the window count

- Terminal
  - If I click on the scheme dropdown, the whole Settings page hangs
  - Same thing for changing colors, maybe this problem is in the dropdown widget?
  - Add an option to include a vertical or horizontal inset (ex. horizontal 2 adds the empty space of 2 chars on the left and the right)

- Notepad
  - Opening the Find for the 2nd time doesn't do anything

- IDE
  - Buttons "Play/Stop" should now show up when choosing a projecgt
  - Call button "Run" instead of "Play"

- Markdown viewer
  - Use a different color for "code" text

- File manager
  - Use icons with transparent background
  - Use icons in the file list (one for folder, one for executable, one for other files)
  - Filenames are showing twice
  - A rename caused a reboot
  - In the file list, show date and size

- Calculator
  - The buttons are too big

- Synthesizer
  - Keypresses should play notes even if keyboard is not focused
  - Show letters on keyboard

- Music player
  - Change the icon of load file
  - Not playing in the headphones
  - I'm not sure if it is playing XM files

- Pixel editor
  - There's overlap in the pencil types title and the pencil types

- I2C bus
  - Window is too large for the screen

- Games
  - Add a (CTRL+ENTER for full screen) to the title

- Other
  - Audio quality is very bad. Should we bring an external library?
