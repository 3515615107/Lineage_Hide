#pragma once

namespace zygisk {
struct Api;
}

// Attach the process-wide hook log to the root companion process.  Must be
// called from preAppSpecialize for enabled application processes.  Messages
// are forwarded to the root companion and emitted through Android logcat with
// tag "lineage_hide" (no module-root log file is written).  Ordinary apps
// cannot read log entries emitted by the root companion UID.  The connection
// must be released with log_detach() before preAppSpecialize returns; Zygisk
// Next reports modules that keep a connectCompanion() fd open past the
// callback as an FD-leak issue.
void log_attach(zygisk::Api *api);
void log_detach();

// Tells the companion that the module runs in this child zygote; see zygisk_record.h.
// Uses the connection of log_attach().
void log_report_child_zygote();

// Companion process entry point: receives formatted log lines from
// log_attach() and forwards them to Android logcat.
void log_handle_companion(int client_fd);

void log_info(const char *fmt, ...);
void log_error(const char *fmt, ...);
