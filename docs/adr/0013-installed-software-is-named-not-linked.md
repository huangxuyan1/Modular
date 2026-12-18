# Installed software is named, not linked

A project names a plugin it hosts by what the plugin is, never by where it is installed:
its format, its class id, and its bundle name, name, vendor and version. When the project
opens, the plugin is looked up by class id among the plugins installed on that machine,
and a newer plugin that lists the saved id among the ids it replaces is accepted. What
the user did with the plugin, its state, is authored data and is stored in the node
(ADR-0007).

```
song.modular   names "Synth" by Vendor, version 1.2, VST3 class id 5A1F…, holds its state
               holds no path to it
```

ADR-0007 links source material by a path relative to the project file and refuses to save
a link that has none. A plugin breaks that rule's assumptions. It is installed software,
not material the project brings along: it lives in a system folder, usually on another
drive than the project, where no relative path reaches it, and a project opened on
another machine finds the same plugin installed in that machine's folder.

## Considered Options

- **Link by a relative path, as ADR-0007 does.** Rejected: from a project on D: there is
  none to the VST3 folder on C:, so Save would refuse every such project.
- **Write an absolute path.** Rejected for ADR-0007's reason: the per-user VST3 folder
  carries the user's name, and the path breaks on another machine or when an update moves
  the bundle.
- **Copy the plugin into the project.** Rejected: the plugin is not the user's work, it is
  licensed per machine, and its binary is not portable.
- **Name it by class id and what it says about itself.** Chosen. VST3 gives each plugin
  class a 16-byte id that stays the same across versions, and a bundle's `moduleinfo.json`
  lists the old ids a newer class replaces. FL Studio's quick scan, which knows plugins by
  file name, breaks old projects when a file is renamed; its full scan stores unique ids.

**What a missing plugin does.** As ADR-0007 decided for a missing file: the project opens,
the other tracks play, the node plays silence and raises a node warning naming the plugin,
such as `cannot find Synth (Vendor 1.2)`, and Save writes its reference and state back byte
for byte. Installing the plugin repairs the project. *Amended 2026-12-18 by the
plugin-hosting spec:* a missing instrument plays silence, and a missing effect passes its
input through unchanged, since silence there would mute its track, or on the song's
chain the whole song. REAPER keeps missing effects listed in
their chain, and Bitwig marks plugins that are missing, or older than the saved version, in
its project panel.

## Consequences

- A project needs its plugins installed on the machine that opens it, as well as its
  linked files beside it. Save never refuses because a plugin is missing.
- The reference carries a format tag, and one node kind holds a plugin of any format, so a
  second format such as CLAP can sit beside VST3. A project asks for the format it was
  saved with, and the same plugin in another format never stands in for it silently: each
  format wraps the plugin's state in its own way, and the plugin's id differs in each.
- A plugin's state is opaque to Modular. It is authored data, stored but not derived, so the
  first-users milestone's half (b) reads "the DAW stores nothing outside the authored graph,
  and every view is derived from it".
- A load error names the plugin, never a path from the SDK.
- Not designed here: how installed plugins are found and listed, folders other than the
  standard VST3 folders, and what happens when the installed version is older than the
  saved one.
