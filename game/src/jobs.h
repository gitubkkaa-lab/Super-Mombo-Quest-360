// Spreading CPU work over the cores: the console has three, two hardware threads each.
#pragma once

#include <functional>

namespace mq {

// Runs fn(0..n-1), each index once, on the calling thread and the platform's workers; returns when all are done.
// fn must not touch the scene, the GPU or the log: only its own inputs and outputs.
void parallel_for(int n, const std::function<void(int)> &fn);

} // namespace mq
