#include "pw/atomic_file.hpp"
#include "test_support.hpp"

#include <unistd.h>

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {

/// Temporary directory removed at the end of a test.
class TempDir {
public:
    TempDir()
    {
        std::string pattern = "/tmp/pw-atomic-XXXXXX";
        CHECK(::mkdtemp(pattern.data()) != nullptr);
        path_ = pattern;
    }
    ~TempDir()
    {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    TempDir(TempDir&&) = delete;
    TempDir& operator=(TempDir&&) = delete;

    [[nodiscard]] const fs::path& path() const { return path_; }
    [[nodiscard]] std::ptrdiff_t entries() const
    {
        return std::distance(fs::directory_iterator(path_), fs::directory_iterator());
    }

private:
    fs::path path_;
};

std::string read_file(const fs::path& path)
{
    std::ifstream stream(path);
    std::ostringstream content;
    content << stream.rdbuf();
    return content.str();
}

}  // namespace

TEST_CASE(creates_and_replaces)
{
    const TempDir dir;
    const fs::path target = dir.path() / "status.prom";
    pw::write_file_atomic(target, "first version\n");
    CHECK_EQ(read_file(target), "first version\n");
    pw::write_file_atomic(target, "second\n");
    CHECK_EQ(read_file(target), "second\n");
    CHECK_EQ(dir.entries(), 1);
}

TEST_CASE(missing_directory_throws)
{
    const TempDir dir;
    CHECK_THROWS(std::system_error, pw::write_file_atomic(dir.path() / "missing" / "file", "x"));
    CHECK_EQ(dir.entries(), 0);
}

TEST_CASE(non_regular_targets_are_refused)
{
    const TempDir dir;
    const fs::path directory = dir.path() / "directory";
    const fs::path link = dir.path() / "link";
    fs::create_directory(directory);
    fs::create_symlink("elsewhere", link);
    CHECK_THROWS(std::system_error, pw::write_file_atomic(directory, "x"));
    CHECK_THROWS(std::system_error, pw::write_file_atomic(link, "x"));
    CHECK(fs::is_symlink(link));
    CHECK_EQ(dir.entries(), 2);
}

TEST_MAIN()
