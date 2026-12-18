# How seven DAWs host plugins

Type: research (survey for the VST3 grilling)
Date: 2026-12-14

Facts only, from vendor manuals and support pages. Each line names its source key; the
URLs are at the end. Read: Ableton Live 12, Logic Pro 13, Cubase Pro 16 (one page 15),
Bitwig (latest), REAPER 7.86, FL Studio (online manual), Fender Studio Pro (Studio One's
new name). "Unsourced" marks what no vendor page settled.

## A. How a project names a plugin

- VST3: `moduleinfo.json` gives each class's id, name, vendor, version and category
  without loading the module, and its Compatibility list names old class ids a new class
  replaces [VS2]. A VST3 that replaces a VST2 derives its id from the VST2 one and keeps
  its param ids, so old automation plays [VS1].
- Ableton: plugin state is an opaque block in the Set; Ableton warns against saving a
  Set with missing plugin settings [AB4]. One format per plugin per Set [AB5].
- Bitwig: the project's Plug-ins tab marks a plugin yellow when the installed version is
  older than the saved one, red when missing [BW4]; a CLAP hides the matching VST [BW3].
- REAPER: on open it warns about missing items; the FX "will still be listed in the
  track FX chain" [RP §6.20].
- FL Studio: a fast scan knows plugins by file name, so a renamed file breaks old
  projects; a verify scan stores unique ids [FL3].
- Cubase, Logic, Studio Pro: missing-plugin behaviour unsourced.

## B. Finding plugins

- Ableton: custom VST folder and Rescan; a plugin that crashes the scan twice is made
  unavailable [AB1]; a scan database since 12.1 [AB6].
- Logic: Plug-in Manager with crash counts; Hide (still scanned) versus Ignore (not
  scanned) [LG1].
- Cubase: a Blocklist of plugins that may crash it, with Reactivate [CU2].
- Studio Pro: a plugin that keeps failing goes on a blocklist [SP1].
- REAPER and FL Studio: rescans that retry failed plugins [RP] [FL2].
- Whether any scans out of process: unsourced for all seven.

## C. Plugin windows

- All seven open a plugin's own interface in a floating window [AB1] [LG3] [CU1] [RP
  §22.10] [FL1] [BW2]. Ableton can show only the selected track's windows [AB1].
- Logic ("Controls" view) and Cubase ("Generic Editor") offer a generic slider view
  [LG3] [CU13].
- Whether window state is saved per project: unsourced, except REAPER's screen sets.

## D. Params and automation

- Bitwig, Logic, Cubase and REAPER list every param [BW2] [LG6] [CU4] [RP §18.28].
- Ableton auto-fills its panel only up to 64 params; beyond that the user picks them in
  Configure mode by touching them in the plugin's window [AB1].
- Last touched: Logic selects the lane of the last-clicked control [LG6]; Cubase lists
  recently clicked params first [CU4]; Bitwig's joker knob [BW2]; REAPER's last touched
  [RP §18.2]; FL's last tweaked [FL1].
- Hardware learn: Cubase QC Learn [CU14], Bitwig [BW6], REAPER [RP §16.19].

## E. Latency

- All seven compensate plugin delay automatically by default [AB2] [LG5] [CU6] [RP §6.15]
  [FL4] [SP3]. FL updates as a plugin's delay changes [FL4].
- Low-latency monitoring modes drop or bypass compensation for monitored or recording
  tracks [AB2] [LG5] [CU7].
- VST3: a latency change "could lead to audio playback interruption" while the host
  recomputes [VS3].

## F. Instruments and effects

- An instrument slot plus an insert chain per track [LG8] [CU16] [AB1].
- Extra instrument outputs go to aux strips or other tracks [LG7] [BW2] [RP §17.18].
- Side-chains come from other tracks' routing [LG3] [AB1] [CU17] [FL1].

## G. Crashes and sandboxing

- Bitwig: five hosting modes; the default runs all plugins together in one process
  apart from the engine; a crashed plugin shows a notice with Reload [BW1] [BW7].
- REAPER: separate or dedicated process per plugin, on request [RP §16.18].
- FL Studio: "Make bridged" per plugin [FL1].
- Logic on Apple silicon: AU trouble does not quit the app [LG2] [AP1].
- Ableton, Cubase, Studio Pro: blocklists and recovery only [AB7] [CU2] [SP2].

## H. State and presets

- Every DAW read stores each instance's state in the project [AB4] [LG4].
- Default presets per plugin [LG4] [CU11] [RP §16.8]; VST preset files [CU10] [FL1].

## I. Bounce

- VST3 process modes: realtime, prefetch, offline; offline may use higher quality [VS4].
- All render offline by default with a realtime option [AB3] [LG9] [CU8] [BW5] [RP §21.3]
  [SP5].

## J. Undo of edits made in a plugin's window (second pass)

- Logic: the plug-in window has its own undo and redo; a setting adds plug-in undo steps
  to the project's undo history [LP-UNDO].
- Bitwig 5.2 and later: plugin changes go into Bitwig's undo; a plugin's own undo stays
  apart [BW-52].
- FL Studio: "Undo knob tweaks" records automatable controls, off by default; the wrapper
  decides whether Ctrl+Z goes to FL or to the plugin [FL-GEN] [FL-WRAP].
- Cubase: a separate mixer history covers plug-in changes in the inserts, not saved with
  the project; knob moves inside a plugin not stated [CB-MIXUNDO].
- Ableton: the manual is silent; forum users say only Configure-mode params undo
  [ABL-FORUM]. REAPER, Studio Pro: unsourced.
- Grouping a knob drag into one step: unsourced for all.

## K. Tails on export (second pass)

- No tail option, the range is extended by hand: Ableton (or "Render as Loop" wraps the
  tail to the start) [ABL-EXP], Bitwig [BW-EXP], Cubase's Export Audio Mixdown [CB-EXP].
- Logic: "Include Audio Tail" extends the file until releases and effect tails end
  [LP-BNC]. FL Studio: "Leave remainder", the default, extends the render to catch the
  decay [FL-EXP]. Studio Pro: "Auto Tail" sets the most seconds after the last event
  [FSP-MIX]. Cubase's Render Selection: a tail in bars or seconds [CB-RENDER].
- REAPER: unsourced.

## L. MIDI-effect plugins (second pass)

- Bitwig forwards notes a plugin sends down the device chain [BW-43]; FL Studio routes a
  plugin's MIDI out to another plugin in Patcher [FL-PATCH].
- Logic's MIDI FX slots take Audio Units only (Logic hosts no VST) [LP-SPEC]; Cubase's MIDI
  inserts hold its own MIDI effects [CB-MIDIFX], though a VST3's event output can feed
  another track (forum) [CB-EVOUT]; Studio Pro's Note FX are built-ins [FSP-NFX].
- Ableton, REAPER: unsourced.

## M. Scanning (second pass)

- All scan new or changed plugins at start-up and offer a full rescan: Ableton [ABL-PLUG],
  Logic [LP-PIM] [LP-RESCAN], Cubase [CB-SENT] [CB-PIM], REAPER [RPR-UG], Studio Pro
  [FSP-CONT]; FL Studio scans on demand into a plugin database [FL-FILES].
- A plugin that crashes the scan: Ableton makes it unavailable after a second crash
  [ABL-PLUG]; Cubase's Plug-in Sentinel survives the crash and blocklists it [CB-SENT];
  Studio Pro blocklists plugins that keep failing [FSP-CONT].
- Scanning in a separate process: stated only by Cubase's "does not crash Cubase"
  [CB-SENT]; unsourced for the rest.

## N. Device views (third pass, 2026-12-18)

- Ableton's Device View sits at the bottom of Live's window and draws a track's devices
  left to right; a drag reorders them and an activator switches one off [AB2]. Its mixing
  page describes no list of devices on the mixer's strips [ABL-MIX].
- Bitwig's Device Panel draws a track's chain left to right, each device with an enable
  button and its params [BW-DEV]. Its Mix View has a Devices Section listing each track's
  top-level devices: a double-click shows the device in the Device Panel, a drag moves
  it, and a plus button adds one [BW-MIX].
- How each reaches the main output's chain: unsourced. The other five were not read for
  this pass.

## Sources

- AB1 https://www.ableton.com/en/live-manual/12/using-plug-ins/
- AB2 https://www.ableton.com/en/live-manual/12/working-with-instruments-and-effects/
- AB3 https://www.ableton.com/en/live-manual/12/managing-files-and-sets/
- AB4 https://help.ableton.com/hc/en-us/articles/115001443850
- AB5 https://help.ableton.com/hc/en-us/articles/5232428442002
- AB6 https://help.ableton.com/hc/en-us/articles/16261934134940
- AB7 https://help.ableton.com/hc/en-us/articles/115001878844
- LG1–LG9: `https://support.apple.com/en-us/guide/logicpro/<id>/mac` with ids LG1
  lgcp9e26ef17, LG2 lgcp22a0dab0, LG3 lgcpbc21a1fd, LG4 lgcp4dcb0092, LG5 lgcpe11997ba,
  LG6 lgcpb1a3f099, LG7 lgcp8e887f45, LG8 lgcef1c11e8f, LG9 lgcp785a41c3
- AP1 https://developer.apple.com/documentation/audiotoolbox/debugging-out-of-process-audio-units-on-apple-silicon
- CU: `https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/` then
  CU1 settings_dialog/settings_dialog_plug_ins_advanced_tab_r.html,
  CU2 settings_dialog/settings_dialog_plug_ins_blocklist_tab_r.html,
  CU4 automation/automation_assigning_a_parameter_to_an_automation_track_t.html,
  CU6 audio_effects/audio_effects_plugin_delay_compensation_c.html,
  CU8 export_audio_mixdown/export_audio_mixdown_options_r.html,
  CU10 track_handling/track_handling_vst_presets_c.html,
  CU11 audio_effects/audio_effects_effect_presets_saving_default_t.html,
  CU13 audio_effects/audio_effects_control_panel_context_menu_r.html,
  CU14 track_quick_controls/track_quick_controls_learn_function_parameters_assigning_t.html,
  CU16 tracks_and_channels/tracks_and_channels_instrument_tracks_c.html,
  CU17 audio_effects/audio_effects_side_chain_inputs_c.html
- CU7 https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/vst_instruments/vst_instruments_constrain_delay_compensation_c.html
- BW: `https://www.bitwig.com/userguide/latest/` then BW1 vst_plug-in_handling_and_options,
  BW2 vst_plug-ins, BW3 the_dashboard, BW4 the_project_panel, BW5 exporting_audio,
  BW6 manual_controller_assignment
- BW7 https://www.bitwig.com/19/plugin-hosting-video.html
- RP https://dlx.reaper.fm/userguide/html/ (User Guide 7.86; sections as given)
- FL: `https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/` then
  FL1 plugins/wrapper.htm, FL2 envsettings_files.htm, FL3 basics_externalplugins.htm,
  FL4 mixer_trackprops.htm
- SP: `https://fenderstudiopromanual.fender.com/en/Content/` then
  SP1 Setup_Topics/Managing_Your_Content.htm, SP2 Setup_Topics/Recovery_options.htm,
  SP3 Mixing_Topics/Automatic_Plug-In_Delay.htm, SP5 Mixing_Topics/Mixing_Down.htm
- VS1 https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Compatibility+with+VST+2.x+or+VST+1.html
- VS2 https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/VST+Module+Architecture/ModuleInfo-JSON.html
- VS3 https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Processing.html
- VS4 https://github.com/steinbergmedia/vst3_pluginterfaces/blob/master/vst/ivstaudioprocessor.h
- Second pass (sections J–M):
  ABL-PLUG https://www.ableton.com/en/live-manual/12/using-plug-ins/ ;
  ABL-EXP https://www.ableton.com/en/live-manual/12/managing-files-and-sets/ ;
  ABL-FORUM https://forum.ableton.com/viewtopic.php?p=1809906 ;
  LP-UNDO https://support.apple.com/en-gb/101876 ;
  LP-BNC https://help.apple.com/logicpro/mac/10.4/en.lproj/lgcp785a41c3.html ;
  LP-SPEC https://support.apple.com/en-us/111899 ;
  LP-PIM https://help.apple.com/logicpro/mac/10.4/en.lproj/lgcp9e26ef17.html ;
  LP-RESCAN https://support.apple.com/en-gb/122179 ;
  CB-MIXUNDO https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/mixconsole/mixconsole_undo_redo_parameter_c.html ;
  CB-EXP https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/export_audio_mixdown/export_audio_mixdown_options_r.html ;
  CB-RENDER https://www.steinberg.help/r/cubase-pro/14.0/en/cubase_nuendo/topics/rendering_to_audio/rendering_to_audio_render_selection_r.html ;
  CB-MIDIFX https://www.steinberg.help/r/cubase-pro/cubaseplugref/15.0/en/plug_ref/topics/midi_effects_r.html ;
  CB-EVOUT https://forums.steinberg.net/t/cubase-12-no-midi-out-option-for-vst3-instrument-captain-plugins-epic/882246 ;
  CB-SENT https://www.steinberg.help/r/plug-in-sentinel-for-cubase-9 ;
  CB-PIM https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/installing_and_managing_plugins/installing_and_managing_plugins_vst_plug_in_manager_toolbar_r.html ;
  BW-52 https://downloads.bitwig.com/5.2/Release-Notes-5.2.html ;
  BW-EXP https://www.bitwig.com/userguide/latest/exporting_audio ;
  BW-43 https://downloads.bitwig.com/4.3.4/Release-Notes-4.3.4.html ;
  RPR-UG https://dlx.reaper.fm/userguide/html/ ;
  FL-GEN https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/envsettings_general.htm ;
  FL-WRAP https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/wrapper.htm ;
  FL-EXP https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/fformats_save_export.htm ;
  FL-PATCH https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Patcher.htm ;
  FL-FILES https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/envsettings_files.htm ;
  FSP-MIX https://fenderstudiopromanual.fender.com/en/Content/Mixing_Topics/Mixing_Down.htm ;
  FSP-NFX https://fenderstudiopromanual.fender.com/en/Content/Built-In_Instruments_Topics/Note_FX.htm ;
  FSP-CONT https://fenderstudiopromanual.fender.com/en/Content/Setup_Topics/Managing_Your_Content.htm .
  Refused automated reading: help.ableton.com, support.presonus.com, forum.cockos.com,
  wiki.cockos.com; the REAPER guide PDF was too large. So AB4 to AB7, all on
  help.ableton.com, were not checked a second time.
- Third pass (section N):
  ABL-MIX https://www.ableton.com/en/live-manual/12/mixing/ ;
  BW-DEV https://www.bitwig.com/userguide/latest/introduction_to_devices ;
  BW-MIX https://www.bitwig.com/userguide/latest/the_mix_view .
