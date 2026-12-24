/// @file reload.hpp
/// @brief Pure comparison of two configurations for a live reload.
#pragma once

#include "pw/config.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace pw {

/// What has to happen to get from the active to a new configuration.
struct ReloadPlan {
    std::vector<ServiceConfig> added;    ///< Services that did not exist before.
    std::vector<ServiceConfig> changed;  ///< New definitions of existing services.
    std::vector<std::string> removed;    ///< Names that are no longer configured.
    std::size_t unchanged{0};            ///< Services that are left alone.
};

/// True if both definitions supervise a process in the same way. `autostart`
/// is ignored because it only matters when a service is first loaded.
[[nodiscard]] bool same_definition(const ServiceConfig& left, const ServiceConfig& right);

/// Compares services by name; the order of sections is irrelevant.
/// @throws ConfigError if a socket setting differs, since running services
/// were given those addresses in their environment.
[[nodiscard]] ReloadPlan plan_reload(const WatchdogConfig& active, const WatchdogConfig& next);

}  // namespace pw
