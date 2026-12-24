#pragma once
#include <algorithm>
#include <filesystem>
#include <map>

namespace assets {
namespace fs = std::filesystem;

inline std::string fold(std::string name) {
    for (auto &c : name) {
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
    }

    return name;
}

// Index only directories needing fallback. An empty mapped name marks a
// collision, never a choice based on directory iteration order.
struct Resolver {
    fs::path root;
    using Index = std::map<std::string, fs::path>;
    std::map<fs::path, Index> cache;

    fs::path lookup(const fs::path &dir, const fs::path &part, bool fallback) {
        auto exact = dir / part;
        if (fs::exists(fs::symlink_status(exact))) {
            return exact;
        }

        if (!fallback || !fs::is_directory(dir)) {
            return {};
        }

        auto [it, fresh] = cache.try_emplace(dir);
        auto &index = it->second;
        if (fresh) {
            for (const auto &entry : fs::directory_iterator(dir)) {
                auto path = entry.path();
                auto [slot, unique] = index.emplace(fold(path.filename().string()), path);
                if (!unique) {
                    slot->second.clear();
                }
            }
        }

        auto found = index.find(fold(part.string()));
        if (found == index.end()) {
            return {};
        }

        if (found->second.empty()) {
            throw std::runtime_error("ambiguous asset");
        }

        return found->second;
    }

    fs::path resolve(std::string name, std::initializer_list<const char *> extensions = {
                                           "", ".wav", ".ogg", ".flac"}) {
        std::replace(name.begin(), name.end(), '\\', '/');
        fs::path path(name);
        if (name.contains('\0') || path.is_absolute() ||
            std::ranges::find(path, "..") != path.end() || path.filename().empty() ||
            path.filename() == ".") {
            throw std::runtime_error("unsafe path");
        }

        for (bool fallback : {false, true}) {
            for (auto ext : extensions) {
                auto candidate = path;
                if (*ext) {
                    candidate.replace_extension(ext);
                }

                auto target = root;
                for (auto &part : candidate) {
                    if (part == ".") {
                        continue;
                    }

                    target = lookup(target, part, fallback);
                    if (target.empty()) {
                        break;
                    }

                    target = fs::canonical(target);
                    auto rel = target.lexically_relative(root);
                    if (rel.empty() || *rel.begin() == "..") {
                        throw std::runtime_error("unsafe asset");
                    }
                }

                if (target.empty()) {
                    continue;
                }

                if (!fs::is_regular_file(target)) {
                    throw std::runtime_error("unsafe asset");
                }

                return target;
            }
        }

        return {};
    }
};
} // namespace assets
