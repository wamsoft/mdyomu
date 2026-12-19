---
title: mdyomu
---

# Welcome to mdyomu

**mdyomu** is a Markdown viewer that typesets documents with jtypeset, a Japanese typesetting library
(vertical and horizontal text, JLReq line breaking, ruby, footnotes).
Click "Open" in the top bar or press **Ctrl+O** to choose a Markdown file, or drop a file onto the window.

## Controls

| Action | Keys / mouse |
|---|---|
| Scroll | Wheel, ↑↓, PageUp / PageDown, Home / End |
| Zoom | Ctrl+wheel (⌘ on Mac), + / −, 0 or click the percentage for 100% |
| Reflow (relayout to the window width) | M, or "Reflow" in the top bar |
| Contents / files | Tabs in the left pane. Click an item to jump or open. Ctrl+B shows or hides the pane |
| Open a folder | "Open folder", Ctrl+Shift+O, or drop a folder onto the window |
| Follow a link | Click (links inside the document jump; Backspace goes back, Alt+→ forward. Only http / https / mailto links open in the browser) |
| Select / copy | Drag, Ctrl+C, Ctrl+A selects all |
| Find | "Find" in the top bar, or Ctrl+F (Enter / F3 for next, Shift+Enter for previous, "List" shows all matches, Esc to close) |
| Reload | F5 / Ctrl+R (the file is reloaded automatically when it changes) |
| Page view | "Pages" in the top bar (pages of the paper size; vertical pages line up right to left; columns work here). "Scroll" goes back. "Spread" shows facing pages for portrait paper |
| Export PDF | "PDF" at the left of the top bar (choose paper, columns and so on in the side panel while looking at the pages, then "Save PDF…") |
| Help | "Help" in the top bar, F1 (the manual; press again or Esc to go back) |
| Settings | "Settings" in the top bar, or Ctrl+, (view, writing direction, paper size, language, theme, text size, line spacing, font) |

## Typesetting sample

Japanese text is laid out with proper line-breaking rules (kinsoku), punctuation spacing and justification:

吾輩は猫である。名前はまだ無い。どこで生れたかとんと見当がつかぬ。何でも薄暗いじめじめした所でニャーニャー
泣いていた事だけは記憶している。吾輩はここで始めて人間というものを見た[^1]。

Ruby (furigana) uses the Aozora Bunko notation: ｜組版《くみはん》、漢字《かんじ》.

[^1]: The opening of *I Am a Cat* by Natsume Sōseki.
