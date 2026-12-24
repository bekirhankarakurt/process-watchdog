#include "pw/reload.hpp"
#include "test_support.hpp"

#include <string>
#include <vector>

namespace {

const std::string sockets = "[watchdog]\ncontrol_socket=ctl\nheartbeat_socket=hb\nheartbeat_udp=127.0.0.1:9900\n";

pw::WatchdogConfig parse(const std::string& text)
{
    return pw::parse_config(text, "/srv/app");
}

pw::WatchdogConfig one_service(const std::string& keys)
{
    return parse(sockets + "[service:a]\ncommand=/bin/a\n" + keys);
}

}  // namespace

TEST_CASE(identical_configuration_changes_nothing)
{
    const auto active = one_service("env=A=1\nlimit_core=0\nheartbeat_timeout=1s\n");
    const auto plan = pw::plan_reload(active, active);
    CHECK_EQ(plan.unchanged, 1U);
    CHECK(plan.added.empty() && plan.changed.empty() && plan.removed.empty());
}

TEST_CASE(services_are_matched_by_name)
{
    const auto active = parse("[service:a]\ncommand=a\n[service:b]\ncommand=b\n[service:c]\ncommand=c\n");
    const auto next = parse("[service:d]\ncommand=d\n[service:c]\ncommand=c\n[service:b]\ncommand=b2\n");
    const auto plan = pw::plan_reload(active, next);
    CHECK_EQ(plan.added.size(), 1U);
    CHECK_EQ(plan.added.at(0).name, "d");
    CHECK_EQ(plan.changed.size(), 1U);
    CHECK_EQ(plan.changed.at(0).argv.at(0), "b2");
    CHECK_EQ(plan.removed.size(), 1U);
    CHECK_EQ(plan.removed.at(0), "a");
    CHECK_EQ(plan.unchanged, 1U);
}

TEST_CASE(every_service_key_is_compared)
{
    const auto active = one_service("");
    const std::vector<std::string> variants{
        "working_dir=/tmp",     "env=A=1",          "restart=always",       "backoff_initial=1s",
        "backoff_max=31s",      "backoff_multiplier=3", "max_restarts=6",   "max_restarts=unlimited",
        "stable_after=11s",     "heartbeat_timeout=1s", "heartbeat_grace=1s", "stop_signal=INT",
        "stop_timeout=6s",      "log_file=other.log",   "log_max_size=1K",  "log_max_files=6",
        "log_timestamps=false", "limit_cpu=1s",     "limit_nofile=64",      "limit_as=1G",
        "limit_core=0",         "limit_nproc=9",    "limit_fsize=1M",
    };
    for (const std::string& variant : variants) {
        if (pw::plan_reload(active, one_service(variant + "\n")).changed.size() != 1U) {
            throw pwtest::Failure("change not detected: " + variant);
        }
    }
    CHECK_EQ(pw::plan_reload(one_service("limit_core=0\n"), one_service("limit_core=1\n")).changed.size(), 1U);
}

TEST_CASE(autostart_and_log_level_do_not_restart_services)
{
    const auto next = parse(sockets + "log_level=debug\n[service:a]\ncommand=/bin/a\nautostart=false\n");
    CHECK_EQ(pw::plan_reload(one_service(""), next).unchanged, 1U);
}

TEST_CASE(log_dir_change_affects_default_log_files)
{
    const auto next = parse(sockets + "log_dir=elsewhere\n[service:a]\ncommand=/bin/a\n");
    CHECK_EQ(pw::plan_reload(one_service(""), next).changed.size(), 1U);
}

TEST_CASE(socket_changes_are_rejected)
{
    const auto active = one_service("");
    const std::string service = "[service:a]\ncommand=/bin/a\n";
    const std::string control = "[watchdog]\ncontrol_socket=ctl\n";
    CHECK_THROWS(pw::ConfigError, pw::plan_reload(active, parse(service)));
    CHECK_THROWS(pw::ConfigError,
                 pw::plan_reload(active, parse(control + "heartbeat_udp=127.0.0.1:9900\n" + service)));
    CHECK_THROWS(pw::ConfigError, pw::plan_reload(active, parse(control + "heartbeat_socket=hb\n" + service)));
    CHECK_THROWS(pw::ConfigError, pw::plan_reload(active, parse(control + "heartbeat_socket=hb\n" +
                                                                "heartbeat_udp=127.0.0.1:9901\n" + service)));
}

TEST_MAIN()
