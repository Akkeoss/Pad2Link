// A minidump when a Pad2Link program crashes (an unhandled exception, or std::terminate): into
// %LOCALAPPDATA%\Pad2Link\logs as <program>-<date>-<time>.dmp, the five newest kept per program,
// to attach to a problem report. It holds the threads' stacks and state at the crash, not the
// program's whole memory.
#pragma once

namespace pad2link::crash_win {

// Once, at the start of the program; `program` names the files ("pad2link-ui").
void install_crash_dumps(const wchar_t* program);

}  // namespace pad2link::crash_win
