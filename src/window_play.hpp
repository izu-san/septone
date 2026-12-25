#include "diagnostics.hpp"
#pragma once
#include "course.hpp"
#include "failure.hpp"
#include "selection.hpp"
#include <filesystem>
#include <span>
#include <string>
#include "session.hpp"
#include "settings.hpp"
#include <SDL3/SDL_timer.h>

// Borrows the selection window and its controls for one confirmation.
struct WindowPlay {
    play::ScoreSaves &scores;
    SDL_Window *window;
    const char *root;
    settings::Editor &editor;
    Selection &skin;
    Uint64 &returnedAt;
    int confirmation;
    bool joystick;
    bool pointer;
    audio::Sounds *sounds;
    const skins::Set *configured;

    bool courseStages(course::Run &run, const settings::Options &options) const {
        for (const auto &song : run.plan.songs) {
            diagnostics::beginAttempt();
            run.beginStage();
            if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(song.path))) {
                throw failure::Error(failure::Kind::Missing, "Missing course stage");
            }

            auto source = bms::source(song.path);
            auto id = history::identity(source.bytes, song.digest);
            auto destination = play::run({.scores = scores,
                                          .selection = window,
                                          .path = song.path,
                                          .root = root,
                                          .source = source,
                                          .chartId = id,
                                          .options = options,
                                          .returnedAt = returnedAt,
                                          .editor = &editor,
                                          .confirmation = run.confirmation(confirmation),
                                          .pad = joystick,
                                          .tableLabel = skin.tableLabel(),
                                          .sounds = sounds,
                                          .run = &run,
                                          .configured = configured});
            returnedAt = SDL_GetTicksNS();
            if (destination == play::Destination::Quit || run.outcome != "running") {
                return destination == play::Destination::Quit;
            }
        }
        return false;
    }

    play::Destination song(const std::filesystem::path &path, const bms::Source &source,
                           const std::string &id, int slot, std::span<const history::Match> lineup,
                           history::Matches *writes) const {
        return play::run({.scores = scores,
                          .selection = window,
                          .path = path,
                          .root = root,
                          .source = source,
                          .chartId = id,
                          .options = editor.active,
                          .returnedAt = returnedAt,
                          .editor = &editor,
                          .confirmation = confirmation,
                          .pointer = pointer,
                          .pad = joystick,
                          .tableLabel = skin.tableLabel(),
                          .sounds = sounds,
                          .slot = slot,
                          .lineup = lineup,
                          .writes = writes,
                          .target = skin.target,
                          .configured = configured});
    }
};
