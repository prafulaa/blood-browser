# Blood Browser — Pure-Blood Web Engine Master Prompt

Use this prompt with `/goal` (for long-running autonomous execution) in `c:\Users\waiba\Downloads\blood-browser`:

```text
Work inside c:\Users\waiba\Downloads\blood-browser (Blood v0.0.30, GitHub: prafulaa/blood-browser).

Goal: Incrementally replace WebView2 with a 100% pure-Blood web rendering engine while keeping the app compiling, tested, lint-clean, and visually verified at every milestone.

Rules:
- Follow Blood v0.0.30 rules (`blood check`, `blood test`, `blood lint`, `blood build --release -o blood-browser.exe`).
- Zero lint findings and 100% passing unit tests before every commit.
- Never claim a milestone is done without verifying live output (and taking a screenshot with `PrintWindow` for UI changes).
- Commit and push cleanly to `origin/main` after each verified milestone.

Milestones (complete in order):
1. HTML5 Tokenizer & Full DOM Tree (`html_engine.blood`):
   - Proper spec-compliant state machine tokenizer (self-closing tags, boolean attrs, malformed nesting, comments, CDATA, numeric `&#NNN;` and `&#xHHH;` entities).
   - Real DOM node arena (`Vec<DomNode>` with `parent`, `children`, `tag`, `attrs`, `text`) instead of flat blocks.
2. CSS Cascade & Selector Engine (`css_engine.blood`):
   - Parse `<style>` blocks, external `<link rel="stylesheet">`, and inline `style=""`.
   - Support tag, `.class`, `#id`, descendant, child (`>`), and comma-separated selectors with proper specificity.
   - Support box model properties (`display`, `width`, `height`, `margin`, `padding`, `border`, `color`, `background-color`, `font-size`, `font-weight`, `text-align`, `flex-direction`, `gap`).
3. Box Model, Flex & Inline Layout Engine (`layout.blood`):
   - Block, inline, and flexbox layout passes producing exact pixel `LayoutBox` trees from the styled DOM + viewport width.
   - Word-wrapping, text measurement hook, scrollable overflow, and link hit-testing from the exact rendered box tree.
4. Native Painter & Image Pipeline (`native/win_browser.c` + Blood):
   - Render `LayoutBox` primitives (background rects, borders, radii, text styles/colors, underlines, images) from Blood directly to the double-buffered window.
   - Fetch and decode PNG/JPEG images over HTTPS (`WinHTTP` + `WIC` or pure Blood decoder) and cache them in memory.
5. JavaScript Engine Upgrade (`js_engine.blood`):
   - Proper lexer + recursive-descent AST parser + bytecode/tree-walking interpreter supporting `let`/`const`/`var`, functions, closures, objects, arrays, `if`/`else`, `for`/`while`, arithmetic/logic, `document.getElementById`/`querySelector`, `textContent`/`innerHTML`, and `addEventListener('click', ...)`.
6. EasyList / Ad & Tracker Shield Hardening (`blocker.blood`):
   - Parse full EasyList/EasyPrivacy rule syntax (`||domain^`, `@@||allow^`, `##.cosmetic-selector`, `$script`/`$image`/`$third-party` options) in pure Blood.
   - Apply cosmetic rules directly during DOM/CSS cascade so blocked elements never even enter layout.
7. QA & Release:
   - Run real-page test fixtures (`example.com`, `blood-lang.org`, Hacker News, Wikipedia articles) through the full pipeline in `blood test`.
   - Capture and inspect live screenshots with `PrintWindow`, rebuild `blood-browser.exe` and `BloodBrowser-Setup.exe`, push to `origin/main`, and update the GitHub Release + `SHA256SUMS.txt`.
```
