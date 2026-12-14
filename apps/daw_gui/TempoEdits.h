#pragma once

#include <optional>
#include <vector>

#include "Arrangement.h"
#include "LaneEdits.h"
#include "ViewData.h"

// The tempo lane as plain C++, with no toolkit type: its key, the tempo's
// menu, how its tempos lie up its row, the lane as the window shows it under
// the signature lane, and the tempo the Tempo field shows. Its points are
// drawn and dragged as any lane's (LaneEdits.h), and every line names it
// `tempo`: `lane add tempo`, `point add tempo 9:1 96`.
namespace daw_gui {

// The tempo lane's key: no track, the control "tempo".
LaneKey tempoLaneKey();

// The tempo's menu, opened on the Tempo field or on the lane's name: "Add
// lane" while the song has no tempo lane, greyed without a tempo to add one
// to; else "Re-enable lane", which can be chosen while a typed tempo overrides
// the lane, and "Remove lane". The tempo takes no modulator.
std::vector<ControlItem> tempoItems(const modular::daw::ViewData& view);

// How the tempo lane's tempos lie up its row: from below the slowest of its
// points to above the fastest, with room either side of half their distance
// and at least 40 bpm, out to whole tens, within the tempos the DAW takes, 1 to
// 1000. The hand-set tempo, which the lane does not draw, counts only without
// points, and 120 without that. The pointer gives whole beats per minute, and
// the ends their own.
LaneScale tempoScale(const modular::daw::ViewData& view);

// The tempo lane as the window shows it, in the arrangement's tempo lane
// (ArrangementFrame::tempoLane), on the song's bars; none while the song has
// no tempo lane or the arrangement lays none out.
std::optional<ShownLane> shownTempoLane(const ArrangementView& arrangement,
                                        const modular::daw::ViewData& view);

// The tempo the Tempo field shows: the lane's at the playhead, or at beat 0
// with none, while the lane plays; the hand-set tempo while a typed tempo
// overrides it or the song has no lane; none without a tempo.
std::optional<double> shownTempo(const modular::daw::ViewData& view,
                                 std::optional<double> playhead);

} // namespace daw_gui
