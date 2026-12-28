<div align="center">

<img src="assets/encre.png" alt="Encre icon" width="128" />

# Encre

**Fill in a PDF, fast and clean.**

A small native Windows app for completing a contract, form or report in PDF. Write anywhere, tick boxes, sign and initial, then save. Everything happens offline.

![Version](https://img.shields.io/badge/version-1.2.1-648cff)
![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D4)
![C++](https://img.shields.io/badge/C%2B%2B-20-00599C)
![License](https://img.shields.io/badge/license-MIT-38a169)

<br />

[![Download Encre for Windows](https://img.shields.io/badge/Download-Encre%201.2.1%20for%20Windows-2D68DC?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/Masafir/Encre/releases/download/v1.2.1/Encre-1.2.1-Setup.exe)

<sub>Installer, 2.4 MB · [Portable version (zip)](https://github.com/Masafir/Encre/releases/download/v1.2.1/Encre-1.2.1-x64.zip) · [All versions](https://github.com/Masafir/Encre/releases)</sub>

<sub>The interface is in French for now.</sub>

</div>

---

## Why Encre?

Classic PDF editors can draw and annotate. Filling in a document is still tedious: you place every text box by hand, start over for each checkbox and keep scrolling back up to copy or delete. Online services do better, but then your contract ends up on a server.

Encre is made for **completing** a document:

- **Text goes where you double-click**, in WYSIWYG: font, size, bold, italic, underline, color, alignment, line spacing and background.
- **Boxes are ticked with a double-click.** Encre detects the box under the mouse and fits the cross to it. Double-click again to remove it.
- **A click selects, a double-click places or edits.** Clicking an object selects it so you can move or resize it, whatever the tool. Double-clicking places a new object, or opens a text for editing. Dragging with a tool creates an object at the size you want.
- **Text sits on the lines.** Double-click above a dotted line and the text aligns to it. Double-click inside a frame and it is centered, with its size adjusted to fit.
- **PDF forms are recognized.** The “Préparer les champs” (prepare fields) button creates one text box per field. You then fill them in with `Tab`, like on a website. “Comb” fields (postal code, IBAN…) are spaced automatically.
- **Everything you add is listed in a column.** Click an item to jump to it; each row has its own duplicate and delete buttons, so there is no more scrolling through the whole document.
- **Signatures and initials** can be drawn, typed in a handwriting font or imported from an image. For an image, the white background is removed automatically. Encre remembers them. Initials can be copied to every page in one click.

The original file is **never modified**. Encre saves a copy and adds your items through an incremental update: the original text stays text, sharp and selectable. Added text is vectorized, so it looks the same on any computer, and it stays selectable and searchable thanks to an invisible layer. If you reopen in Encre a PDF it has filled in, **everything you added can be edited again**.

C++20, Win32, Direct2D and DirectWrite. Pages are rendered by the PDF engine built into Windows. Encre needs no .NET, Electron or browser runtime, and does not connect to any online service, except GitHub once a day to look for a new version (you can turn this off).

## Install

Download **`Encre-1.2.1-Setup.exe`** from the [Releases](https://github.com/Masafir/Encre/releases) page and run it. It installs into your Windows account, without administrator rights. It adds Encre to the Start menu and offers **“Remplir avec Encre”** (fill in with Encre) when you right-click a PDF, as well as in “Open with”. Your default PDF reader is not changed. Uninstall Encre from Settings > Apps.

Prefer a portable version? Get `Encre-1.2.1-x64.zip`, unzip it and run `Encre.exe`.

**Updates:** once a day, Encre asks GitHub for the number of the latest version. If there is a new one, a **“Mise à jour”** (update) button appears at the top of the window: one click downloads it, checks its SHA-256 and installs it. Nothing about you or your files is sent, and nothing is downloaded without a click. To turn the daily check off, untick **“Vérifier les mises à jour une fois par jour”** in the ⋯ menu.

## Tools

| Key | Tool |
| :--- | :--- |
| `V` | Select: move, resize, lasso |
| `T` | Text (with the Select tool, double-clicking an empty area also writes) |
| `D` | Today's date |
| `X` `C` `O` `Q` | Cross, check mark, filled circle, filled square (plus square, circle and dash in the properties bar) |
| `S` | Signature |
| `P` | Initials |
| `F` | Freehand drawing |
| `H` | Highlight |
| `B` | Cover up, like correction fluid |
| `R` `E` `L` | Box, circle, line (to cross out what does not apply) |
| `I` | Image or stamp (also by drag and drop or `Ctrl+V`) |

## Shortcuts

| Shortcut | Action |
| :--- | :--- |
| Click / double-click | Select (move, resize) / place an object or edit a text |
| `Tab` / `Shift+Tab` | Next / previous text field |
| `Enter` | Edit the selected text (`Esc` to finish) |
| `Ctrl+D` | Duplicate |
| `Alt` + drag | Duplicate while moving |
| `Ctrl+C` / `Ctrl+V` | Copy, paste (also from one page to another) |
| `Delete` | Delete |
| Arrow keys | Move by 1 pt (`Shift`: 10 pt) |
| `+` / `-` | Enlarge or shrink the selection |
| `Ctrl+Z` / `Ctrl+Y` | Undo, redo |
| `Ctrl+S` / `Ctrl+Shift+S` | Save, save as |
| `Ctrl` + wheel, `Ctrl+0` | Zoom, fit to width |
| `Space` + drag | Pan the page |
| `Alt` (while placing) | Ignore snapping |
| `F1` | Help |
| `F4` | Show or hide the item list |

## Build

Requirements: Visual Studio Build Tools 2022 or later with the C++ Desktop component, CMake and the Windows SDK.

```powershell
.\build.ps1
```

The executable is written to `dist\Encre.exe`, with the MSVC runtime linked statically (`/MT`). To produce the installer and the portable archive in `dist\`, run `.\packaging\build-release.ps1`, which needs [Inno Setup 6](https://jrsoftware.org/isinfo.php). Regenerate the icon with `python tools\make_icon.py` (requires Pillow). Settings and saved signatures are stored in `%APPDATA%\Encre\`.

Two console test tools are built with `cmake --build build --config Release`:

- `pdf_probe <folder>` analyzes the structure of every PDF in a folder;
- `export_test <in.pdf> <out.pdf> <out.png>` adds items, exports, reads the result back and renders page 1.

| To change | File |
| :--- | :--- |
| PDF reading (objects, xref tables, object streams, repair) | `src/core/pdf.cpp` |
| Writing: incremental update, image mode, form fields | `src/core/export.cpp` |
| Text layout, glyph outlines | `src/core/text.cpp` |
| Items, mark shapes, undo/redo, serialization | `src/core/model.cpp` |
| Page rendering (Windows.Data.Pdf, dedicated thread) | `src/core/pdfview.cpp` |
| Pages, items, box and line detection | `src/ui/canvas.cpp` |
| Bars, panel, menus, help | `src/ui/chrome.cpp` |
| Smart placement, clipboard, styles, files | `src/ui/actions.cpp` |
| Signature and initials | `src/ui/signature.cpp` |
| Messages, mouse, keyboard | `src/ui/window.cpp` |

## Current limitations

- **Encrypted PDFs** (protected by an owner password): Encre cannot modify their content, so it saves them as images (about 200 dpi). The result is faithful, but the original text is no longer selectable.
- **Form fields**: Encre writes over the fields without filling in their internal value. The printed document is correct, but software that reads field values will find them empty.
- **No certified electronic signature**: the signature is an image or a drawing, like a scanned handwritten signature.
- **IME input** (Chinese, Japanese…) is not supported in text boxes.
- The executable is **not signed**: Windows SmartScreen may show a warning.

## License

MIT.
