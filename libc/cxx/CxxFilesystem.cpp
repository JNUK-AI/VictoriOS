#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace {

/// @brief Store POSIX error code inside optional `std::error_code`.
/// @param ec Optional destination error code pointer.
/// @param code POSIX error integer (`0` clears `ec`).
/// @satisfies VICTORIOS-CXXABI-005-03
void setErrorCode(std::error_code* ec, int code) noexcept
{
    if (ec == nullptr)
        return;
    if (code == 0)
        ec->clear();
    else
        ec->assign(code, std::system_category());
}

/// @brief Convert POSIX `st_mode` bits into `std::filesystem::file_type`.
/// @param mode Raw mode word from `stat(2)`.
/// @return Matching `file_type` enumerator.
/// @satisfies VICTORIOS-CXXABI-005-03
std::filesystem::file_type modeToFileType(mode_t mode) noexcept
{
    if (S_ISREG(mode))
        return std::filesystem::file_type::regular;
    if (S_ISDIR(mode))
        return std::filesystem::file_type::directory;
    if (S_ISLNK(mode))
        return std::filesystem::file_type::symlink;
    if (S_ISCHR(mode))
        return std::filesystem::file_type::character;
    if (S_ISBLK(mode))
        return std::filesystem::file_type::block;
    if (S_ISFIFO(mode))
        return std::filesystem::file_type::fifo;
    if (S_ISSOCK(mode))
        return std::filesystem::file_type::socket;
    return std::filesystem::file_type::unknown;
}

/// @brief Return true when every character in `text` is `'/'`.
/// @param text Non-empty path view.
/// @return True when all bytes are root slashes.
/// @satisfies VICTORIOS-CXXABI-005-03
bool isAllSlashes(std::string_view text) noexcept
{
    for (const char ch : text) {
        if (ch != '/')
            return false;
    }
    return true;
}

/// @brief Strip trailing slashes while preserving a single leading root slash.
/// @param text Input path view.
/// @return Trimmed path view.
/// @satisfies VICTORIOS-CXXABI-005-03
std::string_view stripTrailingSlashes(std::string_view text) noexcept
{
    std::size_t end = text.size();
    while ((end > 1U) && (text[end - 1U] == '/'))
        --end;
    return text.substr(0U, end);
}

/// @brief Split a path string into non-empty components skipping `"."` and resolving `".."`.
/// @param input Source path text.
/// @param isAbs True when `input` begins with `'/'`.
/// @param out Normalised component list.
/// @satisfies VICTORIOS-CXXABI-005-03
void normaliseComponents(std::string_view input, bool isAbs, std::vector<std::string_view>& out)
{
    std::size_t pos = 0U;
    while (pos < input.size()) {
        while ((pos < input.size()) && (input[pos] == '/'))
            ++pos;
        if (pos >= input.size())
            break;
        const std::size_t start = pos;
        while ((pos < input.size()) && (input[pos] != '/'))
            ++pos;
        const std::string_view part = input.substr(start, pos - start);
        if (part == ".")
            continue;
        if (part == "..") {
            if (!out.empty() && (out.back() != ".."))
                out.pop_back();
            else if (!isAbs)
                out.push_back(part);
            continue;
        }
        out.push_back(part);
    }
}

/// @brief Check whether `pathStr` refers to an existing directory via `stat(2)`.
/// @param pathStr Null-terminated path buffer.
/// @return True when target exists and is a directory.
/// @satisfies VICTORIOS-CXXABI-005-03
bool isExistingDir(const char* pathStr) noexcept
{
    struct stat st {};
    return (::stat(pathStr, &st) == 0) && S_ISDIR(st.st_mode);
}

/// @brief Query file metadata via `stat(2)` or `lstat(2)` and map missing entries cleanly.
/// @param pathStr Null-terminated path buffer.
/// @param followSymlinks True to follow trailing symlinks via `stat(2)`.
/// @param ec Optional output error code.
/// @return `file_status` record describing the path.
/// @satisfies VICTORIOS-CXXABI-005-03
std::filesystem::file_status queryPathStatus(const char* pathStr, bool followSymlinks, std::error_code* ec) noexcept
{
    struct stat st {};
    const int rc = followSymlinks ? ::stat(pathStr, &st) : ::lstat(pathStr, &st);
    if (rc != 0) {
        const int err = errno;
        if ((err == ENOENT) || (err == ENOTDIR)) {
            setErrorCode(ec, 0);
            return std::filesystem::file_status(std::filesystem::file_type::not_found);
        }
        setErrorCode(ec, err != 0 ? err : EIO);
        return std::filesystem::file_status(std::filesystem::file_type::none);
    }
    setErrorCode(ec, 0);
    const auto ftype = modeToFileType(st.st_mode);
    const auto perm  = static_cast<std::filesystem::perms>(st.st_mode & 07777U);
    return std::filesystem::file_status(ftype, perm);
}

} // namespace

/// @cond LIBCXX_IMPL
_LIBCPP_BEGIN_NAMESPACE_FILESYSTEM

// Return final path component view as a string view.
// @return Filename path view.
// @satisfies VICTORIOS-CXXABI-005-03
path::__string_view path::__filename() const
{
    const std::string_view view(__pn_);
    if (view.empty() || (view.back() == '/'))
        return {};
    const std::size_t slash = view.rfind('/');
    if (slash == std::string_view::npos)
        return view;
    return view.substr(slash + 1U);
}

// Return root directory path view as a string view.
// @return Root slash view when absolute, or empty view otherwise.
// @satisfies VICTORIOS-CXXABI-005-03
path::__string_view path::__root_directory() const
{
    const std::string_view view(__pn_);
    if (!view.empty() && (view[0] == '/'))
        return view.substr(0U, 1U);
    return {};
}

// Return parent directory path view as a string view.
// @return Parent path view.
// @satisfies VICTORIOS-CXXABI-005-03
path::__string_view path::__parent_path() const
{
    const std::string_view view(__pn_);
    if (view.empty())
        return {};
    if (isAllSlashes(view))
        return view.substr(0U, 1U);
    if (view.back() == '/')
        return stripTrailingSlashes(view);
    const std::size_t slash = view.rfind('/');
    if (slash == std::string_view::npos)
        return {};
    const std::string_view prefix = view.substr(0U, slash);
    if (prefix.empty() || isAllSlashes(prefix))
        return view.substr(0U, 1U);
    return stripTrailingSlashes(prefix);
}

// Produce lexically normalised path resolving "." and "..".
// @return Normalised path object.
// @satisfies VICTORIOS-CXXABI-005-03
path path::lexically_normal() const
{
    const std::string_view view(__pn_);
    if (view.empty())
        return path();
    const bool isAbs = (view[0] == '/');
    std::vector<std::string_view> parts;
    normaliseComponents(view, isAbs, parts);
    std::string result = isAbs ? "/" : "";
    for (std::size_t i = 0U; i < parts.size(); ++i) {
        if ((i > 0U) && (result.back() != '/'))
            result.push_back('/');
        result.append(parts[i]);
    }
    if (result.empty())
        return path(".");
    return path(result);
}

/// @brief Query current working directory via `getcwd(3)`.
/// @param ec Optional output error code.
/// @return Working directory path, or empty path on failure.
/// @satisfies VICTORIOS-CXXABI-005-03
path __current_path(error_code* ec)
{
    char buf[PATH_MAX] {};
    if (::getcwd(buf, sizeof(buf)) == nullptr) {
        setErrorCode(ec, errno != 0 ? errno : EIO);
        return path();
    }
    setErrorCode(ec, 0);
    return path(buf);
}

/// @brief Query file metadata via `stat(2)` mapping missing entries cleanly.
/// @param p Target filesystem path.
/// @param ec Optional output error code.
/// @return `file_status` record describing the path.
/// @satisfies VICTORIOS-CXXABI-005-03
file_status __status(const path& p, error_code* ec)
{
    return queryPathStatus(p.c_str(), true, ec);
}

/// @brief Query file metadata via `lstat(2)` without following trailing symlinks.
/// @param p Target filesystem path.
/// @param ec Optional output error code.
/// @return `file_status` record describing the path.
/// @satisfies VICTORIOS-CXXABI-005-03
file_status __symlink_status(const path& p, error_code* ec)
{
    return queryPathStatus(p.c_str(), false, ec);
}

/// @brief Resolve existing prefix via `realpath(3)` and normalise missing suffix.
/// @param p Input filesystem path.
/// @param ec Optional output error code.
/// @return Weakly canonical path.
/// @satisfies VICTORIOS-CXXABI-005-03
path __weakly_canonical(const path& p, error_code* ec)
{
    setErrorCode(ec, 0);
    if (p.empty())
        return path();
    char resolved[PATH_MAX] {};
    if (::realpath(p.c_str(), resolved) != nullptr)
        return path(resolved);
    const std::string_view raw = p.native();
    std::string prefix(raw);
    std::vector<std::string> tail;
    while (!prefix.empty() && (prefix != "/")) {
        const path cur(prefix);
        const path name              = cur.filename();
        const std::string nextPrefix = cur.parent_path().string();
        if (nextPrefix == prefix)
            break;
        prefix = nextPrefix;
        if (!name.empty())
            tail.push_back(name.string());
        if (!prefix.empty() && (::realpath(prefix.c_str(), resolved) != nullptr)) {
            path out(resolved);
            for (std::size_t i = tail.size(); i > 0U; --i)
                out /= tail[i - 1U];
            return out.lexically_normal();
        }
    }
    return p.lexically_normal();
}

/// @brief Create directory `p` and any missing parent directories iteratively.
/// @param p Target directory path.
/// @param ec Optional output error code.
/// @return True when at least one directory was created.
/// @satisfies VICTORIOS-CXXABI-005-03
bool __create_directories(const path& p, error_code* ec)
{
    setErrorCode(ec, 0);
    const std::string_view raw = p.native();
    if (raw.empty())
        return false;
    if (isExistingDir(p.c_str()))
        return false;
    std::string accum;
    bool created    = false;
    std::size_t pos = 0U;
    if (raw[0] == '/') {
        accum.push_back('/');
        pos = 1U;
    }
    while (pos < raw.size()) {
        while ((pos < raw.size()) && (raw[pos] == '/'))
            ++pos;
        if (pos >= raw.size())
            break;
        const std::size_t next = raw.find('/', pos);
        const std::size_t end  = next == std::string_view::npos ? raw.size() : next;
        if (!accum.empty() && (accum.back() != '/'))
            accum.push_back('/');
        accum.append(raw.substr(pos, end - pos));
        pos = end;
        if (::mkdir(accum.c_str(), 0777) == 0) {
            created = true;
        } else if ((errno != EEXIST) || !isExistingDir(accum.c_str())) {
            setErrorCode(ec, errno != 0 ? errno : EIO);
            return false;
        }
    }
    return created;
}

_LIBCPP_END_NAMESPACE_FILESYSTEM
/// @endcond
