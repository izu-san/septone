#include "diagnostics.hpp"
#include "time_units.hpp"
#include "window_audio.hpp"
#include <cstdio>
#include <format>
#include <random>

void WindowAudio::install(audio::Audition clip) {
    if (output) {
        pw_thread_loop_lock(output->loop);
    }
    std::swap(sounds.audition, clip);
    if (output) {
        pw_thread_loop_unlock(output->loop);
    }
}

void WindowAudio::highlight(const std::filesystem::path &path, std::string_view identity) {
    const auto now = SDL_GetTicks();
    if (cursor.change(path, identity, now)) {
        install({});
        worker.request({});
    }
    if (output && cursor.start(now)) {
        worker.request(path);
    }
    if (auto clip = worker.take()) {
        install(std::move(*clip));
    }
}

void WindowAudio::openOutput() {
    editor.audioStatus = "Connecting";
    try {
        diagnostics::record("info audio pipewire_request_frames", editor.active.bufferFrames);
        output.emplace(sounds).open(editor.active.sink, editor.active.bufferFrames);
    } catch (const std::exception &) {
        output.reset();
        diagnostics::record("error audio open_failed_reconnect");
        editor.audioStatus = "Output unavailable. Retry.";
    }
}

void WindowAudio::selectionMusic(const char *root) {
    if (!root) {
        return;
    }

    try {
        std::mt19937 rng(std::random_device{}());
        volume();
        audio::Sounds fresh;
        fresh.load(root, rng);
        // Without PW_STREAM_FLAG_RT_PROCESS, process runs on this thread loop.
        if (output) {
            pw_thread_loop_lock(output->loop);
            if (output->failed || !output->frames) {
                pw_thread_loop_unlock(output->loop);
                output.reset();
            }
        }
        sounds.replace(fresh, output.has_value());
        sounds.play(audio::Select);
        if (output) {
            pw_thread_loop_unlock(output->loop);
        } else {
            openOutput();
        }
    } catch (const std::exception &e) {
        diagnostics::record("warn assets scene_sounds_unavailable");
        output.reset();
        editor.audioStatus = "Scene audio unavailable. Retry.";
        std::fprintf(stderr, "Scene sounds unavailable: %s\n", e.what());
    }
}

void WindowAudio::discoverSinks() {
    editor.sinks.clear();
    discoveryFailed = false;
    try {
        for (auto &[name, serial] : audio::discover()) {
            if (!serial.empty() && name.size() <= 255) {
                editor.sinks.insert(name);
            }
        }
    } catch (const std::exception &) {
        diagnostics::record("warn audio sink_scan_failed");
        discoveryFailed = true;
    }
}

bool WindowAudio::monitor() {
    bool visible = editor.open() && editor.audioPage;
    if ((visible && !inAudio) || editor.retryAudio) {
        discoverSinks();
    }
    inAudio = visible;
    if (editor.retryAudio) {
        editor.retryAudio = false;
        output.reset();
        openOutput();
    }
    editor.audioClock = "Rate and quantum unavailable";
    editor.audioDelay = "Delay unavailable";
    if (!output) {
        return true;
    }

    auto info = output->read();
    if (observedRate != info.rate || observedGraph != info.graph ||
        observedQuantum != info.quantum) {
        diagnostics::record("info audio stream_hz", observedRate = info.rate);
        diagnostics::record("info audio graph_hz", observedGraph = info.graph);
        diagnostics::record("info audio quantum_frames", observedQuantum = info.quantum);
    }
    auto state = info.state(output->failed, output->opened, SDL_GetTicks());
    if (!reportAudio(editor, info, state, discoveryFailed)) {
        return false;
    }
    diagnostics::record(state == audio::Health::Failed
                            ? diagnostics::Event{"error audio disconnected"}
                            : diagnostics::Event{"error audio stalled"});
    output.reset();
    return true;
}

bool reportAudio(settings::Editor &editor, const audio::OutputSnapshot &info, audio::Health state,
                 bool discoveryFailed) {
    switch (state) {
    case audio::Health::Failed:
        editor.audioStatus = "Disconnected. Retry.";
        break;
    case audio::Health::Stalled:
        editor.audioStatus = "Output stalled. Retry.";
        break;
    case audio::Health::Starting:
        editor.audioStatus = "Connecting";
        return false;
    case audio::Health::Waiting:
        editor.audioStatus = "Waiting for audio";
        return false;
    case audio::Health::Live:
        editor.audioStatus = discoveryFailed               ? "Scan failed. Retry."
                             : !info.quantum || !info.rate ? "Negotiating"
                             : info.quantum != unsigned(editor.active.bufferFrames) ||
                                     info.graph != audio::sampleRateHz
                                 ? "Graph differs from request"
                                 : "Playing";
        if (info.rate && info.graph && info.quantum) {
            editor.audioClock = std::format("PCM {} Hz   Graph {} Hz / {} frames", info.rate,
                                            info.graph, info.quantum);
        }
        editor.audioDelay = std::format("Estimated delay   {:.2f} ms", info.delayUs / 1000.);
        return false;
    }
    return true;
}
