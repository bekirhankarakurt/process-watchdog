#include "pw/status_export.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace pw {

namespace {

constexpr std::string_view replacement_character = "\xEF\xBF\xBD";

constexpr std::array<ServiceState, 6> all_states{
    ServiceState::Stopped, ServiceState::Running, ServiceState::Stopping,
    ServiceState::Backoff, ServiceState::Exited,  ServiceState::Failed,
};

[[nodiscard]] bool in_range(std::string_view text, std::size_t index, unsigned low, unsigned high) noexcept
{
    if (index >= text.size()) {
        return false;
    }
    const unsigned byte = static_cast<unsigned char>(text[index]);
    return byte >= low && byte <= high;
}

/// Length of the well-formed UTF-8 sequence at the start of @p text, 0 if there is none.
[[nodiscard]] std::size_t utf8_sequence_length(std::string_view text) noexcept
{
    if (in_range(text, 0, 0x00, 0x7F)) {
        return 1;
    }
    if (in_range(text, 0, 0xC2, 0xDF)) {
        return in_range(text, 1, 0x80, 0xBF) ? 2 : 0;
    }
    if (in_range(text, 0, 0xE0, 0xEF)) {
        // Reject overlong encodings (E0) and UTF-16 surrogates (ED).
        const unsigned low = in_range(text, 0, 0xE0, 0xE0) ? 0xA0 : 0x80;
        const unsigned high = in_range(text, 0, 0xED, 0xED) ? 0x9F : 0xBF;
        return in_range(text, 1, low, high) && in_range(text, 2, 0x80, 0xBF) ? 3 : 0;
    }
    if (in_range(text, 0, 0xF0, 0xF4)) {
        // Reject overlong encodings (F0) and code points above U+10FFFF (F4).
        const unsigned low = in_range(text, 0, 0xF0, 0xF0) ? 0x90 : 0x80;
        const unsigned high = in_range(text, 0, 0xF4, 0xF4) ? 0x8F : 0xBF;
        const bool valid = in_range(text, 1, low, high) && in_range(text, 2, 0x80, 0xBF) &&
                           in_range(text, 3, 0x80, 0xBF);
        return valid ? 4 : 0;
    }
    return 0;
}

/// Copies @p text, passing ASCII through @p escape and replacing malformed UTF-8.
template <typename Escape>
[[nodiscard]] std::string escape_with(std::string_view text, const Escape& escape)
{
    std::string result;
    result.reserve(text.size());
    while (!text.empty()) {
        const std::size_t length = utf8_sequence_length(text);
        if (length == 0) {
            result += replacement_character;
        } else if (length == 1) {
            escape(result, text.front());
        } else {
            result += text.substr(0, length);
        }
        text.remove_prefix(std::max<std::size_t>(length, 1));
    }
    return result;
}

[[nodiscard]] std::string json_string(std::string_view text)
{
    return "\"" + escape_json(text) + "\"";
}

[[nodiscard]] std::string json_seconds(const std::optional<Millis>& duration)
{
    return duration ? format_seconds(*duration) : "null";
}

/// Value of the last exit if it ended in the given way.
[[nodiscard]] std::optional<std::string> last_exit_value(const ServiceSnapshot& service, ExitStatus::Kind kind)
{
    if (!service.last_status || service.last_status->kind != kind) {
        return std::nullopt;
    }
    return std::to_string(service.last_status->value);
}

[[nodiscard]] std::string json_service(const ServiceSnapshot& service)
{
    std::string text = "{\"name\":" + json_string(service.name);
    text += ",\"state\":" + json_string(to_string(service.state));
    text += ",\"up\":";
    text += service.pid ? "true" : "false";
    text += ",\"pid\":" + (service.pid ? std::to_string(*service.pid) : "null");
    text += ",\"restarts\":" + std::to_string(service.restarts);
    text += ",\"uptime_seconds\":" + json_seconds(service.uptime);
    text += ",\"heartbeat_age_seconds\":" + json_seconds(service.heartbeat_age);
    text += ",\"next_restart_seconds\":" + json_seconds(service.next_restart);
    text += ",\"policy\":" + json_string(to_string(service.policy));
    text += ",\"last_exit\":" + (service.last_exit ? json_string(*service.last_exit) : "null");
    text += ",\"last_exit_code\":" + last_exit_value(service, ExitStatus::Kind::Exited).value_or("null");
    text += ",\"last_exit_signal\":" + last_exit_value(service, ExitStatus::Kind::Signaled).value_or("null");
    text += ",\"log\":" + json_string(service.log) + "}";
    return text;
}

[[nodiscard]] std::string metric_header(std::string_view name, std::string_view type, std::string_view help)
{
    std::string text = "# HELP ";
    text += name;
    text += " ";
    text += help;
    text += "\n# TYPE ";
    text += name;
    text += " ";
    text += type;
    text += "\n";
    return text;
}

[[nodiscard]] std::string service_label(const ServiceSnapshot& service)
{
    return "service=\"" + escape_label(service.name) + "\"";
}

/// Renders one metric family; @p value_of returns the sample value or empty to skip a service.
template <typename ValueOf>
[[nodiscard]] std::string metric_family(const std::vector<ServiceSnapshot>& services, std::string_view name,
                                        std::string_view type, std::string_view help, const ValueOf& value_of)
{
    std::string samples;
    for (const ServiceSnapshot& service : services) {
        const std::optional<std::string> value = value_of(service);
        if (value) {
            samples += name;
            samples += "{" + service_label(service) + "} " + *value + "\n";
        }
    }
    return samples.empty() ? samples : metric_header(name, type, help) + samples;
}

[[nodiscard]] std::string state_family(const std::vector<ServiceSnapshot>& services)
{
    if (services.empty()) {
        return {};
    }
    constexpr std::string_view name = "pwatchd_service_state";
    std::string text = metric_header(name, "gauge", "Current lifecycle state (1 for the active state, otherwise 0).");
    for (const ServiceSnapshot& service : services) {
        for (const ServiceState state : all_states) {
            text += name;
            text += "{" + service_label(service) + ",state=\"";
            text += to_string(state);
            text += service.state == state ? "\"} 1\n" : "\"} 0\n";
        }
    }
    return text;
}

[[nodiscard]] std::optional<std::string> optional_seconds(const std::optional<Millis>& duration)
{
    if (!duration) {
        return std::nullopt;
    }
    return format_seconds(*duration);
}

}  // namespace

std::optional<ExportFormat> parse_export_format(std::string_view text)
{
    const std::string name = to_lower(text);
    if (name == "json") {
        return ExportFormat::Json;
    }
    if (name == "prometheus") {
        return ExportFormat::Prometheus;
    }
    return std::nullopt;
}

std::string escape_json(std::string_view text)
{
    return escape_with(text, [](std::string& out, char c) {
        constexpr std::string_view digits = "0123456789abcdef";
        const auto code = static_cast<unsigned char>(c);
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (code < 0x20U) {
                out += "\\u00";
                out.push_back(digits[code / 16U]);
                out.push_back(digits[code % 16U]);
            } else {
                out.push_back(c);
            }
            break;
        }
    });
}

std::string escape_label(std::string_view text)
{
    return escape_with(text, [](std::string& out, char c) {
        if (c == '\n') {
            out += "\\n";
            return;
        }
        if (c == '"' || c == '\\') {
            out.push_back('\\');
        }
        out.push_back(c);
    });
}

std::string format_seconds(Millis duration)
{
    const Millis::rep total = std::max<Millis::rep>(duration.count(), 0);
    const std::string fraction = std::to_string(total % 1000);
    return std::to_string(total / 1000) + "." + std::string(3 - fraction.size(), '0') + fraction;
}

std::string render_json(const std::vector<ServiceSnapshot>& services)
{
    std::string text = "{\"services\":[";
    std::string_view separator = "\n";
    for (const ServiceSnapshot& service : services) {
        text += separator;
        text += json_service(service);
        separator = ",\n";
    }
    text += services.empty() ? "]}\n" : "\n]}\n";
    return text;
}

std::string render_prometheus(const std::vector<ServiceSnapshot>& services)
{
    std::string text = metric_header("pwatchd_services", "gauge", "Number of configured services.");
    text += "pwatchd_services " + std::to_string(services.size()) + "\n";
    text += metric_family(services, "pwatchd_service_up", "gauge", "Whether the service process exists (1) or not (0).",
                          [](const ServiceSnapshot& service) -> std::optional<std::string> {
                              return service.pid ? "1" : "0";
                          });
    text += state_family(services);
    text += metric_family(services, "pwatchd_service_pid", "gauge", "Process ID of the running service.",
                          [](const ServiceSnapshot& service) -> std::optional<std::string> {
                              if (!service.pid) {
                                  return std::nullopt;
                              }
                              return std::to_string(*service.pid);
                          });
    text += metric_family(services, "pwatchd_service_restarts_total", "counter",
                          "Automatic restarts since pwatchd started.",
                          [](const ServiceSnapshot& service) -> std::optional<std::string> {
                              return std::to_string(service.restarts);
                          });
    text += metric_family(services, "pwatchd_service_uptime_seconds", "gauge", "Age of the current process.",
                          [](const ServiceSnapshot& service) { return optional_seconds(service.uptime); });
    text += metric_family(services, "pwatchd_service_heartbeat_age_seconds", "gauge",
                          "Time since the last heartbeat of the current process.",
                          [](const ServiceSnapshot& service) { return optional_seconds(service.heartbeat_age); });
    text += metric_family(services, "pwatchd_service_next_restart_seconds", "gauge",
                          "Remaining backoff delay before the next automatic restart.",
                          [](const ServiceSnapshot& service) { return optional_seconds(service.next_restart); });
    text += metric_family(services, "pwatchd_service_last_exit_code", "gauge",
                          "Exit code of the last process, if it exited normally.", [](const ServiceSnapshot& service) {
                              return last_exit_value(service, ExitStatus::Kind::Exited);
                          });
    text += metric_family(services, "pwatchd_service_last_exit_signal", "gauge",
                          "Signal that ended the last process, if it was killed.", [](const ServiceSnapshot& service) {
                              return last_exit_value(service, ExitStatus::Kind::Signaled);
                          });
    return text;
}

std::string render_status(ExportFormat format, const std::vector<ServiceSnapshot>& services)
{
    return format == ExportFormat::Json ? render_json(services) : render_prometheus(services);
}

}  // namespace pw
