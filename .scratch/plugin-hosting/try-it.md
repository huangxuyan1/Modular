# Try a VST3 instrument on a DAW track

Status: hand check for the provisional plugin tracks ([docs/daw.md](../../docs/daw.md#plugin-tracks)).
Nobody has tried a real plugin with them yet. Windows only; about ten minutes.

You need: a 64-bit VST3 instrument you have installed (not an effect), a MIDI file,
and any SoundFont 2 (`.sf2`) file, such as a General MIDI soundfont. A track can only
start on a soundfont today; the plugin then replaces it.

1. Build, in PowerShell, from the repository folder. Release plays more smoothly:

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build_windows.ps1 -Configuration Release -ExcludeDesktop
   ```

2. Find your plugins. Installed VST3 plugins are usually in the standard folder:

   ```powershell
   Get-ChildItem "$env:CommonProgramFiles\VST3"
   ```

3. Start the DAW:

   ```powershell
   build\windows\Release\daw_cli.exe
   ```

4. Type these at the `daw>` prompt, with your own file paths in the quotes. Use the
   whole path of your plugin's `.vst3` bundle or file:

   ```
   track add Lead "<any .sf2 file>"
   track plugin Lead "C:\Program Files\Common Files\VST3\<Plugin>.vst3"
   clip import Lead "<your MIDI file>"
   tracks
   play
   stop
   bounce "<a folder you can write to>\plugin-test.wav"
   quit
   quit
   ```

   `quit` asks once, because the project is unsaved; the second one quits. `save` is
   expected to refuse: plugin tracks cannot be saved yet.

5. Listen to the bounced WAV too.

## What to report back

- Which plugin (name, maker, version), and what `track plugin` printed.
- Did it load? If not, the exact `error:` line.
- Did `play` sound right: the right notes, in time, no clicks or dropouts? Did `stop`
  silence it?
- Does the bounced WAV sound the same as `play`?
- Did anything hang or crash, and at which command?
- If the plugin has a known latency, whether notes sound late (latency is not
  compensated yet).
