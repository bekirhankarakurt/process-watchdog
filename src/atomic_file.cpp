#include "pw/atomic_file.hpp"

#include "pw/fd.hpp"

#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#include <string>
#include <system_error>
#include <utility>

namespace pw {

namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::system_error file_error(int code, const std::string& action, const fs::path& path)
{
    return {code, std::generic_category(), action + " " + path.string()};
}

/// Exclusively created file that is deleted unless it was renamed into place.
class TemporaryFile {
public:
    explicit TemporaryFile(fs::path path)
        : path_(std::move(path)), fd_(::open(path_.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666))
    {
        if (!fd_.valid()) {
            throw file_error(errno, "create", path_);
        }
    }

    ~TemporaryFile()
    {
        if (!renamed_) {
            static_cast<void>(::unlink(path_.c_str()));
        }
    }

    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;
    TemporaryFile(TemporaryFile&&) = delete;
    TemporaryFile& operator=(TemporaryFile&&) = delete;

    void write(std::string_view content)
    {
        while (!content.empty()) {
            const ssize_t written = ::write(fd_.get(), content.data(), content.size());
            if (written < 0) {
                if (errno == EINTR) {
                    continue;
                }
                throw file_error(errno, "write", path_);
            }
            content.remove_prefix(static_cast<std::size_t>(written));
        }
    }

    void rename_to(const fs::path& target)
    {
        if (::close(fd_.release()) != 0) {
            throw file_error(errno, "close", path_);
        }
        fs::rename(path_, target);
        renamed_ = true;
    }

private:
    fs::path path_;
    UniqueFd fd_;
    bool renamed_{false};
};

}  // namespace

void write_file_atomic(const fs::path& path, std::string_view content)
{
    std::error_code error;
    const fs::file_status status = fs::symlink_status(path, error);
    if (fs::exists(status) && !fs::is_regular_file(status)) {
        throw file_error(EINVAL, "not a regular file:", path);
    }
    fs::path temporary = path;
    temporary += ".tmp." + std::to_string(::getpid());
    TemporaryFile file(std::move(temporary));
    file.write(content);
    file.rename_to(path);
}

}  // namespace pw
