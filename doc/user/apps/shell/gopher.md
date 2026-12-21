# gopher

A Gopher browser.

## Synopsis

```
gopher [URL]
gopher -p URL
```

## Description

Without options it is a full-screen browser; it starts at URL, or at the
setting `gopher.home` when given none. With `-p` it prints one item to standard
output (useful in scripts). For a browser in a window, see
[Gopher window](../gui/gopherwin.md).

## Keys

| Key | Action |
|---|---|
| Up, Down (`k`, `j`) | move |
| PgUp, PgDn (`b`, Space) | a page up or down |
| Home, End (`<`, `>`) | first and last line |
| Enter, Right (`l`) | open |
| Backspace, Left (`h`) | back |
| `g` | go to an address |
| `/` | find |
| `q` | quit |

## Examples

```sh
gopher gopher://gopher.floodgap.com/
gopher -p gopher://gopher.floodgap.com/0/gopher/relevance.txt
```
