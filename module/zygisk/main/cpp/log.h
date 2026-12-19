#pragma once

namespace zygisk {
struct Api;
}

// Attach the process-wide hook log to the root companion process.  Must be
// called from preAppSpecialize for enabled application processes.  Messages
// are appended to lineage_hide.log in the module root directory and are never
// sent to logcat.  The connection must be released with log_detach() before
// preAppSpecialize returns; Zygisk Next reports modules that keep a
// connectCompanion() fd open past the callback as an FD-leak issue.
void log_attach(zygisk::Api *api);
void log_detach();

// Companion process entry point: receives a connection from log_attach(),
// opens the module log file (using the module directory fd passed over the
// socket when available), and appends everything received to it.
void log_handle_companion(int client_fd);

void log_info(const char *fmt, ...);
void log_error(const char *fmt, ...);
