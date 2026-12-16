#pragma once
#include <functional>
#include <string>

#include "render.hpp"

enum class ChildResult { ok, timed_out, crashed };

// Runs draw() in a child process with a time limit and 1 GB of new memory, so that hostile
// input which hangs, crashes or balloons a library costs one picture and not the program.
// `error` is what draw() reported.
// shortcut: fork() is POSIX only; Windows needs a worker process of its own.
ChildResult draw_in_child(const std::function<Bitmap(std::string& error)>& draw, unsigned seconds,
                          Bitmap& out, std::string& error);
