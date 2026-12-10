# 31: The window shows Chinese text

**What to build:** `daw_gui` draws Chinese characters, and Japanese and Korean where
their fonts are installed, instead of `?` boxes. See the [spec](../spec.md). A finding
from the user on 2026-12-09: "It's not supporting Chinese characters. Is it UTF-8 only
right now? If the fix is cheap, we could do it." The user's MIDI files have Chinese
names, full-width brackets and all. The tests use made-up names of that shape and
made-up content, never a real file: their MIDI and soundfont bytes are built by the
tests' own builders.

The hub found the engine already right: a release `daw_cli --script` run took
`track add "钢琴" …`, a `clip import` of a file with a Chinese name, `clip rename 1 1 "右手"`, a save
and open of `中文.modular` and a bounce to `中文.wav`, and saved the names as UTF-8.
Paths go through `u8path` and `u8string`, and dropped files come in through
`DragQueryFileW`. The gap is the font: `loadFont` in `apps/daw_gui/main.cpp` loads
only `segoeui.ttf`, which has no CJK glyphs.

**Musician.** My Chinese track names, clip names and file names read as I typed them,
in the arrangement, the console and the title.

**Blocked by:** none.

**Status:** done

**Behaviour** (decided by the hub; the user may revise)

- [x] After Segoe UI, Microsoft YaHei (`msyh.ttc`) is merged into the same font, as a
      fallback for the glyphs Segoe UI lacks. Latin text still draws in Segoe UI,
      exactly as now.
- [x] Yu Gothic (for Japanese kana) and Malgun Gothic (`malgun.ttf`, for Hangul) are
      merged too, each only if its file exists.
- [x] A missing font is skipped without error, as Segoe UI is today. The repository
      still ships no font.
- [x] With no Segoe UI, the same fallbacks are merged onto Dear ImGui's built-in font.
- [x] The dynamic font atlas is on: the Direct3D 11 backend sets
      `ImGuiBackendFlags_RendererHasTextures` and nothing forces a static atlas build,
      so a fallback costs nothing until one of its glyphs is drawn, and no glyph
      ranges are given.
- [ ] Chinese typed through a Windows IME into the track name form and the console
      prompt arrives through the Win32 backend, and the IME's candidate window sits
      at the text field. The user confirms it by hand.
      *Remains: the by-hand check below. The code path was read, not changed (see
      "Decided here"); the window tests type characters as the backend adds them.*
- [x] Whether `daw_gui` has a web build that loads fonts is found out and reported.

**Proof**

- [x] Font loading is a function a test calls with a fonts folder. A test, skipped
      when the Windows fonts are missing, checks that the loaded font finds glyphs for
      `钢琴右手`, `ひらがな` and `한국어` without falling back, and that `A` comes from
      Segoe UI.
- [x] A window test on the null backend draws a track and a clip with Chinese names
      and does not crash.
- [x] Startup time and memory, before and after, in Release.
- [x] `docs/daw-gui.md` follows.

**By hand** (for the user)

1. Drag a MIDI file of your own with a Chinese name from Explorer onto a track: the
   clip shows the file's name in Chinese.
2. Double-click a track's header and type `钢琴` with the Microsoft Pinyin IME: the
   candidate window opens at the name field, and the header then reads `钢琴`. The same
   in the console's prompt, for example `track rename 1 "右手"`.
3. **File > Save As...** to `中文.modular`: the title reads `中文.modular - daw_gui`.

## Decided here (app policy)

- **The faces.** Dear ImGui sizes a merged face by its ascent and descent, so of each
  collection the window takes the face whose characters come out Segoe UI's size:
  Microsoft YaHei (face 0 of `msyh.ttc`, an em within a hundredth of Segoe UI's), not
  YaHei UI (a twentieth bigger); and Yu Gothic UI, whose ascent and descent are Segoe
  UI's, not Yu Gothic (a fifth bigger), from the first of its files found: Regular
  (face 1 of `YuGothM.ttc`), Semilight (face 1 of `YuGothR.ttc`), Light (face 1 of
  `YuGothL.ttc`) or Semibold (face 2 of `YuGothB.ttc`). Malgun Gothic has Segoe UI's
  ascent and descent too.
- **Kana.** Microsoft YaHei has kana as well, so in merge order alone Yu Gothic would
  draw none of them. Where Yu Gothic UI is found, YaHei leaves hiragana, katakana,
  katakana's phonetic extensions and half-width katakana to it; without it, YaHei draws
  them. Kanji in Japanese text are YaHei's, in their Chinese forms, as on a Chinese
  Windows.
- **Mapped, not read.** The three fallback files are 47 MB together (`msyh.ttc` 19.7,
  `YuGothM.ttc` 13.9, `malgun.ttf` 13.5). Dear ImGui's `AddFontFromFileTTF` reads a
  file whole into the process's memory, so each is mapped read-only instead and given
  to the atlas, which never frees it: the system reads in only the pages a glyph needs,
  shared with its file cache. The mappings live in `FontFiles`, which outlives the
  toolkit's context. A mapped file is opened sharing reading and renaming but not
  writing, so its bytes cannot change under the atlas; a font another program holds
  open for writing is left out, and a disk error while a page is read in would stop
  the program, where reading the file first would have failed cleanly. Neither
  happens to the system's fonts folder in use.
- **A collection's faces are counted** before a face is asked of it, so a file without
  that face is left out rather than tripping Dear ImGui's assertion. A damaged font
  file is not guarded against.
- **16-bit characters.** Dear ImGui stays built with 16-bit characters: a character past
  U+FFFF, such as an emoji or an ideograph of CJK Extension B, draws as the missing
  mark when a name already holds it, and typed into a field it becomes U+FFFD in the
  text itself, so a name typed with one is saved with U+FFFD. Widening them (`IMGUI_USE_WCHAR32`) changes how the toolkit is built, beyond
  this ticket, and the user's names lie inside the first 65,536 characters.
- **The input method.** Nothing changes. The window class is Unicode, so `WM_CHAR`
  arrives as UTF-16 and the Win32 backend adds it with `AddInputCharacterUTF16`; `WM_IME_CHAR` falls through to `DefWindowProcW`, which turns it
  into `WM_CHAR`; the backend sets the main viewport's `PlatformHandleRaw` to the
  window; and Dear ImGui's default `Platform_SetImeDataFn` (built with MSVC, linking
  `imm32`) calls `ImmSetCompositionWindow` and `ImmSetCandidateWindow` at the field's
  caret. `windowProcedure` gives each message to the backend first, as Dear ImGui's
  own Win32 example does. The user checks it by hand.
- **No web build.** The window, Dear ImGui and the fonts build only where
  `WIN32 AND NOT EMSCRIPTEN`; the web build compiles only the toolkit-free core, for
  its tests (`docs/web.md`). There is nothing to give fonts to.
- **The built-in font as the base.** Without Segoe UI the built-in font is added as
  before, at its own size, and the fallbacks are merged at that size.

## Delivery record

**Built.** Branch `claude/serene-heisenberg-8a8186`, from `origin/main` at `7391190`.

- *The font* (`apps/daw_gui/Fonts.h`, `Fonts.cpp`, in `modular_daw_gui_window`).
  `addWindowFont(atlas, folder, size)` finds each face in the folder, maps its file,
  adds Segoe UI (or the built-in font) and merges the fallbacks, and returns the
  `FontFiles` that keep the mappings. `systemFontFolder()` names the Windows fonts
  folder. The library now links `shell32` and `ole32`.
- *The program* (`main.cpp`). `loadFont` is gone; `run` keeps the `FontFiles` until
  after the context is destroyed. Nothing else changes: the IME, the dropped files'
  UTF-8 and the title were already right.
- *`daw_cli` and the session.* Nothing.
- *Docs.* `docs/daw-gui.md`: a new **Text** section, the layers table, and both test
  lists.

**Red and green.** The tests were written first against a stub `addWindowFont` that
added only the built-in font: the four font tests failed 108 assertions, and the
window test failed for every character it drew, none having a glyph of its own (at
first it passed, as it chose to skip its glyph check by the fonts loaded; it now
decides by the fonts folder). With the code, all pass, and so does every other test.

**Checks.** `scripts/build_windows.ps1` Debug and Release, all tests, 27 of 27 each,
after the review fixes; `check_docs.py`, `git diff --check`, `check_public_content.py`
and `check_line_length.py origin/main HEAD`. The font tests ran here with every font
installed, so none skipped; on a Windows without them they say so and pass. **Nobody
has typed through an input method into the window**: that waits for the user's check.

**Measured** (Release, 7 starts each, medians; the window resting after its first
frames, then closed; this machine, with the system's fonts cached):

| | to rest | working set | private bytes |
| --- | --- | --- | --- |
| before, no project | 134 ms | 44.9 MB | 57.3 MB |
| after, no project | 135 ms | 44.3 MB | 56.5 MB |
| before, a project of Chinese, Japanese and Korean names | 142 ms | 45.9 MB | 57.8 MB |
| after, the same project | 149 ms | 45.5 MB | 57.2 MB |

Memory is a little lower after: Segoe UI (0.9 MB) is now mapped rather than read into
the program's own memory. Drawing the names costs about 7 ms at start, the glyphs made
for them. Reading the three fallback files instead, as `AddFontFromFileTTF` does,
would have added their 47 MB to the private bytes (from Dear ImGui's source; not
measured).

**Seen.** A screenshot of the Release window opened on that project showed `钢琴`,
`한국어`, `右手` and `ひらが` (the clip's name cut at its edge) at Segoe UI's size and on
its baseline, where the build before showed `?` marks. The screenshot also caught the
desktop behind the window, so it is not kept.

## Review

**2026-12-09, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No breach of a documented standard: `Fonts.cpp` keeps ADR-0009's include
and name rules, and the code follows the repo's style. Fixed: the layers table now says
the drawing code's library uses Win32 to find and map the font files; two lines of the
docs past 90 columns; two comments that only restated a name; `FontFiles` held its
files and their names in two lists filled together, and now each mapped file keeps its
name; `find` and `add` are `findFace` and `addFace`, and `holds` takes a `place`, as
`Face` names it; `addFace`'s comment says a debug build's assertion stops a refused
face first. Recorded under "Decided here": a mapped file is not opened beside a writer,
and a disk error while a page is read in stops the program. Declined: the test helpers
that repeat the window tests' (`FontFolder` and `Folder`, `Context` and `Toolkit`, the
character loop, the two font sizes), since each test file keeps its own small helpers,
as `test_daw_cli.cpp`, `test_daw_gui_core.cpp` and `test_daw_gui_piano_roll.cpp` each
have a `Folder`, and `Context` holds one frame open for a whole test where `Toolkit`
draws frames; `names()`, used only by the tests, which is what they observe;
`Mapped` declared public in the header, so `Fonts.cpp`'s helpers may name it, its
definition staying in `Fonts.cpp`; the file name as a face's identity, which is the
toolkit's own `Name` field and what a glyph reports as its source. It checked the
mappings' lifetime against the context in `main.cpp` and both test fixtures, and the
Win32 handles.

*Spec.* No missing requirement. Fixed: a character past U+FFFF typed into a field
becomes U+FFFD in the text, which the docs and "Decided here" now say, and the record
no longer says the backend pairs surrogates; the layers table's Win32; the docs said
"no character ranges are given" beside YaHei's excluded kana, and now say no glyphs are
made ahead; Yu Gothic UI is now also taken from `YuGothL.ttc` and `YuGothB.ttc`, as
"whichever Yu Gothic file exists" asks. It found the kana exclusion, the mapping and
the face count serving the ticket's lines, not beyond them. It confirmed against Dear
ImGui 1.93.1's source that a font the atlas does not own is not copied, that a merged
face takes the font's size and leaves its ascent and descent alone, that the Direct3D
11 backend sets `ImGuiBackendFlags_RendererHasTextures` and nothing builds the atlas,
that there is no web build, and that the tests check what the proof lines ask. The
measurements and this record were still to come at the time of the review.
