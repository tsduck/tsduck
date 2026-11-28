//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsFileUtils.h"
#include "tsSysUtils.h"
#include "tsMemory.h"
#include "tsUID.h"
#include "tsErrCodeReport.h"

#if defined(TS_WINDOWS)
    #include "tsBeforeStandardHeaders.h"
    #include <userenv.h>
    #include <memory.h>
    #include <io.h>
    #include <mmsystem.h>  // Memory management
    #include <psapi.h>     // Process API
    #include <comutil.h>   // COM utilities
    #include <shellapi.h>
    #include "tsAfterStandardHeaders.h"
#else
    #include "tsBeforeStandardHeaders.h"
    #include <sys/ioctl.h>
    #include <sys/time.h>
    #include <sys/types.h>
    #include <sys/stat.h>
    #include <unistd.h>
    #include <pwd.h>
    #include "tsAfterStandardHeaders.h"
#endif

// Required link libraries under Windows.
#if defined(TS_WINDOWS) && defined(TS_MSC)
    #pragma comment(lib, "userenv.lib")  // GetUserProfileDirectory
#endif


//----------------------------------------------------------------------------
// Return a "vernacular" version of a file path.
//----------------------------------------------------------------------------

ts::UString ts::VernacularFilePath(const UString& path)
{
    UString vern(path);

#if defined(TS_WINDOWS)
    // With Windows Linux Subsystem, the syntax "/mnt/c/" means "C:\". Currently transform it as "/c/".
    if (vern.length() >= 6 && vern.starts_with(u"/mnt/") && IsAlpha(vern[5]) && (vern.length() == 6 || vern[6] == u'/')) {
        vern.erase(0, 4);
    }

    // With Cygwin, the syntax "/cygdrive/C/" means "C:\". Currently transform it as "/C/".
    if (vern.starts_with(u"/cygdrive/")) {
        vern.erase(0, 9);
    }

    // On Windows, transform "/c/" pattern into "C:\" (typical on Msys).
    if (vern.length() >= 2 && vern[0] == u'/' && IsAlpha(vern[1]) && (vern.length() == 2 || vern[2] == u'/')) {
        vern[0] = ToUpper(vern[1]);
        vern[1] = u':';
        if (vern.length() == 2) {
            vern.append(u'\\');
        }
        else {
            vern[2] = u'\\';
        }
    }

    // Any remaining leading '/' is a UNIX form of absolute path which does not translate to
    // any Windows absolute path. Make it a relative path.
    while (vern.starts_with(u'/')) {
        vern.erase(0, 1);
    }
#endif

    // Normalize path separators.
    for (size_t i = 0; i < vern.length(); ++i) {
        if (vern[i] == u'/' || vern[i] == u'\\') {
            vern[i] = fs::path::preferred_separator;
        }
    }

    return vern;
}


//----------------------------------------------------------------------------
// Check if a file path is absolute (starting at a root of a file system).
//----------------------------------------------------------------------------

bool ts::IsAbsoluteFilePath(const ts::UString& path)
{
#if defined(TS_WINDOWS)
    // Also include UNIX-style absolute paths.
    return path.starts_with(u'/') || path.starts_with(u"\\\\") || (path.length() >= 3 && IsAlpha(path[0]) && path[1] == u':' && path[2] == u'\\');
#else
    return path.starts_with(u'/');
#endif
}


//----------------------------------------------------------------------------
// Cleanup a file path.
//----------------------------------------------------------------------------

ts::UString ts::CleanupFilePath(const UString& path)
{
    // Include a trailing slash for subsequent substitutions.
    UString clean(path);
    clean.append(fs::path::preferred_separator);

    // Patterns to clean.
    const UString parent{fs::path::preferred_separator, u'.', u'.', fs::path::preferred_separator};  //  /../
    const UString current{fs::path::preferred_separator, u'.', fs::path::preferred_separator};       //  /./
    const UString dslash{fs::path::preferred_separator, fs::path::preferred_separator};              //  //
    size_t pos = NPOS;
    size_t up = NPOS;

    // Remove redundant directory forms.
    while ((pos = clean.find(dslash)) != NPOS) {
        clean.erase(pos, 1);
    }
    while ((pos = clean.find(current)) != NPOS) {
        clean.erase(pos, 2);
    }

    // Remove redundant "parent/../".
    while ((pos = clean.find(parent)) != NPOS) {
        if (pos == 0) {
            // Path starting with "/../" -> can be removed.
            clean.erase(0, 3);
        }
        else if ((up = clean.rfind(fs::path::preferred_separator, pos - 1)) == NPOS) {
            // No "/" before "/../" -> the start of the string is the parent.
            clean.erase(0, pos + 4);
        }
        else {
            // Replace "/parent/../" by "/".
            clean.erase(up, pos - up + 3);
        }
    }

    // Remove trailing slashes.
    while (!clean.empty() && clean.back() == fs::path::preferred_separator) {
        clean.pop_back();
    }
    return clean;
}


//----------------------------------------------------------------------------
// Build a safe form of a file path to mitigate file traversal attacks.
//----------------------------------------------------------------------------

ts::UString ts::SafeRelativeFilePath(const UString& path, UChar separator)
{
    UStringList parts;
    path.toSubstituted(u'\\', u'/').split(parts, u'/', true, true);
    for (auto it = parts.begin(); it != parts.end(); ) {
#if defined(TS_WINDOWS)
        it->removeSuffix(u":");
#endif
        if (it->empty() || *it == u"." || *it == u"..") {
            it = parts.erase(it);
        }
        else {
            ++it;
        }
    }
    return UString::Join(parts, separator);
}


//----------------------------------------------------------------------------
// Check if two paths designate the same file.
//----------------------------------------------------------------------------

bool ts::SameFile(const UString& path1, const UString& path2)
{
    return !path1.empty() && !path2.empty() && path1 != u"-" && path2 != u"-" && fs::equivalent(path1, path2, &ErrCodeReport());
}


//----------------------------------------------------------------------------
// Build the absolute form af a file path.
//----------------------------------------------------------------------------

ts::UString ts::AbsoluteFilePath(const UString& path, const UString& base)
{
    // Starting with a local form of the file path.
    UString full(VernacularFilePath(path));

    // If the path is already absolute, nothing to do.
    if (IsAbsoluteFilePath(full)) {
        return CleanupFilePath(full);
    }
    else {
        return CleanupFilePath((base.empty() ? UString(fs::current_path(&ErrCodeReport())) : base) + fs::path::preferred_separator + full);
    }
}


//----------------------------------------------------------------------------
// Build a relative form of a file path, relative to a base directory.
//----------------------------------------------------------------------------

ts::UString ts::RelativeFilePath(const ts::UString &path, const ts::UString &base, ts::CaseSensitivity case_sensitivity, bool portable_slashes)
{
    // Build absolute file path of the target.
    UString target(AbsoluteFilePath(path));

    // Build absolute file path of the base directory, with a trailing path separator.
    UString ref(AbsoluteFilePath(base.empty() ? UString(fs::current_path(&ErrCodeReport())) : base));
    ref.append(fs::path::preferred_separator);

    // See how many leading characters are matching.
    size_t same = target.commonPrefixSize(ref, case_sensitivity);

    // Move backward right after the previous path separator to
    // get the length of the common directory parts
    while (same > 0 && target[same - 1] != fs::path::preferred_separator) {
        --same;
    }

    // If there is zero common character, no relative path is possible.
    // In that case, return the absolute path.
    // Note that this can normally happen on Windows only with paths
    // such as C:\foo\bar and D:\other. On Unix systems, there is at
    // least the root '/' in common.
    if (same > 0) {

        // There is a leading common part, remove it from target.
        target.erase(0, same);

        // For each remaining directory level in reference, insert a "../" in target.
        const UString up{u'.', u'.', fs::path::preferred_separator};
        for (size_t i = same; i < ref.length(); ++i) {
            if (ref[i] == fs::path::preferred_separator) {
                target.insert(0, up);
            }
        }
    }

    // Convert portable slashes.
    if (portable_slashes && fs::path::preferred_separator != u'/') {
        target.substitute(fs::path::preferred_separator, u'/');
    }

    return target;
}


//----------------------------------------------------------------------------
// Find the last path separator in a name (including portable separator).
//----------------------------------------------------------------------------

namespace {
    ts::UString::size_type LastPathSeparator(const ts::UString& path)
    {
#if defined(TS_WINDOWS)
        // Also accept slash as path separator.
        ts::UString::size_type i = path.length();
        while (i > 0) {
            if (path[--i] == u'\\' || path[i] == u'/') {
                return i;
            }
        }
        return ts::NPOS;
#else
        // Only one possibility.
        return path.rfind(fs::path::preferred_separator);
#endif
    }
}


//----------------------------------------------------------------------------
// Return the directory name of a file path.
//----------------------------------------------------------------------------

ts::UString ts::DirectoryName(const UString& path)
{
    UString::size_type sep = LastPathSeparator(path);

    if (sep == NPOS) {
        return u".";               // No '/' in path => current directory
    }
    else if (sep == 0) {
        return path.substr(0, 1);  // '/' at beginning => root
    }
    else {
        return path.substr(0, sep);
    }
}


//----------------------------------------------------------------------------
// Return the base name of a file path.
//----------------------------------------------------------------------------

ts::UString ts::BaseName(const UString& path, const UString& suffix)
{
    const UString::size_type sep = LastPathSeparator(path);
    const UString base(path.substr(sep == NPOS ? 0 : sep + 1));
    const bool suffixFound = !suffix.empty() && base.ends_with(suffix, FILE_SYSTEM_CASE_SENSITVITY);
    return suffixFound ? base.substr(0, base.size() - suffix.size()) : base;
}


//----------------------------------------------------------------------------
// Get the current user's home directory.
//----------------------------------------------------------------------------

fs::path ts::UserHomeDirectory()
{
#if defined(TS_WINDOWS)

    ::HANDLE process = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &process) == 0) {
        throw ts::Exception(u"cannot open current process", ::GetLastError());
    }
    std::array<::WCHAR, 2048> name;
    ::DWORD length = ::DWORD(name.size());
    const ::BOOL status = ::GetUserProfileDirectoryW(process, name.data(), &length);
    [[maybe_unused]] const ::DWORD error = ::GetLastError();
    ::CloseHandle(process);
    if (status == 0) {
        throw ts::Exception(u"error getting user profile directory", ::GetLastError());
    }
    return UString(name, length);

#else

    // By default, start with $HOME.
    fs::path home = GetEnvironment(u"HOME");

    // If HOME is undefined or empty, fallback to getpwuid_r.
    if (home.empty()) {
        // We need a buffer to hold strings which are returned by getpwuid_r.
        // On most operating systems, the required size is sysconf(_SC_GETPW_R_SIZE_MAX).
        const long sys_bufsize = ::sysconf(_SC_GETPW_R_SIZE_MAX);
        // In case of error, sysconf may return -1 or 0, depending on the system.
        // Start with a buffer size of at least 1 kB.
        std::vector<char> buf(size_t(std::max<long>(sys_bufsize, 1024)));
        // Some systems don't return a valid value, or an undersized value. So, we start with it
        // and double the size of the buffer in case of failure. Use a fool-proof limit of 512 kB.
        for (;;) {
            ::passwd pwd {};
            ::passwd* result = nullptr;
            const int status = ::getpwuid_r(::getuid(), &pwd, buf.data(), buf.size(), &result);
            if (status == 0 && result != nullptr && result->pw_dir != nullptr) {
                // Success, all there.
                home = fs::path(result->pw_dir);
                break;
            }
            else if (status != 0 && errno == ERANGE && buf.size() < 512 * 1024) {
                // Documented error for buffer too small. Retry with a larger buffer.
                buf.resize(2 * buf.size());
            }
            else {
                // Other error, no need to retry.
                break;
            }
        }
    }

    return home;

#endif
}


//----------------------------------------------------------------------------
// Return the name of a unique temporary file name.
//----------------------------------------------------------------------------

fs::path ts::TempFile(const UString& suffix)
{
    fs::path name(fs::temp_directory_path());
    name /= UString::Format(u"tstmp-%X%s", UID(), suffix);
    return name;
}


//----------------------------------------------------------------------------
// Get the time of last modification of a file.
//----------------------------------------------------------------------------

ts::Time ts::GetFileModificationTimeUTC(const UString& path)
{
#if defined(TS_WINDOWS)
    ::WIN32_FILE_ATTRIBUTE_DATA info {};
    return ::GetFileAttributesExW(path.wc_str(), ::GetFileExInfoStandard, &info) == 0 ? Time::Epoch : Time::Win32FileTimeToUTC(info.ftLastWriteTime);
#else
    struct stat st {};
    return ::stat(path.toUTF8().c_str(), &st) < 0 ? Time::Epoch : Time::UnixTimeToUTC(st.st_mtime);
#endif
}

ts::Time ts::GetFileModificationTimeLocal(const UString& path)
{
    const Time time(GetFileModificationTimeUTC(path));
    return time == Time::Epoch ? time : time.UTCToLocal();
}


//----------------------------------------------------------------------------
// Set the time of the last modification of a file.
//----------------------------------------------------------------------------

bool ts::SetFileModificationTimeUTC(const UString& path, const Time& time)
{
#if defined(TS_WINDOWS)
    const ::HANDLE h = ::CreateFileW(path.wc_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (!WinHandleValid(h)) {
        return false;
    }
    ::FILETIME ft;
    time.toWin32FileTime(ft);
    const bool success = ::SetFileTime(h, nullptr, &ft, &ft) != 0;
    ::CloseHandle(h);
    return success;
#else
    const cn::microseconds usec = std::max(cn::microseconds::zero(), cn::duration_cast<cn::microseconds>(time - Time::UnixEpoch));
    ::timeval times[2];
    // times[0] specifies the new access time, and times[1] specifies the new modification time.
    times[0].tv_sec = times[1].tv_sec = timeval_sec_t(usec.count() / 1'000'000);
    times[0].tv_usec = times[1].tv_usec = timeval_usec_t(usec.count() % 1'000'000);
    return ::utimes(path.toUTF8().c_str(), times) == 0;
#endif
}

bool ts::SetFileModificationTimeLocal(const UString& path, const Time& time)
{
    return SetFileModificationTimeUTC(path, time == Time::Epoch ? time : time.localToUTC());
}


//----------------------------------------------------------------------------
// Search an executable file.
//----------------------------------------------------------------------------

ts::UString ts::SearchExecutableFile(const UString& file_name, const UString& path_name)
{
    // Don't search if empty.
    if (file_name.empty()) {
        return UString();
    }

    // Adjust file name with the executable suffix.
    UString name(file_name);
    if (!name.ends_with(EXECUTABLE_FILE_SUFFIX, FILE_SYSTEM_CASE_SENSITVITY)) {
        name.append(EXECUTABLE_FILE_SUFFIX);
    }

    // Executable mask at any level.
    const fs::perms exec = fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec;

    // If there is at least one path separator in the middle, there is a directory specified, don't search.
    if (LastPathSeparator(file_name) != NPOS) {
        // If the file does not exist or is not executable, not suitable.
        return fs::exists(name) && (fs::status(name, &ErrCodeReport()).permissions() & exec) != fs::perms::none ? name : UString();
    }

    // Search in the path.
    UStringList dirs;
    GetEnvironmentPath(dirs, path_name);
    for (const auto& dir : dirs) {
        const UString full(dir + fs::path::preferred_separator + name);
        if (fs::exists(full) && (fs::status(full, &ErrCodeReport()).permissions() & exec) != fs::perms::none) {
            return full;
        }
    }

    // Not found.
    return UString();
}


//----------------------------------------------------------------------------
// Get the system-dependent root of installed packages.
//----------------------------------------------------------------------------

const ts::UString& ts::DefaultPackageInstallationRoot()
{
    static const UString path =
#if defined(TS_WINDOWS)
        GetEnvironment(u"TSDUCK");
#elif defined(TS_MAC) && defined(TS_X86_64)
        u"/usr/local";
#elif defined(TS_MAC) && defined(TS_ARM64)
        u"/opt/homebrew";
#elif defined(TS_FREEBSD) || defined(TS_OPENBSD) || defined(TS_DRAGONFLYBSD)
        u"/usr/local";
#elif defined(TS_NETBSD)
        u"/usr/pkg";
#else
        u"/usr";
#endif
    return path;
}


//----------------------------------------------------------------------------
// Search a configuration file.
//----------------------------------------------------------------------------

ts::UString ts::SearchConfigurationFile(const UString& file_name)
{
    if (file_name.empty()) {
        // No file specified, no file found...
        return UString();
    }
    if (fs::exists(file_name)) {
        // The file exists as is, no need to search.
        return file_name;
    }
    if (LastPathSeparator(file_name) != NPOS) {
        // There is a path separator, there is a directory specified and the file does not exist, don't search.
        return UString();
    }

    // At this point, the file name has no directory and is not found in the current directory.
    // Build the list of directories to search. First, start with all directories from $TSPLUGINS_PATH.
    UStringList dir_list;
    GetEnvironmentPathAppend(dir_list, PLUGINS_PATH_ENVIRONMENT_VARIABLE);

    // Then, try in same directory as executable.
    const UString execDir(DirectoryName(ExecutableFile()));
    dir_list.push_back(execDir);

    // On Unix systens, try etc and lib directories.
#if defined(TS_UNIX)
    const UString execParent(DirectoryName(execDir));
    const UString execGrandParent(DirectoryName(execParent));
    dir_list.push_back(execParent + u"/etc/tsduck");
    dir_list.push_back(execGrandParent + u"/etc/tsduck");
    if constexpr (sizeof(void*) == 8) {
        dir_list.push_back(execParent + u"/lib64/tsduck");
    }
    dir_list.push_back(execParent + u"/lib/tsduck");
    dir_list.push_back(execParent + u"/share/tsduck");
    // Try all directories from $LD_LIBRARY_PATH.
    GetEnvironmentPathAppend(dir_list, u"LD_LIBRARY_PATH");
#endif

    // Finally try all directories from $PATH.
    GetEnvironmentPathAppend(dir_list, PATH_ENVIRONMENT_VARIABLE);

    // Add default system locations of the configuration files. This is useful when the
    // application is not a TSDuck one but a third-party application which uses the
    // TSDuck library. In that case, relative paths from the executables are useless.
#if defined(TS_WINDOWS)
    if (!DefaultPackageInstallationRoot().empty()) {
        dir_list.push_back(DefaultPackageInstallationRoot() + u"\\bin");
    }
#else
    dir_list.push_back(DefaultPackageInstallationRoot() + u"/share/tsduck");
#endif

    // Search the file.
    for (const auto& dir : dir_list) {
        const UString path(dir + fs::path::preferred_separator + file_name);
        CERR.debug(u"looking for %s", path);
        if (fs::exists(path)) {
            return path;
        }
    }

    // Not found.
    return UString();
}


//----------------------------------------------------------------------------
// Build the name of a user-specific configuration file.
//----------------------------------------------------------------------------

fs::path ts::UserConfigurationFileName(const UString& file_name, const UString& win_file_name)
{
#if defined(TS_WINDOWS)

    UString root(GetEnvironment(u"APPDATA"));
    if (root.empty()) {
        root = UserHomeDirectory();
    }
    else {
        root.append(u"\\tsduck");
    }
    return root + u"\\" + (win_file_name.empty() ? file_name : win_file_name);

#else

    fs::path file_path = UserHomeDirectory();
    if (!file_path.empty()) {
        file_path /= file_name;
    }
    return file_path;

#endif
}
