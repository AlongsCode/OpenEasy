#pragma once

#include <cstdint>

// Cooperative source debugging. The host, Linux and the Android targets are
// little-endian. No addresses, host handles or C++ objects cross this boundary.
namespace easyc::source_debug::wire {
inline constexpr uint32_t Magic = 0x3444454f; // OED4
inline constexpr uint32_t MaxThreads = 256, MaxFrames = 256, MaxVariables = 4096, MaxText = 16384;
inline constexpr uint32_t MaxSnapshot = 4 * 1024 * 1024;

// Device -> IDE, once. A new token is generated for every F5 session.
struct Hello { uint32_t magic, pid; char token[32]; };

// IDE -> device. Send all initial breakpoints before the first Resume or Into.
// Breakpoints can change while running. Disconnect resumes a deployed Android
// app and stops an IDE-launched Linux process.
enum Op : uint32_t { Resume = 0, Into = 1, Over = 2, Out = 3, Bind = 4, Unbind = 5, Detach = 6,
                     Expand = 7, Collapse = 8, Assign = 9, SelectFrame = 10, SelectThread = 11 };
// While paused, handler is the 1-based snapshot node for Expand/Collapse/Assign.
// Assign is followed by offset bytes (scalar bits or UTF-8), never a host address.
// SelectFrame takes a zero-based index into the last Stop's frames, offset = 0.
// SelectThread takes an OS thread ID, offset = 0, and resets the frame to zero.
struct Command { uint32_t op, handler, offset; };

// Device -> IDE. Stop, threads, selected thread's frames (top first), variables.
// A new stop selects frame zero on stopped_tid. Only that thread is writable
// and stepping always follows stopped_tid, regardless of the inspected thread.
// Each row is followed by size bytes of UTF-8 or a bounded binary preview.
enum Reason : uint32_t { Breakpoint = 1, Step = 2, Refresh = 3, Rejected = 4 };
struct Stop { uint32_t reason, frames, variables, threads, stopped_tid, selected_tid; };
// A thread outside a cooperative stop has frames = 0 and cannot be inspected.
struct Thread { uint32_t tid, handler, offset, frames; };
struct Frame { uint32_t handler, offset; };
enum Flag : uint32_t {
    Array = 1, Text = 2, Binary = 4, Complex = 8, Readable = 16, Truncated = 32,
    ReadOnly = 64, Expandable = 128, Expanded = 256, Range = 512, Element = 1024
};
// Compiler layout for both native debuggers. Array width is the element stride.
struct DebugField { uint32_t owner, id, type, offset, width, flags; };
// Preorder rows. parent=0 denotes a root. id is a declaration ID or a one-based index.
struct Variable { uint32_t id, type, group, width, flags, lo, hi, size, parent; };
static_assert(sizeof(Hello) == 40 && sizeof(Command) == 12 && sizeof(Stop) == 24 && sizeof(Thread) == 16 &&
              sizeof(Frame) == 8 && sizeof(Variable) == 36 && sizeof(DebugField) == 24);
}
