// The centre of Stonehenge as an impulse response for the convolver: the one built-in room that is not a box, so it is kept as data (made by
// tools/stonehenge) instead of being built from its measurements like the ones in rooms.cpp.
#pragma once

#include <memory>

#include "core/node.h"
#include "nodes/rooms.h"

namespace wax {

// The response at the given sample rate, as the convolver takes a sample (stereo, volume 1). Reflections only: the dry sound is the node's.
std::shared_ptr<const SampleMessage> makeStonehenge(double sampleRate, RoomSource source);

}  // namespace wax
