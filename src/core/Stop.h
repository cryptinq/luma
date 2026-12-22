#pragma once
#include <atomic>

namespace houle
{
// Long work on a thread of its own asks now and then whether anyone still waits for it. The thread
// that starts the work says where to look; elsewhere the answer is always no.
inline thread_local const std::atomic<bool>* stopFlag = nullptr;
inline bool stopAsked() noexcept { return stopFlag && stopFlag->load (std::memory_order_relaxed); }

// Files of 32-bit samples can hold anything. Beyond this level (+24 dB) it is not sound any more.
constexpr float kLoudest = 16;
}
