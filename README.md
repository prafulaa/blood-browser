# Blood Browser

A fast, zero-ad, zero-tracker native Windows desktop browser built with **[Blood](https://github.com/anomalyco/blood)** (`v0.0.30`).

## Features

- **100% Pure-Blood Core & Rendering Pipeline**
  - `blocker.blood`: Ad & tracker host/path blocker (including YouTube ad endpoints like `/api/stats/ads`, `/get_midroll_info`, `/ptracking`, `/youtubei/v1/log_event`), tracking query-parameter stripper (`utm_*`, `fbclid`, `gclid`, etc.), fragment preservation, and spoof-safe host extraction.
  - `html_engine.blood`: HTML/DOM/JSON parser that strips `<script>`/`<style>`/`<noscript>`/`<svg>`, decodes entities, filters inline hidden ad elements, and extracts structured content & clickable links.
  - `css_engine.blood`: Inline CSS & color parser (`color`, `background-color`, `font-weight`, `text-align`, `display: none` / `visibility: hidden`).
  - `layout.blood`: Deterministic vertical-flow layout box engine (`LayoutBox`).
  - `addons.blood`: Built-in extensions manager (*Ad & Tracker Shield Pro*, *NightOwl Dark Theme*, *HTTPS-Only Enforcer*, *Cookie & Consent Guard*, *JSON Lens Formatter*, *Speed Reader Mode*).
  - `storage.blood`: JSON persistence for bookmarks, history (deduplicated), downloads, settings, and custom ad-block rules with staged `.tmp` backup writes.
  - `vault.blood`: Built-in password & autofill hint vault (`about:vault`).
  - `tabs.blood`: Multi-tab controller, Private Mode, back/forward history, and built-in pages (`about:home`, `about:shield`, `about:extensions`, `about:bookmarks`, `about:history`, `about:downloads`, `about:vault`, `about:settings`).
- **Native Windows GUI (`native/win_browser.c`)**
  - Console-free (`-Wl,/SUBSYSTEM:WINDOWS`), DPI-aware, dark-mode DWM title bar, custom crimson shield/droplet icon (`native/app.ico`), vector toolbar icons, connected Chrome/Edge-style tab strip, pill omnibox, symmetrical 4×2 Quick Dial grid, and slide-over drawers.
  - **Keyboard Shortcuts:** `Ctrl+T` (New Tab), `Ctrl+Shift+N` (Private Tab), `Ctrl+W` (Close Tab), `Ctrl+Tab` / `Ctrl+Shift+Tab` (Switch Tabs), `Ctrl+L` / `Alt+D` / `F6` (Focus Omnibox), `Ctrl+A` (Select All), `Ctrl+R` / `F5` (Reload), `Alt+Left` / `Alt+Right` (Back/Forward), `Ctrl+D` (Bookmark), `Ctrl+H` (History), `Ctrl+J` (Downloads), `Ctrl+F` (Find).

## Install (Windows)

Run in PowerShell (zero-UAC, SHA-256 verified, adds Start Menu/Desktop shortcuts, `PATH`, and Apps & Features uninstaller):

```powershell
irm https://raw.githubusercontent.com/prafulaa/blood-browser/main/install.ps1 | iex
```

Or download `blood-browser.exe` directly from the [latest release](https://github.com/prafulaa/blood-browser/releases/latest).

## Build & Test

Requires **Blood `v0.0.30+`**, **LLVM/Clang 16+**, **MSVC Build Tools**, and **Windows SDK**.

```powershell
blood check
blood test
blood lint
blood build --release -o blood-browser.exe
```

## Credits & Attribution

- **[Blood Language (`anomalyco/blood`)](https://github.com/anomalyco/blood)** by Kit Langton & the Anomaly team — compiler, standard library, and language powering Blood Browser.
