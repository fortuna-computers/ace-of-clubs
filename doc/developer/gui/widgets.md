# Widgets

The widgets of the widget library at a glance. Each is described, with its
functions and events, in the [widget reference](ui-widgets.md).

| Widget | Constructor | What it is for | Event |
|---|---|---|---|
| [Label](ui-widgets.md#label) | `ui_label_new` | static text | none |
| [Button](ui-widgets.md#button) | `ui_button_new` | a push button | `UI_CLICKED` |
| [Check box](ui-widgets.md#check-box-and-radio-button) | `ui_check_new` | an on/off choice | `UI_CHANGED` |
| [Radio button](ui-widgets.md#check-box-and-radio-button) | `ui_radio_new` | one choice out of a group | `UI_CHANGED` |
| [Text field](ui-widgets.md#text-field) | `ui_field_new` | one line of text, or a password | `UI_CHANGED`, `UI_ACTIVATE` |
| [Text area](ui-widgets.md#text-area) | `ui_area_new` | many lines of text, a log | `UI_CHANGED`, `UI_ACTIVATE`, `UI_AREA_CURSOR` |
| [Hex view](ui-widgets.md#hex-view) | `ui_hex_new` | bytes as hex and ASCII (viewing; editing comes later) | `UI_HEX_CURSOR` |
| [Scroll bar](ui-widgets.md#scroll-bar) | `ui_scroll_new` | scrolling and sliders | `UI_CHANGED` |
| [List box](ui-widgets.md#list-box) | `ui_list_new` | pick one or several rows | `UI_CHANGED`, `UI_ACTIVATE` |
| [Drop-down](ui-widgets.md#drop-down) | `ui_dropdown_new` | pick one item from a list that opens | `UI_CHANGED` |
| [Tree view](ui-widgets.md#tree-view) | `ui_tree_new` | a hierarchy of nodes that open and close | `UI_CHANGED`, `UI_ACTIVATE`, `UI_EXPAND`, `UI_COLLAPSE` |
| [Group box](ui-widgets.md#group-box) | `ui_group_new` | a frame with a caption around other widgets | none |
| [Image](ui-widgets.md#image) | `ui_image_new` | a picture from a card slot | none |
| [Progress bar](ui-widgets.md#progress-bar) | `ui_progress_new` | how far a task has got | none |
| [Slider](ui-widgets.md#slider) | `ui_slider_new` | pick a number in a range | `UI_CHANGED` |
| [Tab strip](ui-widgets.md#tab-strip) | `ui_tabs_new` | a row of tabs to switch pages | `UI_CHANGED`, `UI_TAB_CLOSE` |
| [Split](ui-widgets.md#split) | `ui_split_new` | two panes with a draggable bar | `UI_SPLIT_LAYOUT`, `UI_CHANGED` |
| [Terminal](ui-term.md) | `ui_term_new` | a terminal emulator | `UI_TERM_*` |
| [Code editor](ui-code.md) | `ui_code_new` | source code: line numbers, undo, brackets, find | `UI_CHANGED`, `UI_CODE_CURSOR`, `UI_CODE_FIND`, `UI_CODE_REPLACE` |
| [Message box](ui.md#message-and-input-boxes) | `ui_message_box` | a dialog with a text and buttons | `UI_DIALOG_DONE` |
| [Input box](ui.md#message-and-input-boxes) | `ui_input_box` | a dialog asking for text | `UI_DIALOG_DONE` |
| [Custom widget](ui.md#custom-widgets) | `ui_widget_new` | anything, drawn by your own proc | yours |

To see them all at work, run the demo program, `/sys/tests/uidemo` (also in the
Start menu, under Demos, as "Widgets demo"); its source is
`programs/tests/uidemo/`. It opens all its windows; `uidemo NAME...` opens only
the named ones (`counters`, `buttons`, `choices`, `fields`, `scrollbars`,
`lists`, `dropdowns`, `menus`, `group`, `areas`, `dialogs`, `tree`, `markdown`, `hex`, `code`).

## Screenshots

The demo's windows.

![screenshot: labels and buttons: a centered two-line label, OK (the default), Cancel, a disabled button and "Click me"](img/ui-buttons.png)

![screenshot: check boxes (one disabled and checked), two radio groups and a label showing the choices](img/ui-choices.png)

![screenshot: text fields: a name with its text selected, a password field, a field limited to 5 bytes and a disabled one](img/ui-fields.png)

![screenshot: text areas: a word-wrapped notes area, a no-wrap area with a horizontal scroll bar, and a read-only log](img/ui-areas.png)

![screenshot: horizontal and vertical scroll bars with their values, and a disabled one](img/ui-scrollbars.png)

![screenshot: list boxes: a single-choice list, a multiple-choice one and a disabled one, with scroll bars](img/ui-lists.png)

![screenshot: drop-downs, closed: a color, a long list, a disabled one and one at the window's bottom](img/ui-dropdowns.png)

![screenshot: group boxes holding two framed images, progress bars (one with its percent, one moved by -10 and +10, a busy bar) and two radio groups](img/ui-group.png)

![screenshot: buttons that open the message and input boxes](img/ui-dialogs.png)

![screenshot: custom widgets: counter boxes, one disabled, two in a panel that clips the one half outside it](img/ui-counters.png)
