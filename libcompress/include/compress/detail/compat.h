#pragma once

#include <algorithm>
#include <filesystem>
#include <string>

#ifndef _WIN32
#include <cerrno>
#include <cstdio>
#define fopen_s(pfp, path, mode) ((*(pfp) = fopen(path, mode)) == nullptr ? errno : 0)
#endif

namespace fs = std::filesystem;

inline bool is_path_within(const fs::path& base_dir, const fs::path& candidate) {
    std::error_code ec;
    auto base = fs::weakly_canonical(base_dir, ec);
    if (ec) return false;
    auto norm = fs::weakly_canonical(candidate, ec);
    if (ec) return false;
    auto rel = norm.lexically_relative(base);
    if (rel.empty() || rel == ".") return false;
    if (rel.is_absolute()) return false;
    if (*rel.begin() == "..") return false;
    return true;
}

inline bool safe_extract_path(const fs::path& out_dir, const fs::path& entry_path,
                               fs::path& result) {
    if (entry_path.empty() || entry_path.is_absolute() || entry_path.has_root_path()) {
        return false;
    }
    result = out_dir / entry_path;
    return is_path_within(out_dir, result);
}

inline bool safe_symlink_target(const fs::path& out_dir, const fs::path& link_path,
                                const fs::path& target) {
    if (target.empty() || target.is_absolute() || target.has_root_path()) {
        return false;
    }
    std::error_code ec;
    auto base = fs::weakly_canonical(out_dir, ec);
    if (ec) return false;
    auto resolved = fs::weakly_canonical(link_path.parent_path() / target, ec);
    if (ec) return false;
    auto rel = resolved.lexically_relative(base);
    if (rel.empty() || rel.is_absolute() || *rel.begin() == "..") return false;
    return true;
}

inline fs::path clean_dir_path(const fs::path& dir) {
    std::string s = dir.string();
    while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
        s.pop_back();
    }
    return fs::path(s);
}

inline std::string safe_entry_name(const char* name) {
    if (!name || !*name) return "";
    std::string safe = name;
    std::replace(safe.begin(), safe.end(), '\\', '/');
    return safe;
}
