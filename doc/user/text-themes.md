# Text themes

A text theme sets how a program's text looks: colors, font, margin and spacing. Each program
that shows text keeps its own pick, so Notepad can be light while the terminal is green. (The
Appearance page of [Settings](apps/gui/settings.md) is a different thing: it styles windows,
menus and buttons.)

Three themes are built in: `light` (black on white), `dark` (white on black) and `green`
(green on black).

## Your own theme

A theme is a text file `/sd/etc/textthemes/NAME.conf`. The name has 1-31 characters of lowercase
letters, digits, `_` and `-`. A file named like a built-in theme replaces it; delete the file to
get the built-in one back. A key left out takes the value of `light`.

```ini
[text]
bg = 0
fg = 6
link = 7
link_off = 2
heading = 6
code_bg = 1
dim = 2
sel_bg = 6
sel_fg = 0
bold = none
italic = none
font = 0
margin = 4
spacing = 0
```

| Key | Value |
|---|---|
| `bg`, `fg` | background and text color |
| `link`, `heading` | color of links and of headings |
| `link_off` | color of the links a program does not follow (in Wikipedia: red links, Category:, Special:, ...); `5` when left out |
| `code_bg`, `dim` | background of code, and the color of dim text |
| `sel_bg`, `sel_fg` | selection background and text |
| `bold`, `italic` | a color drawn instead of the style, or `none` for real bold or italic |
| `font` | a font name: `0`-`4` (built in) or the path of an `.fvf` file, such as `/sys/fonts/terminus-10x20.fvf` |
| `margin` | 0-32 pixels around the text |
| `spacing` | 0-8 pixels added between lines |

Colors are the 16 palette indices (0 black, 15 white; [the palette](../developer/formats.md#the-palette)).
A line the system cannot read is skipped, with a message on the debug console.

## Choosing a theme

The setting `<program>.text_theme` names the theme of a program (for example
`mdview.text_theme = dark`; see [Configuration](configuration.md)). Each program has a
View > Theme... item that sets it. Programs with a text theme: Notepad, the Markdown viewer
(`mdview`), Help, Web, Gopher, Gemini, Wikipedia, RSS, News and Mail start with `light` until
you choose another. The terminal, Frotz and CP/M start with `dark`. The terminal keeps its theme
under the name of the command it runs: a plain Terminal is `term`, and the CP/M window (`term
/sys/sh/cpm`) is `cpm`, so CP/M can be green while the shell is dark. In Frotz, a color the story
asks for stays; the theme gives the default colors, the font, the margin, the spacing and the
colors of bold and italic.

## The Theme dialog

View > Theme... lists the themes (the built-in ones are marked) with a preview of the one you
select. OK keeps it for that program; Cancel changes nothing.

- **Edit...** changes the selected theme: a drop-down for each color, the font, the margin
  and the spacing, with the preview following. **Save** replaces your theme; **Save as...**
  asks for a name (a built-in theme is never changed: save it under a new name).
- **Save as...** copies the selected theme under a new name.
- **Delete** removes one of your themes (a built-in theme it replaced comes back).
