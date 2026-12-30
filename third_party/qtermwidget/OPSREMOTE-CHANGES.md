# OpsRemote changes to QTermWidget

This copy of [QTermWidget](https://github.com/lxqt/qtermwidget) is based on
upstream commit `0a6d829649862c76904977675c60c3a609aa176e` (2026-10-18). It was
modified for OpsRemote by Thanos Athanasopoulos in 2026, as the licences
(GPL-2.0-or-later; LGPL-2.0-or-later for the library sources) require changed
files to state. The complete diff against upstream is in
[OPSREMOTE-CHANGES.patch](OPSREMOTE-CHANGES.patch).

| File | Change |
|---|---|
| `CMakeLists.txt` | Builds on Windows (MinGW): uses utf8proc for character widths, and leaves out the Unix pseudo-terminal sources. |
| `lib/Pty.h` | Selects the Windows `Pty` on Windows. |
| `lib/PtyWindows.h`, `lib/PtyWindows.cpp` | **New:** a `Pty` stand-in for Windows, where there are no Unix pseudo-terminals. © 2026 Thanos Athanasopoulos, LGPL-2.0-or-later. |
| `lib/History.h`, `lib/History.cpp`, `lib/BlockArray.cpp` | Scrollback history without `mmap()`/`getpagesize()` on Windows. |
| `lib/Session.cpp` | Ends a session without POSIX signals on Windows. |
| `lib/qtermwidget.h`, `lib/qtermwidget.cpp` | API additions: feed output from an external transport (SSH), a signal when the screen size changes, `userTyped()`, emitted for typing also when a local program runs in a pseudo-terminal (for broadcast and multi-exec), `selectionFinished()` when a selection is finished, `setEditMultilinePaste()`, `setPasteLineByLine()`, `setReadableText()`, and `pasteText()`, which pastes a given text as the clipboard is pasted. |
| `lib/TerminalDisplay.h`, `lib/TerminalDisplay.cpp` | The multi-line paste confirmation is a resizable window showing the whole text, in place of a fixed-size message box; the text can be edited there before it is pasted ("Edit the text", or `setEditMultilinePaste()` to open it editable). Several lines can be sent line by line, as if typed, instead of as one block (bracketed paste): "Send line by line" there, or `setPasteLineByLine()`. `selectionFinished()` is emitted when a selection is finished (mouse released, double- or triple-click), and `pasteText()` pastes any text the way the clipboard is pasted; text dropped on the terminal goes that way too. |
| `lib/Filter.h`, `lib/Filter.cpp`, `lib/qtermwidget_interface.h` | Links (web addresses and OSC 8 hyperlinks) can be switched off: `setLinksEnabled()` / `linksEnabled()`, so the link filters find nothing while off. |
| `lib/KeyboardTranslator.cpp` | The built-in keyboard table is made once and kept; before, each terminal made its own and it was never freed (about 1.5 KB each). |
| `lib/Vt102Emulation.cpp` | A terminal reset also switches off focus reports (mode 1004); before, they stayed on after a reset. |
| `lib/TerminalDisplay.cpp` | `AutoScrollHandler::eventFilter` casts an event to a mouse event only in the mouse cases; before, it cast every event (input method queries too), which is undefined behaviour (found by UndefinedBehaviorSanitizer, 2026-12-09). |
| `lib/TerminalDisplay.h`, `lib/TerminalDisplay.cpp` | `setReadableText()`: text whose contrast with its background is below 3:1 is drawn darker, or lighter on a dark background, as little as needed. Text whose colour and background the program set to the same colour (hidden on purpose) and drawing symbols (lines, blocks, Braille, Powerline) keep their colour. |
| `lib/TerminalDisplay.h`, `lib/TerminalDisplay.cpp` | The scroll bar paints its own strip in the window's colour; with Qt's "windows11" style it stayed black. |
| `lib/TerminalDisplay.cpp` | The "Output has been suspended" note says that its text is formatted instead of leaving Qt to guess: OpsRemote shows every text that does not say so as plain text, so that names and messages from servers never open files (2026-12-26). |
| `lib/Character.h`, `lib/Emulation.h`, `lib/Emulation.cpp`, `lib/Screen.h`, `lib/Screen.cpp`, `lib/Vt102Emulation.h`, `lib/Vt102Emulation.cpp`, `lib/TerminalCharacterDecoder.h`, `lib/TerminalCharacterDecoder.cpp`, `lib/TerminalDisplay.h`, `lib/TerminalDisplay.cpp`, `lib/Filter.cpp`, `lib/konsole_wcwidth.h`, `lib/konsole_wcwidth.cpp` | Characters are whole code points (`char32_t`, `std::u32string`) in place of `wchar_t`, which has 16 bits on Windows: emoji, flags and rare letters came in two halves there and were dropped. The width of such a sign is measured as it is drawn (before, cut to 16 bits: a debug build stopped there), and each is drawn on its own, so that signs after it stay in their columns. Half a flag is always one column wide (macOS 14 says two). (2026-12-28, for all systems.) |
| `lib/Session.cpp`, `lib/TerminalDisplay.h`, `lib/TerminalDisplay.cpp` | A terminal that has no place in the window yet cannot make the screen smaller (`hasPlace()`). Before, small letters made Qt's first size (100x30 pixels) count as a real one: text written meanwhile wrapped there and its start scrolled away (2026-12-30). |

Changed places in the sources are marked "OpsRemote addition".
