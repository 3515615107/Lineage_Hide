#pragma once

namespace zygisk {
struct Api;
}

// Attach the process-wide hook log to the root companion process.  Must be
// called from preAppSpecialize for enabled application processes.  Messages
// are appended to lineage_hide.log in the module root directory and are never
// sent to logcat.
void log_attach(zygisk::Api *api);

// Companion process entry point: receives a connection from log_attach(),
// opens the module log file (using the module directory fd passed over the
// socket when available), and appends everything received to it.
void log_handle_companion(int client_fd);

void log_info(const char *fmt, ...);
void log_error(const char *fmt, ...);
