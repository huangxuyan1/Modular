#include "doctest.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "Chain.h"
#include "Gestures.h"
#include "ModulatorEdits.h"
#include "Session.h"

#include "SoundFontTestFiles.h"

// A track's chain as the Device tab draws it, as plain C++ with no toolkit: its
// links read from the view data, the controls on them, their sliders' scales and
// bands, the lines they send and where it all lies. Part of daw_gui_core_tests.
namespace {

using modular::daw::ControlView;
using modular::daw::TrackView;
using modular::daw::ViewData;
using Kind = daw_gui::ChainLink::Kind;

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

// A soundfont of one looping tone on preset 0:0.
std::vector<std::uint8_t> toneFont() {
  sf2test::File file;
  std::vector<std::int16_t> points(400);
  for (std::size_t i = 0; i < points.size(); ++i) points[i] = (i / 20) % 2 ? 9000 : -9000;
  sf2test::Sample tone{"tone", points};
  tone.loop = sf2test::Loop{100, 300};
  file.samples = {tone};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{sf2test::set(sf2test::gen::kSampleModes, 1),
                               sf2test::set(sf2test::gen::kSampleId, 0)}}}});
  file.presets.push_back(
      {"piano", 0, 0, {{{sf2test::set(sf2test::gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// A session with one soundfont track, Keys.
struct Song {
  modular::daw::Session session{quietSession()};

  Song() {
    const auto font = std::filesystem::temp_directory_path() /
        ("modular-daw-gui-chain-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
         ".sf2");
    {
      std::ofstream out(font, std::ios::binary);
      const auto bytes = toneFont();
      out.write(reinterpret_cast<const char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    }
    run("track add Keys " + daw_gui::quotedWord(font.string()));
    std::error_code error;
    std::filesystem::remove(font, error);
  }

  std::string run(const std::string& line) {
    const std::string reply = session.run(line);
    REQUIRE_MESSAGE(!session.failed(), line << " -> " << reply);
    return reply;
  }

  TrackView keys() const { return session.view().tracks.at(0); }
  modular::NodeId track() const { return keys().id; }
  std::string id() const { return modular::daw::idText(track()); }
};

ControlView control(const std::string& name, const char* units, double low, double high,
                    double value = 0, bool flag = false) {
  ControlView view;
  view.name = name;
  view.units = units;
  view.flag = flag;
  view.value = value;
  view.low = low;
  view.high = high;
  return view;
}

// A track as one saved before instruments had controls: its strip's three, and no
// instrument's.
TrackView olderTrack(const std::string& instrument) {
  TrackView track;
  track.id = 7;
  track.number = 1;
  track.name = "Piano";
  track.instrument = instrument;
  track.controls = {control("volume", "dB", -INFINITY, 6, -4.5),
                    control("pan", "", -1, 1, -0.25),
                    control("mute", "flag", 0, 1, 0, true)};
  return track;
}

// The labels of a link's controls, in order.
std::vector<std::string> labelsOf(const daw_gui::ChainLink& link) {
  std::vector<std::string> labels;
  for (const daw_gui::ChainControl& each : link.controls) labels.push_back(each.label);
  return labels;
}

bool inside(const daw_gui::Area& inner, const daw_gui::Area& outer) {
  return inner.x >= outer.x && inner.y >= outer.y &&
         inner.x + inner.width <= outer.x + outer.width &&
         inner.y + inner.height <= outer.y + outer.height;
}

bool apart(const daw_gui::Area& a, const daw_gui::Area& b) {
  return a.x + a.width <= b.x || b.x + b.width <= a.x || a.y + a.height <= b.y ||
         b.y + b.height <= a.y;
}

} // namespace

TEST_CASE("a soundfont track's chain is its soundfont with its seven controls, then its "
          "mixer strip") {
  Song song;
  const TrackView keys = song.keys();
  const auto chain = daw_gui::chainOf(keys);
  REQUIRE(chain.size() == 2);

  const daw_gui::ChainLink& sound = chain[0];
  CHECK(sound.kind == Kind::Instrument);
  CHECK(sound.title == "Soundfont");
  REQUIRE(keys.instrument.rfind("soundfont ", 0) == 0);
  CHECK(sound.detail == keys.instrument.substr(10));
  CHECK(sound.detail.ends_with(", preset 0:0"));
  CHECK(sound.soundfont);
  CHECK(sound.note.empty());
  CHECK(labelsOf(sound) == std::vector<std::string>{"sustain", "mod wheel", "volume", "pan",
                                                    "expression", "pitch bend",
                                                    "pressure"});
  // Each names its control, which came with its controller's modulation, whose
  // depth is shown beside it.
  const char* controllers[] = {"cc64", "cc1", "cc7", "cc10", "cc11", "pitch-bend",
                               "pressure"};
  for (std::size_t i = 0; i < sound.controls.size(); ++i) {
    const daw_gui::ChainControl& each = sound.controls[i];
    const ControlView& named = keys.controls.at(each.control);
    CHECK(named.name == "instrument." + std::string(i == 1   ? "mod-wheel"
                                                    : i == 5 ? "pitch-bend"
                                                             : sound.controls[i].label));
    REQUIRE(each.builtIn);
    CHECK(named.modulators.at(*each.builtIn).controller == controllers[i]);
  }

  const daw_gui::ChainLink& strip = chain[1];
  CHECK(strip.kind == Kind::Strip);
  CHECK(strip.title == "Mixer strip");
  CHECK(strip.detail.empty());
  CHECK(strip.controls.empty());
  CHECK_FALSE(strip.soundfont);
}

TEST_CASE("a modulator's own controls are no rows of the chain, and its built-in "
          "modulation is the first by its own controller") {
  Song song;
  const std::string keys = song.id();
  song.run("mod add " + keys + " instrument.pan lfo");
  song.run("mod add " + keys + " instrument.pan.mod2.depth lfo");
  auto chain = daw_gui::chainOf(song.keys());
  REQUIRE(chain.size() == 2);
  // Seven rows still: the LFO's depth and rate, and its depth's own LFO's, are
  // controls of the track, but no row of the soundfont's.
  CHECK(chain[0].controls.size() == 7);
  const auto& pan = chain[0].controls.at(3);
  CHECK(pan.label == "pan");
  CHECK(pan.builtIn == 0u);

  // Its own controller modulation taken off, the pan has none; one by that
  // controller added again is taken for it, as the timeline's rows take it.
  song.run("mod remove " + keys + " instrument.pan 1");
  chain = daw_gui::chainOf(song.keys());
  CHECK_FALSE(chain[0].controls.at(3).builtIn);
  song.run("mod add " + keys + " instrument.pan controller cc10");
  chain = daw_gui::chainOf(song.keys());
  CHECK(chain[0].controls.at(3).builtIn == 1u);
  CHECK(daw_gui::builtInModulator(
            song.keys().controls.at(chain[0].controls.at(3).control)) == 1u);
}

TEST_CASE("a soundfont set before instruments had controls has a note and no control") {
  const auto older = daw_gui::chainOf(olderTrack("soundfont tone.sf2, preset 0:0"));
  REQUIRE(older.size() == 2);
  CHECK(older[0].title == "Soundfont");
  CHECK(older[0].detail == "tone.sf2, preset 0:0");
  CHECK(older[0].soundfont);
  CHECK(older[0].controls.empty());
  CHECK_FALSE(older[0].note.empty());
  CHECK(older[1].kind == Kind::Strip);

  // An instrument the DAW does not recognize, and none at all, have no note.
  const auto other = daw_gui::chainOf(olderTrack("instrument"));
  CHECK(other[0].title == "Instrument");
  CHECK(other[0].detail.empty());
  CHECK_FALSE(other[0].soundfont);
  CHECK(other[0].note.empty());
  const auto none = daw_gui::chainOf(olderTrack("no instrument"));
  CHECK(none[0].title == "No instrument");
  CHECK_FALSE(none[0].soundfont);
  CHECK(none[0].note.empty());
  CHECK(none[1].kind == Kind::Strip);
}

TEST_CASE("a control on a link is labelled by its name after the link's word") {
  CHECK(daw_gui::chainLabel("instrument.mod-wheel") == "mod wheel");
  CHECK(daw_gui::chainLabel("instrument.pitch-bend") == "pitch bend");
  CHECK(daw_gui::chainLabel("instrument.volume") == "volume");
  CHECK(daw_gui::chainLabel("pan") == "pan");
  modular::daw::ModulatorView wheel;
  wheel.kind = "controller";
  wheel.controller = "cc1";
  CHECK(daw_gui::builtInLabel(wheel) == "cc1 depth");
  wheel.controller = "pitch-bend";
  CHECK(daw_gui::builtInLabel(wheel) == "pitch-bend depth");
}

TEST_CASE("a control's slider on a link spans its range, in whole numbers for a "
          "soundfont's") {
  const auto volume = daw_gui::chainScale(control("instrument.volume", "", 0, 127, 100));
  CHECK(volume.low == 0);
  CHECK(volume.high == 127);
  CHECK_FALSE(volume.logarithmic);
  CHECK(volume.step == 1);
  CHECK(daw_gui::sliderWord(volume, 63.6) == "64");
  // A pitch bend's lane takes tens, and so does its slider.
  const auto bend = daw_gui::chainScale(control("instrument.pitch-bend", "", -8192, 8191));
  CHECK(bend.low == -8192);
  CHECK(bend.high == 8191);
  CHECK(bend.step == 10);
  CHECK(daw_gui::sliderWord(bend, 8191) == "8191");
  // A control of a small range keeps its lane's steps.
  const auto small = daw_gui::chainScale(control("instrument.amount", "", 0, 1, 0.5));
  CHECK(small.step == doctest::Approx(0.001));
}

TEST_CASE("a control's band on a link leaves out the modulation it was built with") {
  Song song;
  const std::string keys = song.id();
  const auto named = [&](const std::string& name) {
    const TrackView track = song.keys();
    for (const ControlView& each : track.controls)
      if (each.name == name) return each;
    FAIL("no control " << name);
    return ControlView{};
  };
  // Its controller's alone: no band, though modulationRange() spans it all.
  CHECK(daw_gui::modulationRange(song.keys(), named("instrument.pan"), std::nullopt));
  CHECK_FALSE(daw_gui::addedRange(song.keys(), named("instrument.pan"), std::nullopt));
  // An LFO added at depth 10 moves the pan 10 either side of its 64.
  song.run("mod add " + keys + " instrument.pan lfo");
  song.run("set " + keys + " instrument.pan.mod2.depth 10");
  const auto range = daw_gui::addedRange(song.keys(), named("instrument.pan"), std::nullopt);
  REQUIRE(range);
  CHECK(range->low == doctest::Approx(54));
  CHECK(range->high == doctest::Approx(74));
}

TEST_CASE("the tab's slider drags send set lines under a key of their own") {
  daw_gui::SliderDrag drag{daw_gui::kChainDragKind};
  const daw_gui::SliderTarget volume{daw_gui::SliderTarget::Kind::Control, 4,
                                     "instrument.volume"};
  const auto scale = daw_gui::chainScale(control("instrument.volume", "", 0, 127, 100));
  REQUIRE(drag.press(volume, scale, 100));
  drag.move(90.4);
  CHECK(drag.take() == "gesture chain-4-1 set #4 instrument.volume 90");
  drag.release();
  drag.settle();
  CHECK_FALSE(drag.busy());
  REQUIRE(drag.press(volume, scale, 90));
  drag.move(80);
  CHECK(drag.take() == "gesture chain-4-2 set #4 instrument.volume 80");
  // A modulator's row keeps its own kind.
  daw_gui::SliderDrag rows;
  REQUIRE(rows.press({daw_gui::SliderTarget::Kind::Control, 4, "pan.mod1.depth"},
                     daw_gui::SliderScale{}, 0));
  rows.move(0.5);
  CHECK(rows.take() == "gesture mod-4-1 set #4 pan.mod1.depth 0.5");
}

TEST_CASE("the lines the tab's controls send are commands the session takes") {
  Song song;
  const auto track = song.track();
  const std::string sent[] = {daw_gui::setLine(track, "instrument.sustain", "on"),
                              daw_gui::setLine(track, "instrument.volume", "90"),
                              daw_gui::setLine(track, "instrument.pitch-bend", "-8192"),
                              daw_gui::setLine(track, "instrument.volume.mod1.depth", "64")};
  for (const std::string& line : sent) song.run(line);
  const TrackView keys = song.keys();
  const auto valueOf = [&](const std::string& name) {
    for (const ControlView& each : keys.controls)
      if (each.name == name) return *each.value;
    FAIL("no control " << name);
    return 0.0;
  };
  CHECK(valueOf("instrument.sustain") == 1);
  CHECK(valueOf("instrument.volume") == 90);
  CHECK(valueOf("instrument.pitch-bend") == -8192);
  CHECK(valueOf("instrument.volume.mod1.depth") == 64);
}

TEST_CASE("a chain's links stand side by side with an arrow between, each control "
          "inside its link") {
  Song song;
  const auto chain = daw_gui::chainOf(song.keys());
  const float line = 20;
  // Tall enough for the seven rows in one column.
  const auto tall = daw_gui::placeChain(chain, 10, 30, 400, line);
  REQUIRE(tall.links.size() == 2);
  REQUIRE(tall.arrows.size() == 1);
  CHECK(tall.name.x == 10);
  CHECK(tall.name.y == 30);
  CHECK(tall.name.height == line);
  const auto& sound = tall.links[0];
  const auto& strip = tall.links[1];
  CHECK(sound.box.x == 10);
  CHECK(sound.box.y >= tall.name.y + tall.name.height);
  CHECK(sound.box.y + sound.box.height == doctest::Approx(30 + 400));
  CHECK(strip.box.height == sound.box.height);
  // Left to right, the arrow between.
  const auto& arrow = tall.arrows[0];
  CHECK(arrow.x >= sound.box.x + sound.box.width);
  CHECK(strip.box.x >= arrow.x + arrow.width);
  CHECK(tall.width == doctest::Approx(strip.box.x + strip.box.width - 10));
  CHECK(tall.height == doctest::Approx(400));

  // The title row at the top, the soundfont's button at its right end.
  CHECK(inside(sound.title, sound.box));
  CHECK(inside(sound.button, sound.box));
  CHECK(sound.button.width > 0);
  CHECK(sound.button.y == sound.title.y);
  CHECK(sound.button.x >= sound.title.x + sound.title.width);
  CHECK(strip.button.width == 0);
  // Seven rows down one column, each a control tall, its depth beside its value.
  REQUIRE(sound.rows.size() == 7);
  for (std::size_t i = 0; i < 7; ++i) {
    const auto& row = sound.rows[i];
    CAPTURE(i);
    CHECK(inside(row.value, sound.box));
    CHECK(inside(row.depth, sound.box));
    CHECK(row.value.height == line);
    CHECK(row.depth.y == row.value.y);
    CHECK(row.depth.x > row.value.x + row.value.width);
    CHECK(row.value.y >= sound.title.y + sound.title.height);
    CHECK(row.value.x == sound.rows[0].value.x);
    if (i > 0) CHECK(row.value.y > sound.rows[i - 1].value.y + line);
  }
  // The strip's controls, one row each: mute and solo, volume, pan.
  for (const auto* each : {&strip.strip.mute, &strip.strip.solo, &strip.strip.volume,
                           &strip.strip.pan}) {
    CHECK(inside(*each, strip.box));
    CHECK(each->height == line);
    CHECK(each->y >= strip.title.y + strip.title.height);
  }
  CHECK(strip.strip.mute.y == strip.strip.solo.y);
  CHECK(apart(strip.strip.mute, strip.strip.solo));
  CHECK(strip.strip.volume.y > strip.strip.mute.y);
  CHECK(strip.strip.pan.y > strip.strip.volume.y);
  CHECK(strip.strip.volumeField.x == strip.strip.volume.x);
  CHECK(strip.strip.volumeField.width == strip.strip.volume.width);

  // A pane with room for three rows: the soundfont's run on into three columns,
  // and the link is as much wider; the strip's three still fit one.
  const auto low = daw_gui::placeChain(chain, 10, 30, 6.5f * line, line);
  const auto& wide = low.links[0];
  REQUIRE(wide.rows.size() == 7);
  CHECK(wide.rows[3].value.y == wide.rows[0].value.y);
  CHECK(wide.rows[3].value.x > wide.rows[0].depth.x + wide.rows[0].depth.width);
  CHECK(wide.rows[6].value.y == wide.rows[0].value.y);
  CHECK(wide.rows[6].value.x > wide.rows[3].value.x);
  CHECK(wide.box.width > 2.5f * sound.box.width);
  for (const auto& row : wide.rows) {
    CHECK(inside(row.value, wide.box));
    CHECK(inside(row.depth, wide.box));
  }
  const auto& kept = low.links[1];
  CHECK(kept.strip.pan.y > kept.strip.volume.y);
  CHECK(kept.strip.pan.x == kept.strip.volume.x);
  // Never less than one row, however short: then every row is a column.
  const auto flat = daw_gui::placeChain(chain, 10, 30, line, line);
  for (const auto& row : flat.links[0].rows) CHECK(inside(row.value, flat.links[0].box));
  CHECK(flat.links[0].rows[1].value.y == flat.links[0].rows[0].value.y);
  CHECK(flat.links[0].rows[1].value.x > flat.links[0].rows[0].depth.x);
  const auto& narrow = flat.links[1];
  CHECK(narrow.strip.pan.y == narrow.strip.mute.y);
  CHECK(narrow.strip.volume.y == narrow.strip.mute.y);
  CHECK(narrow.strip.volume.x > narrow.strip.solo.x + narrow.strip.solo.width);
  CHECK(narrow.strip.pan.x > narrow.strip.volume.x + narrow.strip.volume.width);
  CHECK(inside(narrow.strip.pan, narrow.box));
}

TEST_CASE("a link's note lies under its title, and an instrument without controls is "
          "as narrow as its title allows") {
  const float line = 20;
  const auto older =
      daw_gui::placeChain(daw_gui::chainOf(olderTrack("soundfont tone.sf2, preset 0:0")), 0,
                          0, 300, line);
  const auto& sound = older.links.at(0);
  CHECK(sound.rows.empty());
  CHECK(inside(sound.note, sound.box));
  CHECK(sound.note.y >= sound.title.y + sound.title.height);
  CHECK(sound.note.height >= line);
  CHECK(sound.button.width > 0);
  const auto none =
      daw_gui::placeChain(daw_gui::chainOf(olderTrack("no instrument")), 0, 0, 300, line);
  CHECK(none.links.at(0).note.width == 0);
  CHECK(none.links.at(0).button.width == 0);
  CHECK(none.links.at(0).box.width < sound.box.width);
  CHECK(none.links.at(0).box.width >= 6 * line);
}
