// Rooms for the convolver that need no recording: each impulse response is built from the physics of a rectangular room, so every one of
// them sounds like a space that could exist. (The last one, the centre of Stonehenge, is not a box: see stonehenge.h.) The direct sound and the first reflections come from the image-source method (the room's walls
// mirror the source), the diffuse tail from noise that fades in three frequency bands (the lows last longest, the highs die with the air and
// the walls), with the tail's energy set by the room's critical distance. The two ears hear different paths, so the response is stereo.
#pragma once

#include <memory>
#include <string>

#include "core/node.h"

namespace wax {

constexpr int kBoxRoomCount = 4;                    // the rectangular rooms
constexpr int kStonehengeRoom = kBoxRoomCount + 1;
constexpr int kRoomCount = kStonehengeRoom;         // rooms 1 to kRoomCount; 0 means "use the sample"
// Songs store the number, so a new room goes at the end.

// The room's name, for lists ("studio", "chamber", "hall", "church", "stonehenge"); empty for a number outside 1..kRoomCount.
std::string roomName(int room);

// Where the sound is in a room: straight ahead of you, or ahead and about 30 degrees to one side (the two sources of true stereo).
enum class RoomSource { Centre = 0, Left, Right };

// The impulse response of a room at the given sample rate, as the convolver takes a sample (stereo, volume 1). Always the same for the same
// arguments. Returns nullptr for a number outside 1..kRoomCount.
std::shared_ptr<const SampleMessage> makeRoom(int room, double sampleRate, RoomSource source = RoomSource::Centre);

}  // namespace wax
