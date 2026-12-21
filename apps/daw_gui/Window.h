#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "ChainView.h"
#include "ClipEdits.h"
#include "Console.h"
#include "FileMenu.h"
#include "Gestures.h"
#include "LanesView.h"
#include "LoopRegion.h"
#include "MixerView.h"
#include "ModulatorsView.h"
#include "NumberField.h"
#include "PianoRollView.h"
#include "Selection.h"
#include "SignatureLane.h"
#include "ViewData.h"

// The window's drawing code: the one place that calls the toolkit. It draws the
// transport bar, the arrangement, the bottom pane and the status line where the
// layout puts them, from the console's view data; every change to the project
// it makes is a line handed to the console.
namespace daw_gui {

class Window {
public:
  // The choosers are the system's file choosers in the program and a test's own
  // in a test; an empty one counts as cancelled.
  explicit Window(Console& console, FileChoosers choosers = {});

  // Draws one frame over the whole of the toolkit's display, inside a frame the
  // caller began. It first takes in what the console finished.
  void draw();

  // The window is being closed: asks about unsaved changes, then sends `quit`.
  void close();

  // Files dropped from the system's drag and drop at (x, y), in the toolkit's
  // display coordinates: each becomes a `clip import` onto the track there, at
  // the grid cell under the pointer, all sent as one batch. A drop anywhere
  // else, or while a line runs, sends nothing.
  void drop(const std::vector<std::string>& files, float x, float y);

  // Whether frames are wanted without input: the song plays, so the playhead
  // moves, a line runs, or a fader let go has its last line to send.
  bool live() const;
  // The project's file and whether it has unsaved changes (windowTitle).
  std::string title() const;

  // The clip the user selected last, by its track's id and its own, which the
  // piano roll shows; a track alone, its header clicked, with no clip; nothing
  // at all when nothing is selected. Where the user is looking, never in the
  // project.
  using Selection = Pick;
  const Selection& selection() const { return selection_.current(); }
  // Every clip selected, by a click, Ctrl with clicks or a box, in the order
  // selected; none for a track alone.
  const std::vector<Pick>& selectedClips() const { return selection_.clips(); }
  // The box being drawn from empty lane space, if any, and the clips it touches.
  const ClipBox& clipBox() const { return box_; }
  // The arrangement's geometry as last drawn, scroll and zoom included.
  const ArrangementView& arrangement() const { return arrangement_; }
  // The drag in progress, or let go with its line pending, if any, and its
  // preview.
  const Drag& drag() const { return drag_; }
  // The trim or copy being dragged, or pending, if any, and its preview.
  const ClipEdit& clipEdit() const { return edit_; }
  // A press on the ruler in progress, or pending, if any: the playhead or a
  // loop handle, and where it would put them.
  const RulerPress& rulerPress() const { return ruler_; }
  // The mixer's controls, in the headers and the mixer pane.
  const MixerView& mixer() const { return mixer_; }
  // The piano roll, in the bottom pane.
  const PianoRollView& pianoRoll() const { return piano_; }
  // The controls' lanes, in rows under their tracks.
  const LanesView& lanes() const { return lanes_; }
  // The modulators' rows under their tracks.
  const ModulatorsView& modulators() const { return modulators_; }
  // The selected track's chain, in the bottom pane's Device tab.
  const ChainView& chain() const { return chain_; }
  // The frame as last laid out, and the bottom pane's height and fold as the
  // user set them: window layout, never in the project.
  const Layout& layout() const { return layout_; }
  const BottomPane& bottomPane() const { return pane_; }
  // A time signature change dragged along the lane under the ruler, or let go
  // with its line pending, if any, and its preview.
  const SignatureDrag& signatureDrag() const { return signatureDrag_; }

private:
  void keys();
  void drawTransport();
  void drawFileMenu();
  void drawArrangement();
  void pointer(const modular::daw::ViewData& view, std::size_t rows);
  void drawRename(const modular::daw::ViewData& view);
  void drawMenus();
  void drawAddTrack(const modular::daw::ViewData& view);
  void drawTrackForm();
  void startRename(const modular::daw::ViewData& view, Selection target);
  void startTrackForm(modular::NodeId track);
  // Delete, Backspace and the Edit menu's Delete: the notes selected in the
  // piano roll while it shows, else the selected clips, else the track.
  bool canDelete() const;
  void deleteSelected();
  void drawBottomPane();
  void drawSplitter();
  void drawConsole();
  void drawStatus();
  void drawQuestion();
  // A gesture's line. While a line runs, a gesture sends nothing, since what
  // it would send was read before that line changed the project. Returns
  // whether it sent the line.
  bool send(const std::string& line);
  // Where the playhead shows: where the ruler holds it or has sent it, until
  // that seek has been read back; else the view data's, if the project has one.
  std::optional<double> playhead() const;
  void playOrStop();
  // Clip edits and undo (WindowEdits.cpp).
  bool typing() const;
  // Whether a press on the arrangement has taken a clip, an edge, a header,
  // the ruler, a time signature change or empty lane space for a box, or one on
  // the piano roll's grid a note or its end, or its right button the notes it
  // passes, dragged yet or not.
  bool pressed() const;
  void editKeys();
  void drawEditMenu();
  void drawUndoRedo();
  void drawClipEditItems();
  void splitAtPlayhead(Selection target);
  void duplicate(Selection target);
  // The signature lane under the ruler (WindowSignatures.cpp): its changes,
  // a change dragged, its menu and the signature typed at a bar.
  void drawSignatureLane(const modular::daw::ViewData& view);
  void drawSignatureMenu();
  void drawSignatureForm(const modular::daw::ViewData& view);
  void startSignatureForm(const LaneTarget& target);

  Console& console_;
  // The system's soundfont chooser; the File menu has the rest.
  std::function<std::optional<std::string>()> chooseSoundFont_;
  FileMenu files_;
  // Where the user is looking, never part of the project.
  ArrangementView arrangement_;
  ArrangementSelection selection_;
  // A clip pressed with Ctrl: on release it joins the selection or leaves it,
  // unless the press became a copy.
  std::optional<Pick> ctrlClip_;
  ClipBox box_;
  Drag drag_;
  ClipEdit edit_;
  RulerPress ruler_;
  SignatureDrag signatureDrag_;
  // The bar the signature lane's menu was opened at, and a signature being
  // typed at a bar, until Enter or a click elsewhere sends it and Escape drops
  // it.
  LaneTarget signatureTarget_;
  struct SignatureForm {
    long long bar = 1;
    std::string text;
    std::string was;
    bool focus = true;
  };
  std::optional<SignatureForm> signatureForm_;
  // The field a fader or a slider is typed into.
  NumberField numbers_;
  MixerView mixer_;
  PianoRollView piano_;
  LanesView lanes_;
  ModulatorsView modulators_;
  ChainView chain_;
  // The frame, the bottom pane's size as the user dragged or folded it, and
  // where on the splitter a drag of it took hold.
  Layout layout_;
  BottomPane pane_;
  float splitterGrab_ = 0;
  // Whether the bottom pane showed the piano roll in the last frame, so Delete
  // and Backspace remove its selected notes.
  bool pianoOpen_ = false;
  // The clip or track whose menu is open, the beat it was opened at, and the
  // clips its Remove takes: the selection, when the clip is in it.
  Selection menuTarget_;
  double menuBeat_ = 0;
  std::vector<Pick> menuClips_;
  // A name being edited in place, until Enter or a click elsewhere sends it
  // and Escape drops it.
  struct Rename {
    Selection target;
    std::string text;
    std::string was;
    bool focus = true;
  };
  std::optional<Rename> rename_;
  // What a control that shows the view data sent, shown in its place until the
  // project has been read after the line (draw()), as a drag's preview is: the
  // loop's switch, the tempo, and a name renamed in place.
  std::optional<bool> loopSent_;
  std::optional<double> tempoSent_;
  struct NameSent {
    Selection target;
    std::string name;
  };
  std::optional<NameSent> nameSent_;
  // The soundfont and preset asked for by "Add track" (no track) or a track's
  // "Sound...", until OK sends them.
  struct TrackForm {
    modular::NodeId track = modular::kNoNode;
    std::string name;
    std::string file;
    std::string preset;
  };
  std::optional<TrackForm> form_;
  bool firstFrame_ = true;
  bool focusPrompt_ = true;
  bool promptActive_ = false;
  std::size_t linesShown_ = 0;
  std::string prompt_;
  // The tempo as it is being typed, until Enter sends it.
  double tempo_ = 0;
  bool typingTempo_ = false;
  // The Tempo field right-clicked: the tempo's menu opens in the arrangement,
  // where the lanes' menus are, in the same frame.
  bool tempoMenuAsked_ = false;
};

} // namespace daw_gui
