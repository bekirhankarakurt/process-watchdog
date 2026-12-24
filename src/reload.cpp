#include "pw/reload.hpp"

#include <algorithm>
#include <optional>
#include <string_view>
#include <tuple>

namespace pw {
namespace {

[[nodiscard]] bool same_restart(const RestartSpec& left, const RestartSpec& right)
{
    const auto key = [](const RestartSpec& spec) {
        return std::tie(spec.policy, spec.backoff.initial, spec.backoff.max, spec.backoff.multiplier,
                        spec.max_restarts, spec.stable_after);
    };
    return key(left) == key(right);
}

[[nodiscard]] bool same_log(const LogSpec& left, const LogSpec& right)
{
    const auto key = [](const LogSpec& spec) {
        return std::tie(spec.file, spec.max_bytes, spec.max_files, spec.timestamps);
    };
    return key(left) == key(right);
}

[[nodiscard]] bool same_limits(const std::vector<ResourceLimit>& left, const std::vector<ResourceLimit>& right)
{
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                      [](const ResourceLimit& a, const ResourceLimit& b) {
                          return a.kind == b.kind && a.value == b.value;
                      });
}

[[nodiscard]] bool same_endpoint(const std::optional<UdpEndpoint>& left, const std::optional<UdpEndpoint>& right)
{
    if (!left || !right) {
        return left.has_value() == right.has_value();
    }
    return left->host == right->host && left->port == right->port;
}

void require_same(bool same, std::string_view key)
{
    if (!same) {
        throw ConfigError(0, std::string(key) + " cannot change while pwatchd is running (restart pwatchd)");
    }
}

[[nodiscard]] const ServiceConfig* find_service(const std::vector<ServiceConfig>& services, std::string_view name)
{
    const auto it = std::find_if(services.begin(), services.end(),
                                 [name](const ServiceConfig& service) { return service.name == name; });
    return it == services.end() ? nullptr : &*it;
}

}  // namespace

bool same_definition(const ServiceConfig& left, const ServiceConfig& right)
{
    const auto key = [](const ServiceConfig& service) {
        return std::tie(service.name, service.argv, service.working_dir, service.env, service.heartbeat.timeout,
                        service.heartbeat.grace, service.stop_signal, service.stop_timeout);
    };
    return key(left) == key(right) && same_restart(left.restart, right.restart) &&
           same_limits(left.limits, right.limits) && same_log(left.log, right.log);
}

ReloadPlan plan_reload(const WatchdogConfig& active, const WatchdogConfig& next)
{
    require_same(active.control_socket == next.control_socket, "control_socket");
    require_same(active.heartbeat_socket == next.heartbeat_socket, "heartbeat_socket");
    require_same(same_endpoint(active.heartbeat_udp, next.heartbeat_udp), "heartbeat_udp");

    ReloadPlan plan;
    for (const ServiceConfig& service : next.services) {
        const ServiceConfig* const current = find_service(active.services, service.name);
        if (current == nullptr) {
            plan.added.push_back(service);
        } else if (same_definition(*current, service)) {
            ++plan.unchanged;
        } else {
            plan.changed.push_back(service);
        }
    }
    for (const ServiceConfig& service : active.services) {
        if (find_service(next.services, service.name) == nullptr) {
            plan.removed.push_back(service.name);
        }
    }
    return plan;
}

}  // namespace pw
