# Meridian Studio

Start `meridian-studio.exe` on Windows. The calculator opens with the cursor in the expression field. Enter a calculation such as `10[km] -> m` and press **Enter**. The result appears below the expression and at the top of the tape.

The Calculator and Tape views share an input line. Plot keeps a separate draft. All three views share one calculator session, including variables, user-defined functions, angle mode and precision.

## Entering expressions

- **Enter** runs the current line. After success, Studio selects the line so you can type the next expression. On an error, it highlights the character at the reported byte position, if available. If you start editing, change the selection or move to another control during a calculation, the reply goes to the tape without moving the caret.
- **Up** recalls an older input. **Down** moves toward newer inputs and eventually restores the draft you were editing. Editing a recalled expression starts a new draft.
- The on-screen **=** key evaluates. The **x =** key inserts an equals sign for an assignment. To store a variable, enter `x = 2`. The **EE** key inserts the exponent marker in numbers such as `1.5e6`.
- **2nd** exposes inverse trigonometric functions, powers and matrix operations. **1st** brings back the primary keys. The **ln** key inserts the natural logarithm and **log₁₀** inserts the base-ten logarithm. Select part of the expression before pressing a function key to wrap the selection. Otherwise the caret lands inside the parentheses. The closing bracket keys step over a matching bracket already at the caret.
- After a numerical result marked **=**, an on-screen arithmetic operator, power or factorial continues with `ans` while the submitted line remains selected. When typing, you can enter `ans * 2` directly.
- Use calculator commands in the same field. `:help` opens the engine guide, `:vars` lists names, and `:examples` shows more expressions.

The engine accepts **16,384 UTF-8 bytes per line**. Some characters need several bytes. Paste one expression at a time with **Ctrl+V** or **Shift+Insert**. Studio accepts a trailing line break. Pasting multiple lines or exceeding the byte limit leaves the previous text and selection in place.

## Library and settings

Press **F1** or **Ctrl+K** to search built-in functions and examples. Type part of a name, signature, group or description. Multiple search words narrow the list. Use **Up**, **Down**, **Page Up** or **Page Down**, then press **Enter**. You can also double-click an entry or select **Insert**.

A function inserts a call in the current editor. A calculator example replaces the calculator line and waits for **Enter**. Only entries in the **Plot** group that show an expression in `x` draw immediately. Commands beginning with `:` always open for editing.

| Search for | What the example does |
| --- | --- |
| *repeating decimal* | Find the repeating digits of 1/7 with [exact arithmetic](exact.md) |
| *bits* | Inspect the [binary64 value](programmer.md) stored for 0.1 |
| *uncertainty* | Propagate [measurement uncertainty](uncertainty.md) from a circle's radius to its area |
| *gradient* | Differentiate a function of two variables |
| *text graph* | Compare sine and cosine in a single tape reply with `:plot sin(x),cos(x)` |
| *SVG* | Save the same two curves as a [vector graph](graph.md) |
| *domain* | Write a [complex domain coloring](domain.md) image to PNG |
| *CSV* | [Import or export a numeric table](csv.md) |
| *workspace* | Save or load calculator state |

**Read file** and **Write file** entries select the placeholder `FILE`. Type a path and keep the supplied `.csv`, `.png` or `.svg` extension where present. You can also paste a complete Unicode path from Explorer’s **Copy as path** command. A quoted path or a filename ending in the supplied extension replaces both `FILE` and the extension. Review the entire command before pressing **Enter**. Opening the example leaves your files untouched.

The angle button or **Alt+A** chooses radians, degrees, gradians or turns. The digits button or **Ctrl+,** opens precision presets, number formats and the color scheme. Check marks show the active number format and matching presets, including after a workspace load or undo. At narrow widths the digits button shows an ellipsis. Studio adapts the layout to the monitor’s scale and available space. Windows high contrast takes precedence over the app colors. Engine settings apply to subsequent calculations and refresh the plot. Recorded output keeps its original formatting.

## Reading and reusing the tape

The tape sits beside the keypad when the window is wide enough. **F4** opens a full-width tape. The newest result is first. Scroll with the wheel, drag the scrollbar or move through entries with the arrow, page, **Home** and **End** keys.

| With the tape focused | Action |
| --- | --- |
| **Enter** or double-click | Open the selected reply in a scrollable text view |
| **Ctrl+Enter** | Return the selected input to the editor |
| **Ctrl+C** | Copy the full selected reply |
| **Delete** | Remove this entry from the visible tape |
| Right-click or use the tape menu | Copy the input, plot it or clear the visible tape |

Click the result below the calculator input to open the latest reply. Multiline informational replies open automatically when the submitted input still has focus and the reply fits the tape’s usual memory limit. The full view has **Newer** and **Older** buttons. Select text and use **Ctrl+C** to copy part of a reply or choose **Copy result** for all of it. When shown, an error byte position counts from 1 in the UTF-8 input.

The visible tape holds up to 128 entries and about 4 MiB of text. A larger single reply can occupy the whole tape. New replies preserve your place and text selection in an open reply as long as that entry stays on the tape. Removing a row or clearing this display leaves the engine's history, variables and `ans` intact. The engine has its own `:history` command. The visible tape and editor drafts live only for this window.

## Plotting

Press **F3**. The initial curve is `sin(x)`. Type the right-hand side of a real function of `x`, such as `x^2 - 4`, and press **Enter** or choose **Draw**. The plot header identifies the expression currently drawn as you edit the next one. From the calculator input, **Ctrl+Enter** sends the current line directly to Plot.

| Action | Mouse | With the canvas focused |
| --- | --- | --- |
| Pan | Drag | Arrow keys |
| Zoom | Roll the wheel at the point of interest or double-click to zoom in | **+** or **−** about the center |
| Trace a sample | Move over the curve's horizontal range | **Shift+Left** or **Shift+Right** |
| Copy the nearest sample if finite | Right-click and choose **Copy sampled point** | **Ctrl+C** |
| Fit vertical range | **Fit Y** | **F** |
| Restore equal axis scales and the initial interval | **Reset** | **Home** |

Click the canvas or press **Down** from the plot editor to focus the canvas. **Enter** on the canvas returns to editing. A copied point contains two numbers separated by a tab, with up to 17 significant digits to preserve the sampled values. The canvas menu can also copy the plotted formula or load it in Calculator.

Studio draws one sampled curve at a time. It refines steep or curved regions, breaks lines at nonfinite samples and skips some isolated jumps. Narrow features can be missed and discontinuities can still appear connected. Vertical movement and small horizontal pans can reuse existing samples. Reading help or history also keeps the sampled curve. Workspace changes, including undo and redo, invalidate it. While a new range is being sampled, you may still see the old curve. The probe resumes when the new samples arrive.

**Fit Y** uses finite samples in the visible horizontal interval. If a redraw is pending, Studio waits for those samples. A value near a pole can dominate the scale. Zoom into a smaller interval to inspect it. The viewport limits extreme zoom and large offsets to keep neighboring sample coordinates distinguishable.

## Window shortcuts

| Shortcut | Action |
| --- | --- |
| **F2**, **F3**, **F4** | Calculator, Plot, Tape |
| **Ctrl+Tab**, **Ctrl+Shift+Tab** | Cycle forward or backward through the three views |
| **Ctrl+L** | Focus the main expression and select it |
| **Ctrl+Up**, **Ctrl+Down** | Move from the expression to a visible tape with entries |
| **Ctrl+Backspace** | Delete the selection or preceding word in an input field |
| **Ctrl+Shift+C** | Copy the newest reply, or the open reply in the full view |
| **Tab**, **Shift+Tab** | Move between controls. On the keypad, use arrows and activate a key with **Enter** or **Space** |
| **Esc** | Leave the library or full reply, return focus to the input, or clear an already focused input |

Calculations and sampling run on one background thread. You can keep editing or switch views while a calculation runs. Studio accepts one calculation at a time and gives it priority over queued redraws. A running engine call must finish before the next call can start. On close, the window disappears while any active call finishes and the session is released.
