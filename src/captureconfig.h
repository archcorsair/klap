#pragma once

namespace Klap {
// Recordings use a constant frame rate: the stream is limited to it and the
// writer repeats the newest frame on each elapsed-clock slot.
inline constexpr int CaptureFps = 30;
}
