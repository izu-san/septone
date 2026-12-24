#pragma once
#include "failure.hpp"
#include <chrono>
#include <map>
#include <memory>
#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>
#include <spa/utils/json.h>
#include <stdexcept>
#include <string>

namespace audio {
using Sinks = std::map<std::string, std::string>;

// Registry and optional default metadata round trips on a private control loop.
// Empty serial means ambiguous.
inline Sinks discover(std::string *preferred = nullptr) {
    struct Init {
        Init() {
            pw_init(nullptr, nullptr);
        }

        ~Init() {
            pw_deinit();
        }
    } init;

    struct Scan {
        Sinks names;
        uint32_t metadata = SPA_ID_INVALID;
        char target[1024]{};
        int seq{};
        bool done{}, error{};
    } scan;

    static const pw_registry_events nodes{
        .version = PW_VERSION_REGISTRY_EVENTS,
        .global = [](void *data, uint32_t id, uint32_t, const char *type, uint32_t,
                     const spa_dict *props) {
            if (props && !strcmp(type, PW_TYPE_INTERFACE_Metadata)) {
                auto name = spa_dict_lookup(props, PW_KEY_METADATA_NAME);
                if (name && !strcmp(name, "default")) {
                    static_cast<Scan *>(data)->metadata = id;
                }
            }

            if (!props || strcmp(type, PW_TYPE_INTERFACE_Node)) {
                return;
            }

            auto get = [&](const char *k) { return spa_dict_lookup(props, k); };
            auto cls = get(PW_KEY_MEDIA_CLASS), name = get(PW_KEY_NODE_NAME),
                 serial = get(PW_KEY_OBJECT_SERIAL);
            if (!cls || strcmp(cls, "Audio/Sink") || !name || !*name || !serial) {
                return;
            }

            auto &s = *static_cast<Scan *>(data);
            try {
                auto [it, ok] = s.names.emplace(name, serial);
                if (!ok) {
                    it->second.clear();
                }
            } catch (...) {
                s.error = true;
            }
        }};
    static const pw_core_events events{.version = PW_VERSION_CORE_EVENTS,
                                       .done = [](void *d, uint32_t id, int seq) {
                                           auto &s = *static_cast<Scan *>(d);
                                           if (id == PW_ID_CORE && seq == s.seq) {
                                               s.done = true;
                                           }
                                       }};
    spa_hook listener{}, globals{};
    auto check = [](auto p) {
        if (!p) {
            throw failure::Error(failure::Kind::AudioOutput, "PipeWire unavailable");
        }

        return p;
    };
    std::unique_ptr<pw_loop, decltype(&pw_loop_destroy)> loop(check(pw_loop_new(nullptr)),
                                                              pw_loop_destroy);
    std::unique_ptr<pw_context, decltype(&pw_context_destroy)> context(
        check(pw_context_new(loop.get(), nullptr, 0)), pw_context_destroy);
    std::unique_ptr<pw_core, decltype(&pw_core_disconnect)> core(
        check(pw_context_connect(context.get(), nullptr, 0)), pw_core_disconnect);
    pw_core_add_listener(core.get(), &listener, &events, &scan);
    auto destroy = [](pw_registry *r) { pw_proxy_destroy(reinterpret_cast<pw_proxy *>(r)); };
    std::unique_ptr<pw_registry, decltype(destroy)> registry(
        check(pw_core_get_registry(core.get(), PW_VERSION_REGISTRY, 0)), destroy);
    pw_registry_add_listener(registry.get(), &globals, &nodes, &scan);
    using namespace std::chrono;
    auto until = steady_clock::now() + milliseconds(500);
    auto sync = [&] {
        scan.done = false;
        scan.seq = pw_core_sync(core.get(), PW_ID_CORE, 0);
        pw_loop_enter(loop.get());
        while (!scan.done && steady_clock::now() < until && pw_loop_iterate(loop.get(), 50) >= 0) {
        }
        pw_loop_leave(loop.get());
        if (!scan.done || scan.error) {
            throw failure::Error(failure::Kind::AudioOutput, "PipeWire discovery failed");
        }
    };
    sync();
    if (preferred) {
        static const pw_metadata_events changes{
            .version = PW_VERSION_METADATA_EVENTS,
            .property = [](void *d, uint32_t subject, const char *key, const char *,
                           const char *value) {
                auto &s = *static_cast<Scan *>(d);
                if (subject == PW_ID_CORE && (!key || !strcmp(key, "default.audio.sink"))) {
                    if (!value || spa_json_str_object_find(value, strlen(value), "name", s.target,
                                                           sizeof s.target) <= 0) {
                        s.target[0] = 0;
                    }
                }

                return 0;
            }};
        spa_hook hook{};
        if (scan.metadata != SPA_ID_INVALID) {
            std::unique_ptr<pw_proxy, decltype(&pw_proxy_destroy)> metadata(
                check(static_cast<pw_proxy *>(pw_registry_bind(registry.get(), scan.metadata,
                                                               PW_TYPE_INTERFACE_Metadata,
                                                               PW_VERSION_METADATA, 0))),
                pw_proxy_destroy);
            pw_metadata_add_listener(reinterpret_cast<pw_metadata *>(metadata.get()), &hook,
                                     &changes, &scan);
            sync();
        }
        *preferred = scan.target;
        if (preferred->empty() && scan.names.size() == 1) {
            *preferred = scan.names.begin()->first;
        }
    }

    return std::move(scan.names);
}
} // namespace audio
