#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <string>

#include "Console.h"
#include "Layout.h"
#include "Pacer.h"
#include "Session.h"

// The window's plain C++ layer, with no toolkit: the console onto the session,
// the frame's layout and when the window draws. It builds on every platform.
namespace {

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

} // namespace

TEST_CASE("the console lists each line sent with the session's reply") {
  modular::daw::Session session(quietSession());
  modular::daw::Session reference(quietSession());
  daw_gui::Console console(session);
  CHECK(console.entries().empty());

  console.send("tempo 90");
  console.send("arrangement");
  REQUIRE(console.entries().size() == 2);
  CHECK(console.entries()[0].line == "tempo 90");
  CHECK(console.entries()[0].reply == reference.run("tempo 90"));
  CHECK_FALSE(console.entries()[0].failed);
  CHECK(console.entries()[1].line == "arrangement");
  CHECK(console.entries()[1].reply == reference.run("arrangement"));
  CHECK(console.entries()[1].reply.find("90") != std::string::npos);
}

TEST_CASE("a failed command is listed as failed and changes nothing") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  const auto before = session.run("arrangement");
  console.send("tempo -4");
  REQUIRE(console.entries().size() == 1);
  CHECK(console.entries()[0].failed);
  CHECK(console.entries()[0].reply.rfind("error: ", 0) == 0);
  CHECK(session.run("arrangement") == before);
}

TEST_CASE("a blank line is not sent") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  console.send("");
  console.send("   \t ");
  CHECK(console.entries().empty());
}

TEST_CASE("opening a project first is a line in the console") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  console.open("missing folder/no project.modular");
  REQUIRE(console.entries().size() == 1);
  CHECK(console.entries()[0].line == "open \"missing folder/no project.modular\"");
  CHECK(console.entries()[0].failed);
}

TEST_CASE("quit through the console ends the program") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  CHECK_FALSE(console.quitting());
  console.send("quit");
  CHECK(console.quitting());
}

TEST_CASE("the frame has a transport bar, a middle, a bottom pane and a status line") {
  const daw_gui::Layout layout = daw_gui::layoutFrame(1280, 800, 20);
  // Stacked top to bottom, each starting where the one above ends, filling the window.
  CHECK(layout.transport.y == 0);
  CHECK(layout.middle.y == layout.transport.y + layout.transport.height);
  CHECK(layout.bottom.y == layout.middle.y + layout.middle.height);
  CHECK(layout.status.y == layout.bottom.y + layout.bottom.height);
  CHECK(layout.status.y + layout.status.height == 800);
  for (const auto& area :
       {layout.transport, layout.middle, layout.bottom, layout.status}) {
    CHECK(area.x == 0);
    CHECK(area.width == 1280);
    CHECK(area.height > 0);
  }
  // The bars fit a line of text; the middle is larger than the bottom pane.
  CHECK(layout.transport.height >= 20);
  CHECK(layout.status.height >= 20);
  CHECK(layout.middle.height > layout.bottom.height);
}

TEST_CASE("a window too small for the frame gives no area a negative size") {
  for (const float height : {0.0f, 10.0f, 50.0f, 90.0f}) {
    const daw_gui::Layout layout = daw_gui::layoutFrame(300, height, 20);
    for (const auto& area : {layout.transport, layout.middle, layout.bottom,
                             layout.status}) {
      CHECK(area.height >= 0);
      CHECK(area.y + area.height <= height);
    }
  }
}

TEST_CASE("the window draws after input and rests otherwise") {
  daw_gui::Pacer pacer;
  // The first frame is drawn without input.
  CHECK(pacer.shouldDraw());
  pacer.drew();
  // A few more frames settle what the first one laid out, then it rests.
  int settling = 0;
  while (pacer.shouldDraw()) {
    pacer.drew();
    ++settling;
    REQUIRE(settling < 10);
  }
  CHECK_FALSE(pacer.shouldDraw());
  // Input wakes it for the same few frames, and only those.
  pacer.input();
  int woken = 0;
  while (pacer.shouldDraw()) {
    pacer.drew();
    ++woken;
    REQUIRE(woken < 10);
  }
  CHECK(woken == settling + 1);
  CHECK_FALSE(pacer.shouldDraw());
}
