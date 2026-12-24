/// @file status_export.hpp
/// @brief Machine-readable service status: JSON and Prometheus text format.
///
/// Rendering is pure: the supervisor fills one ServiceSnapshot per service and
/// the functions here turn them into text without touching processes or clocks.
#pragma once

#include "pw/process.hpp"
#include "pw/restart.hpp"
#include "pw/supervisor.hpp"
#include "pw/util.hpp"

#include <sys/types.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pw {

/// Output formats of the `export` request.
enum class ExportFormat { Json, Prometheus };

/// Parses `json` or `prometheus` (case-insensitive).
[[nodiscard]] std::optional<ExportFormat> parse_export_format(std::string_view text);

/// State of one service at a single point in time.
struct ServiceSnapshot {
    std::string name;
    ServiceState state{ServiceState::Stopped};
    /// Set while a process exists (running or stopping).
    std::optional<pid_t> pid;
    /// Automatic restarts since pwatchd started.
    unsigned restarts{0};
    std::optional<Millis> uptime;
    /// Time since the last heartbeat of the current process, if any arrived.
    std::optional<Millis> heartbeat_age;
    /// Remaining backoff delay before the next automatic restart.
    std::optional<Millis> next_restart;
    RestartPolicy policy{RestartPolicy::OnFailure};
    /// Human-readable description of the last exit or spawn error.
    std::optional<std::string> last_exit;
    /// How the last process ended; empty before the first exit and after a spawn error.
    std::optional<ExitStatus> last_status;
    /// Path of the captured output.
    std::string log;
};

/// Escapes @p text for use inside a JSON string literal (without the quotes).
/// Bytes that are not valid UTF-8 become U+FFFD.
[[nodiscard]] std::string escape_json(std::string_view text);

/// Escapes @p text for use inside a quoted Prometheus label value.
/// Bytes that are not valid UTF-8 become U+FFFD.
[[nodiscard]] std::string escape_label(std::string_view text);

/// Formats a duration as decimal seconds with millisecond precision, e.g. `12.345`.
/// Independent of the locale; negative durations are clamped to zero.
[[nodiscard]] std::string format_seconds(Millis duration);

/// Renders `{"services":[...]}` with one service object per line, newline-terminated.
[[nodiscard]] std::string render_json(const std::vector<ServiceSnapshot>& services);

/// Renders the Prometheus text exposition format (version 0.0.4).
/// Metrics without any sample are omitted, including their HELP and TYPE lines.
[[nodiscard]] std::string render_prometheus(const std::vector<ServiceSnapshot>& services);

/// Renders @p services in the requested format.
[[nodiscard]] std::string render_status(ExportFormat format, const std::vector<ServiceSnapshot>& services);

}  // namespace pw
