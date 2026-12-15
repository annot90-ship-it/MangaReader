# MangaReader

Offline Windows desktop prototype for reading comic text from the visible screen.

## Current prototype

- Captures the desktop image with the Windows GDI API.
- Runs OCR through Windows.Media.Ocr using the OCR languages installed in the current Windows user profile.
- Speaks newly detected text with the Windows SAPI voice installed on the computer.
- Starts OCR after manual mouse-wheel scrolling; it does not scroll the page itself.
- F6 pauses and stops speech, F7 resumes, Esc exits.
- Remembers lines already spoken during the current run to reduce repeated reading.

## Requirements

- Windows 10 version 1809 or newer is recommended.
- Visual Studio 2022 with the Desktop development with C++ workload and Windows 10/11 SDK.
- Windows OCR language support installed for the language used by the comic. The OCR engine is provided by Windows; this project does not download language packs.
- A Windows SAPI voice must be installed. Speech quality and available voices depend on the local Windows installation.

## Build

\`\`\`powershell
cmake -S . -B build -A x64
cmake --build build --config Release
\`\`\`

## Current limitations

This is an initial integrated technical prototype, not yet a finished accessible reader:
- OCR reads detected lines in the order returned by Windows OCR. Manga panel order, vertical Japanese text, speech-bubble grouping, speaker identity, and gender/age voice assignment are not implemented.
- Text de-duplication is exact-line based and lasts for one application run; identical lines appearing in different panels may be skipped.
- OCR is triggered by mouse-wheel events. Touchpad gestures that do not generate wheel messages may not trigger it.
- Full-screen capture includes everything visible on the desktop. Use the browser in the foreground and avoid showing private content.
- The app currently uses the default SAPI voice. It does not yet provide a settings window or voice selector.

These limitations must be addressed and tested before describing the application as ready for blind children.
