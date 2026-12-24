# Using mdyomu

mdyomu is a viewer that typesets Markdown and plain text files with the Japanese typesetting library jtypeset.
Open this page with F1 or "Help" in the top bar; press it again or Esc to go back to the document you were reading.

## Opening

- Choose a file with "Open" in the top bar or Ctrl+O, or drop a file on the window. Markdown (.md etc.), text (.txt) and table (.csv / .tsv) files are read
- Open a folder (Ctrl+Shift+O, "Open folder" in the side panel, or drop a folder) to list its documents under "Files"
- Open an index (a JSON file that lists documents) to show them under "Files" in the order, groups and titles it gives (see the README for the format)
- A file that changes on disk is read again automatically. F5 / Ctrl+R also reload

## Viewing

- **Scroll view**: the document flows without pages. With "Reflow" (M) it is laid out again to the window width;
  without it, it is laid out at a fixed width and scaled as an image
- **Page view**: "Pages" in the top bar shows the pages of the paper size; multi-column documents read as they are.
  With portrait paper, "Spread" shows facing pages (whether page 1 stands alone is a setting)
- **Vertical text**: vertical documents line up right to left and scroll sideways, in both views
  (wheel down or ← reads on, → goes back). Spreads stack top to bottom
- Scroll bars sit on the right and bottom edges: drag the thumb or click the track. For vertical text the bar is at the bottom and starts on the right
- Zoom with Ctrl+wheel (also ⌘ on a Mac), + / −; 0 or clicking the zoom level returns to 100%

## Reading

- Click a heading under "Contents" in the side panel to jump to it; the current heading is highlighted. Ctrl+B or the leftmost button in the top bar shows and hides the panel
- Click a link to follow it. Backspace / Alt+← goes back, Alt+→ forward. Only http, https and mailto open in other apps
- Drag to select and Ctrl+C to copy (tables copy as tab-separated text). Ctrl+A selects all
- Find with Ctrl+F or "Find": Enter / F3 next, Shift+Enter previous, "List" lists the hits, "Aa" matches case

## Text files (.txt)

- Ruby (`｜base《ruby》`, `漢字《かんじ》`), emphasis dots (`《《text》》`) and Aozora Bunko notes are set.
  "Plain" shows the text as it is
- Vertical by default; "Horizontal" / "Vertical" in the top bar switches
- The encoding is detected and shown by the title. If it is wrong, choose it on the "Text" tab of the settings

## Tables (.csv / .tsv)

- The first row is the header. If it is data, press "Row 1: header" at the top right of the table to switch
- Type in the box above the table (Ctrl+F) to keep only the rows that contain the text. Esc shows all rows again
- Click a row to select it and Shift+click to extend. Ctrl+C copies tab-separated text for spreadsheets
- If the text is garbled, choose the encoding on the "Text" tab of the settings
- Tables cannot be exported to PDF

## Exporting PDF

"PDF" at the left of the top bar opens the PDF panel on the left and shows the document as pages.
Choose the body text (direction, font, size, line height) and the page (paper, columns, margins, running head, page numbers),
and the pages are laid out again at once. "Save PDF…" writes the file. These are the same as the Pages tab of the settings
and also apply to page view.

"Document" uses the document's front matter (or the default).

## Settings

Open them with "Settings" in the top bar or Ctrl+,.

| Tab | Contents |
|---|---|
| View | Theme, scroll or pages, body text for scroll view (direction, font, size, line height) |
| Pages | Body text for pages and PDF; paper, columns, margins, running head, page numbers; spreads |
| Text (.txt) | Markup, direction, Latin text, encoding, vertical setting (quotes, upright digits and capitals) |
| System | Language, follow the OS display scale, version, settings file, reset all settings |

Whoever distributed mdyomu may have set the defaults (`"defaults"` in `mdyomu.json`). Settings you change yourself always win.

## Keys

| Action | Keys |
|---|---|
| Scroll | Wheel, ↑↓, PageUp / PageDown (Space), Home / End. Vertical text: ←→ (← reads on) |
| Zoom | Ctrl+wheel, + / −, 0 |
| Reflow | M |
| Open, open folder | Ctrl+O, Ctrl+Shift+O |
| Side panel | Ctrl+B |
| Back, forward | Backspace / Alt+←, Alt+→ |
| Copy, select all | Ctrl+C, Ctrl+A |
| Find | Ctrl+F; Enter / F3 next, Shift+Enter previous, Esc closes |
| Reload | F5 / Ctrl+R |
| Settings | Ctrl+, |
| Help | F1 |
| Close the PDF panel or help | Esc |
| Quit | Ctrl+Q |
