#pragma once
#include "rddragon.hpp"
#include <atomic>
namespace rddragon {
// Only the render thread changes idle -> choosing or requests cancellation.
// The worker commits to extraction exactly once, after a successful selection.
enum class ImportPhase { Idle, Choosing, Canceling, Extracting, Done };
string choosePack(string &path, const std::atomic<ImportPhase> &phase);
} // namespace rddragon
