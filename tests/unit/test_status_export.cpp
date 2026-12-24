#include "pw/status_export.hpp"
#include "test_support.hpp"

#include <csignal>
#include <string>
#include <vector>

namespace {

std::size_t count_of(const std::string& text, const std::string& needle)
{
    std::size_t count = 0;
    for (std::size_t pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + needle.size())) {
        ++count;
    }
    return count;
}

bool contains(const std::string& text, const std::string& needle)
{
    return text.find(needle) != std::string::npos;
}

pw::ServiceSnapshot running_service()
{
    pw::ServiceSnapshot service;
    service.name = "api";
    service.state = pw::ServiceState::Running;
    service.pid = 4242;
    service.restarts = 2;
    service.uptime = pw::Millis{61005};
    service.heartbeat_age = pw::Millis{250};
    service.last_exit = "signal 11 (SIGSEGV)";
    service.last_status = pw::ExitStatus{pw::ExitStatus::Kind::Signaled, SIGSEGV};
    service.log = "/var/log/api.log";
    return service;
}

pw::ServiceSnapshot stopped_service()
{
    pw::ServiceSnapshot service;
    service.name = "idle";
    service.policy = pw::RestartPolicy::Never;
    service.log = "idle.log";
    return service;
}

pw::ServiceSnapshot failed_service()
{
    pw::ServiceSnapshot service;
    service.name = "crashy";
    service.state = pw::ServiceState::Failed;
    service.restarts = 5;
    service.last_exit = "exit 3";
    service.last_status = pw::ExitStatus{pw::ExitStatus::Kind::Exited, 3};
    service.log = "crashy.log";
    return service;
}

}  // namespace

TEST_CASE(formats_are_parsed)
{
    CHECK(pw::parse_export_format("json") == pw::ExportFormat::Json);
    CHECK(pw::parse_export_format("Prometheus") == pw::ExportFormat::Prometheus);
    CHECK(!pw::parse_export_format(""));
    CHECK(!pw::parse_export_format("xml"));
}

TEST_CASE(json_strings_are_escaped)
{
    CHECK_EQ(pw::escape_json("plain /path"), "plain /path");
    CHECK_EQ(pw::escape_json("a\"b\\c"), "a\\\"b\\\\c");
    CHECK_EQ(pw::escape_json("\n\r\t"), "\\n\\r\\t");
    CHECK_EQ(pw::escape_json(std::string("\x01\x1f\0", 3)), "\\u0001\\u001f\\u0000");
}

TEST_CASE(labels_are_escaped)
{
    CHECK_EQ(pw::escape_label("api-1.x"), "api-1.x");
    CHECK_EQ(pw::escape_label("a\"b\\c\nd"), "a\\\"b\\\\c\\nd");
    CHECK_EQ(pw::escape_label("tab\tkept"), "tab\tkept");
}

TEST_CASE(utf8_is_validated)
{
    const std::string bad = "\xEF\xBF\xBD";
    const std::string valid = "\xC3\xBC\xE2\x82\xAC\xF0\x9F\x90\x95";
    CHECK_EQ(pw::escape_json(valid), valid);
    CHECK_EQ(pw::escape_label(valid), valid);
    CHECK_EQ(pw::escape_json("a\xFF"), "a" + bad);
    CHECK_EQ(pw::escape_label("\xC3"), bad);
    CHECK_EQ(pw::escape_json("\xC3\""), bad + "\\\"");
    CHECK_EQ(pw::escape_json("\xC0\xAF"), bad + bad);
    CHECK_EQ(pw::escape_json("\xED\xA0\x80"), bad + bad + bad);
    CHECK_EQ(pw::escape_json("\xF4\x90\x80\x80"), bad + bad + bad + bad);
}

TEST_CASE(seconds_are_fixed_point)
{
    CHECK_EQ(pw::format_seconds(pw::Millis{0}), "0.000");
    CHECK_EQ(pw::format_seconds(pw::Millis{7}), "0.007");
    CHECK_EQ(pw::format_seconds(pw::Millis{12045}), "12.045");
    CHECK_EQ(pw::format_seconds(pw::Millis{1234567890}), "1234567.890");
    CHECK_EQ(pw::format_seconds(pw::Millis{-5}), "0.000");
}

TEST_CASE(json_without_services)
{
    CHECK_EQ(pw::render_json({}), "{\"services\":[]}\n");
}

TEST_CASE(json_describes_each_service)
{
    const std::string expected =
        "{\"services\":[\n"
        "{\"name\":\"api\",\"state\":\"running\",\"up\":true,\"pid\":4242,\"restarts\":2,"
        "\"uptime_seconds\":61.005,\"heartbeat_age_seconds\":0.250,\"next_restart_seconds\":null,"
        "\"policy\":\"on-failure\",\"last_exit\":\"signal 11 (SIGSEGV)\",\"last_exit_code\":null,"
        "\"last_exit_signal\":11,\"log\":\"/var/log/api.log\"},\n"
        "{\"name\":\"idle\",\"state\":\"stopped\",\"up\":false,\"pid\":null,\"restarts\":0,"
        "\"uptime_seconds\":null,\"heartbeat_age_seconds\":null,\"next_restart_seconds\":null,"
        "\"policy\":\"never\",\"last_exit\":null,\"last_exit_code\":null,"
        "\"last_exit_signal\":null,\"log\":\"idle.log\"},\n"
        "{\"name\":\"crashy\",\"state\":\"failed\",\"up\":false,\"pid\":null,\"restarts\":5,"
        "\"uptime_seconds\":null,\"heartbeat_age_seconds\":null,\"next_restart_seconds\":null,"
        "\"policy\":\"on-failure\",\"last_exit\":\"exit 3\",\"last_exit_code\":3,"
        "\"last_exit_signal\":null,\"log\":\"crashy.log\"}\n"
        "]}\n";
    CHECK_EQ(pw::render_json({running_service(), stopped_service(), failed_service()}), expected);
}

TEST_CASE(json_escapes_values)
{
    pw::ServiceSnapshot service = stopped_service();
    service.last_exit = "exec 'a\"b': No such file";
    service.log = "dir\\x\n.log";
    const std::string text = pw::render_json({service});
    CHECK(contains(text, "\"last_exit\":\"exec 'a\\\"b': No such file\""));
    CHECK(contains(text, "\"log\":\"dir\\\\x\\n.log\""));
}

TEST_CASE(prometheus_without_services)
{
    CHECK_EQ(pw::render_prometheus({}),
             "# HELP pwatchd_services Number of configured services.\n"
             "# TYPE pwatchd_services gauge\n"
             "pwatchd_services 0\n");
}

TEST_CASE(prometheus_samples)
{
    const std::string text = pw::render_prometheus({running_service(), stopped_service(), failed_service()});
    CHECK(contains(text, "\npwatchd_services 3\n"));
    CHECK(contains(text, "\npwatchd_service_up{service=\"api\"} 1\n"));
    CHECK(contains(text, "\npwatchd_service_up{service=\"idle\"} 0\n"));
    CHECK(contains(text, "\npwatchd_service_up{service=\"crashy\"} 0\n"));
    CHECK(contains(text, "\npwatchd_service_state{service=\"crashy\",state=\"failed\"} 1\n"));
    CHECK(contains(text, "\npwatchd_service_state{service=\"crashy\",state=\"running\"} 0\n"));
    CHECK(contains(text, "\npwatchd_service_pid{service=\"api\"} 4242\n"));
    CHECK(contains(text, "\npwatchd_service_restarts_total{service=\"crashy\"} 5\n"));
    CHECK(contains(text, "\npwatchd_service_uptime_seconds{service=\"api\"} 61.005\n"));
    CHECK(contains(text, "\npwatchd_service_heartbeat_age_seconds{service=\"api\"} 0.250\n"));
    CHECK(contains(text, "\npwatchd_service_last_exit_code{service=\"crashy\"} 3\n"));
    CHECK(contains(text, "\npwatchd_service_last_exit_signal{service=\"api\"} 11\n"));

    // Every service has exactly one active state; absent values produce no sample.
    CHECK_EQ(count_of(text, "\npwatchd_service_state{"), 18U);
    CHECK_EQ(count_of(text, "\"} 1\n"), 4U);
    CHECK_EQ(count_of(text, "\npwatchd_service_pid{"), 1U);
    CHECK_EQ(count_of(text, "\npwatchd_service_uptime_seconds{"), 1U);
    CHECK_EQ(count_of(text, "\npwatchd_service_last_exit_code{"), 1U);
}

TEST_CASE(prometheus_headers_appear_once)
{
    pw::ServiceSnapshot waiting = failed_service();
    waiting.state = pw::ServiceState::Backoff;
    waiting.next_restart = pw::Millis{1500};
    const std::string text = pw::render_prometheus({running_service(), waiting});
    const std::vector<std::string> names{
        "pwatchd_services",
        "pwatchd_service_up",
        "pwatchd_service_state",
        "pwatchd_service_pid",
        "pwatchd_service_restarts_total",
        "pwatchd_service_uptime_seconds",
        "pwatchd_service_heartbeat_age_seconds",
        "pwatchd_service_next_restart_seconds",
        "pwatchd_service_last_exit_code",
        "pwatchd_service_last_exit_signal",
    };
    for (const std::string& name : names) {
        CHECK_EQ(count_of(text, "# HELP " + name + " "), 1U);
        CHECK_EQ(count_of(text, "# TYPE " + name + " "), 1U);
    }
    CHECK_EQ(count_of(text, "# TYPE "), names.size());
    CHECK(contains(text, "# TYPE pwatchd_service_restarts_total counter\n"));
    CHECK(contains(text, "\npwatchd_service_next_restart_seconds{service=\"crashy\"} 1.500\n"));

    const std::string idle = pw::render_prometheus({stopped_service()});
    CHECK(!contains(idle, "pwatchd_service_pid"));
    CHECK(!contains(idle, "pwatchd_service_last_exit"));
}

TEST_CASE(prometheus_escapes_labels)
{
    pw::ServiceSnapshot service = stopped_service();
    service.name = "a\"b\\c\nd";
    CHECK(contains(pw::render_prometheus({service}), "pwatchd_service_up{service=\"a\\\"b\\\\c\\nd\"} 0\n"));
}

TEST_CASE(render_selects_format)
{
    CHECK_EQ(pw::render_status(pw::ExportFormat::Json, {}), pw::render_json({}));
    CHECK_EQ(pw::render_status(pw::ExportFormat::Prometheus, {}), pw::render_prometheus({}));
}

TEST_MAIN()
