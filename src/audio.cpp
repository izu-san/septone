#include "diagnostics.hpp"
#include "time_units.hpp"
#include "audition.hpp"
#include "pcm_budget.hpp"
#include "resolver.hpp"
#include "sounds.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <sndfile.h>

namespace audio {
namespace fs = std::filesystem;

int64_t frame(int64_t us) {
    return std::llround(us * (sampleRateHz / 1e6));
}

std::vector<float> decode(const fs::path &path, PcmBudget &budget, std::stop_token stop,
                          bool preview) {
    if (preview && fs::file_size(path) > 256 * PcmBudget::mib) {
        throw std::runtime_error("Preview input too large");
    }
    if (fs::file_size(path) == 0) {
        return {};
    }

    SF_INFO info{};
    std::unique_ptr<SNDFILE, decltype(&sf_close)> file(sf_open(path.c_str(), SFM_READ, &info),
                                                       sf_close);
    if (!file || info.frames < 0 || info.frames > 1000000000 || info.channels < 1 ||
        info.channels > 2 || info.samplerate < 8000 || info.samplerate > 192000) {
        throw std::runtime_error("unsupported audio");
    }
    // Stream source blocks through linear interpolation during preparation.
    std::array<float, 8192> block;
    size_t index = 0, count = 0;
    auto read = [&]() -> std::optional<std::array<float, 2>> {
        if (index == count) {
            if (stop.stop_requested()) {
                throw std::runtime_error("Cancelled");
            }
            count = sf_readf_float(file.get(), block.data(), 4096);
            index = 0;
            if (count > 4096 || sf_error(file.get()) != SF_ERR_NO_ERROR) {
                throw std::runtime_error("audio read error");
            }

            if (!count) {
                return {};
            }
        }
        size_t i = index++ * info.channels;
        return std::array{block[i], block[i + info.channels - 1]};
    };
    auto a = read();
    if (!a) {
        return {};
    }

    if (!info.frames) {
        throw std::runtime_error("invalid audio frame count");
    }

    uint64_t frames = (info.frames * sampleRateHz + info.samplerate - 1) / info.samplerate;
    if (preview) {
        frames = std::min<uint64_t>(frames, 15 * sampleRateHz);
    }
    budget.charge(frames);
    std::vector<float> pcm(frames * 2);

    auto b = read();
    int64_t pos = 0;
    for (size_t i = 0; i < frames; i++) {
        auto t = i * int64_t(info.samplerate);
        while (pos < int64_t(t / sampleRateHz)) {
            // Some compressed streams overestimate their duration. Only a clean
            // EOF can shorten playback, never synthesize a missing tail.
            if (!b) {
                pcm.resize(2 * i);
                return pcm;
            }

            a = b;
            ++pos;
            b = read();
        }

        for (int ch = 0; ch < 2; ch++) {
            float x =
                std::lerp((*a)[ch], (b ? *b : *a)[ch], float(t % sampleRateHz) / sampleRateHz);
            if (!std::isfinite(x)) {
                throw std::runtime_error("nonfinite audio");
            }

            pcm[2 * i + ch] = std::clamp(x, -1.f, 1.f);
        }
    }

    return pcm;
}

Song prepare(const bms::Chart &chart, const fs::path &dir, std::stop_token stop, bool preview) {
    assets::Resolver resolver{fs::canonical(dir.empty() ? "." : dir), {}};
    Song s;
    PcmBudget budget(preview ? 256 : chart.bmson && sizeof(size_t) >= 8 ? 2560 : 1024);
    std::map<int, Clip> loaded;
    std::optional<int64_t> previewEnd;
    auto load = [&](const bms::SoundEvent &e, Group *group) {
        if (previewEnd && e.timeUs >= *previewEnd) {
            return;
        }
        if (stop.stop_requested()) {
            throw std::runtime_error("Cancelled");
        }
        auto it = chart.wav.find(e.channel);
        auto label = "channel " + std::to_string(e.channel);
        if (it != chart.wav.end()) {
            label += " " + it->second;
        }

        try {
            if (e.offsetUs < 0 || e.offsetUs > bms::maxDurationUs ||
                (e.durationUs && (*e.durationUs < 0 || *e.durationUs > bms::maxDurationUs))) {
                throw std::runtime_error("invalid slice");
            }

            auto [entry, first] = loaded.try_emplace(e.channel);
            if (first) {
                if (it == chart.wav.end()) {
                    ++s.undefined;
                    s.warnings.push_back(label + " undefined");
                } else if (auto path = resolver.resolve(it->second); !path.empty()) {
                    if (!s.pcm.contains(path)) {
                        try {
                            s.pcm.emplace(path, decode(path, budget, stop, preview));
                        } catch (const std::runtime_error &) {
                            if (!preview || stop.stop_requested()) {
                                throw;
                            }
                            s.pcm.try_emplace(path);
                        }
                    }
                    entry->second = s.pcm.at(path);
                    if (entry->second.empty()) {
                        ++s.empty;
                        s.warnings.push_back(label + ": empty audio");
                    }
                } else {
                    ++s.missing;
                    s.warnings.push_back(label + ": missing file");
                }
            }

            if (e.note) {
                auto lane = chart.notes.at(*e.note).lane;
                if (lane < 0 || lane >= 8) {
                    throw std::runtime_error("invalid lane");
                }
                // Preserve silent positions for nearest-edge lookup.
                group = &s.keys.at(lane + 8 * e.release)[e.timeUs];
            }
            Clip clip = entry->second;
            if (clip.empty()) {
                return;
            }

            auto offset = frame(e.offsetUs);
            // A bmson continuation can start at EOF. Keep its silent key position.
            if (chart.bmson && offset > 0 && size_t(offset) >= clip.size() / 2) {
                return;
            }

            if (offset < 0 || size_t(offset) >= clip.size() / 2) {
                throw std::runtime_error("slice outside audio");
            }

            clip = clip.subspan(2 * offset);
            if (e.durationUs) {
                clip = clip.first(std::min(clip.size(), size_t(frame(*e.durationUs)) * 2));
            }

            if (preview && !previewEnd && !clip.empty()) {
                previewEnd = e.timeUs + 15000000;
            }
            if (!group) {
                s.bgm.emplace_back(frame(e.timeUs), clip);
            } else {
                if (group->size() == 64) {
                    throw std::runtime_error("too many layers");
                }

                group->push_back(clip);
            }
        } catch (const PcmError &) {
            throw;
        } catch (const std::bad_alloc &) {
            throw PcmError("Audio allocation failed. Free memory and retry.");
        } catch (const std::exception &ex) {
            throw std::runtime_error(label + ": " + ex.what());
        }
    };
    for (auto &e : chart.timed) {
        load(e, nullptr);
    }

    for (auto &e : chart.events) {
        if (!e.sound && !chart.wav.contains(0)) {
            continue;
        }

        auto &groups = e.damage ? s.mines : s.hidden;
        load({e.sound, {}, false, e.timeUs, 0, {}}, &groups.at(e.lane)[e.timeUs]);
    }

    return s;
}

std::array<int, 26> bindings(std::string_view keys) {
    std::array<int, 26> lanes;
    lanes.fill(-1);
    if (keys.size() != 8) {
        throw std::invalid_argument("expected eight letter keys");
    }

    for (int i = 0; i < 8; i++) {
        char c = keys[i];
        if (c < 'a' || c > 'z' || c == 'r' || lanes[c - 'a'] != -1) {
            throw std::invalid_argument(std::string("invalid or duplicate key ") + c);
        }

        lanes[c - 'a'] = i;
    }

    return lanes;
}

int64_t origin(int64_t nowUs, int64_t delay, unsigned num, unsigned den, int64_t queued,
               int64_t submitted) {
    return nowUs +
           std::llround(delay * 1e6 * num / den + (queued - submitted) * 1e6 / sampleRateHz);
}

static int64_t monotonicUs() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

void Engine::beginCallback() {
    if (trace && trace->warming) {
        trace->callback(monotonicUs());
    }
}

void Engine::beginAttack(int lane, int64_t captureUs) {
    pending = 0;
    if (!trace) {
        return;
    }

    if (trace->count == trace->capacity) {
        ++trace->dropped;
        return;
    }

    pending = ++trace->count;
    trace->events[pending - 1] = {generation(), lane, captureUs, monotonicUs(), 0, 0, false, stamp};
}

void Engine::submit(Command cmd, int64_t selectedSongUs, int lane) {
    if (pending && !cmd.mute && trace->events[pending - 1].lane == lane) {
        cmd.tag = pending;
        pending = 0;
        auto &event = trace->events[cmd.tag - 1];
        event.selectedSongUs = selectedSongUs;
        event.enqueueUs = monotonicUs();
    }
    bool accepted = commands.push(cmd);
    if (cmd.tag) {
        trace->events[cmd.tag - 1].accepted = accepted;
    }

    if (!accepted) {
        ++rejected;
        lost = true;
        if (trace) {
            ++trace->rejected;
        }
    }
}

void Engine::retry() {
    endAttack();
    current.reset();
    clocks.discard();
    requestedStep = 4;
    ++requested;
    lost = false;
    previousSongUs = std::numeric_limits<int64_t>::min();
}

std::optional<int64_t> Engine::edge(int lane, bool up, int64_t captureUs, int offsetUs,
                                    bool audition) {
    if (!active()) {
        return {};
    }

    auto us = previousSongUs = std::max(previousSongUs, captureUs - songOriginUs.load() + offsetUs);
    if (audition) {
        if (!up) {
            beginAttack(lane, captureUs);
        }
        auditionKey(lane, up, us, us);
        endAttack();
    }

    return us;
}

void Engine::auditionKey(int lane, bool up, int64_t scheduledSongUs, int64_t songUs) {
    const auto &groups = song.keys.at(lane + 8 * up);
    if (!active() || groups.empty()) {
        return;
    }

    auto it = groups.lower_bound(scheduledSongUs);
    if (it != groups.begin() && (it == groups.end() || scheduledSongUs - std::prev(it)->first <=
                                                           it->first - scheduledSongUs)) {
        --it;
    }

    if (!it->second.empty()) {
        submit({.frame = frame(songUs), .group = &it->second, .audition = true}, it->first,
               up ? -1 : lane);
    }
}

void Engine::extra(int lane, bool mine, int64_t scheduledSongUs, int64_t songUs) {
    const auto &groups = (mine ? song.mines : song.hidden).at(lane);
    auto it = groups.find(scheduledSongUs);
    if (!active() || it == groups.end() || it->second.empty()) {
        return;
    }

    submit({frame(songUs), &it->second}, scheduledSongUs, mine ? -1 : lane);
}

void Engine::endpoint(int lane, bool up, int64_t scheduledSongUs, int64_t songUs,
                      std::optional<bool> mute) {
    const auto &groups = song.keys.at(lane + 8 * up);
    auto it = groups.find(scheduledSongUs);
    if (active() && it != groups.end() && !it->second.empty()) {
        submit({frame(songUs), &it->second, mute}, scheduledSongUs, up ? -1 : lane);
    }
}

void Engine::start(Clip clip, const Group *group, bool key) {
    if (clip.empty()) {
        return;
    }

    if (live == voices.size()) {
        if (trace) {
            ++trace->voiceLoss;
        }
        voiceLoss.fetch_add(1, std::memory_order_relaxed);
        overloaded = true;
    } else {
        voices[live++] = {clip, group, false, (key || group) ? song.keyGain : song.musicGain};
    }
}

int64_t Engine::songTime(int64_t monotonicUs) {
    if (!automatic) {
        return monotonicUs - songOriginUs.load();
    }

    while (auto next = clocks.front()) {
        if (next->generation != requested.load()) {
            clocks.pop();
            continue;
        }

        if (current && next->presentationUs > monotonicUs) {
            break;
        }

        current = *next;
        clocks.pop();
    }

    if (!current) {
        return -1;
    }

    return current->songUs + (monotonicUs - current->presentationUs) * current->step / 4;
}

void Engine::mix(std::span<float> stereo, int64_t presentationUs) {
    // Only the input producer can request retry. It cannot enqueue again
    // until ready acknowledges the reset, so discard includes all old work.
    ++block;
    unsigned gen = requested;
    bool reset = ready != gen;
    if (reset) {
        commands.discard();
        live = 0;
        quarters = 0;
        background = 0;
        overloaded = false;
    }
    int64_t songUs = std::llround(quarters * 1e6 / (4 * sampleRateHz));
    if (automatic) {
        auto rate = requestedStep.load();
        if (clocks.push({presentationUs, songUs, rate, gen})) {
            step = rate;
        } else {
            clockOverflow.fetch_add(1, std::memory_order_relaxed);
            overloaded = true;
        }
    } else {
        songOriginUs = presentationUs - songUs;
    }
    ready = gen;
    unsigned bg = 0, inputs = 0;
    for (size_t i = 0; i < stereo.size(); i += 2, quarters += step) {
        auto submitted = quarters / 4;
        while (bg < 256 && background < song.bgm.size() &&
               song.bgm[background].frame <= submitted) {
            if (trace && song.bgm[background].frame < submitted) {
                ++trace->lateBgm;
            }
            const auto &event = song.bgm[background++];
            start(event.clip, nullptr, event.key);
            ++bg;
        }

        if (bg == 256 && background < song.bgm.size() && song.bgm[background].frame <= submitted) {
            bgmDeferred.fetch_add(1, std::memory_order_relaxed);
            overloaded = true;
            if (trace) {
                ++trace->deferredBgm;
            }
            ++bg; // Count this block once.
        }

        while (inputs < 256) {
            auto cmd = commands.front();
            if (!cmd || cmd->frame > submitted) {
                break;
            }

            if (trace && cmd->frame < submitted) {
                ++(cmd->audition ? trace->lateAudition : trace->lateEndpoint);
            }

            if (cmd->mute) {
                for (size_t j = 0; j < live; ++j) {
                    if (voices[j].group == cmd->group) {
                        voices[j].muted = *cmd->mute;
                    }
                }
            } else {
                auto before = live;
                auto consumed = cmd->tag ? monotonicUs() : 0;
                size_t layers = 0;
                for (auto clip : *cmd->group) {
                    if (!clip.empty()) {
                        ++layers;
                        start(clip, cmd->group);
                    }
                }

                if (cmd->tag) {
                    trace->mixed[cmd->tag - 1] = {consumed,    presentationUs,
                                                  i / 2,       stereo.size() / 2,
                                                  block,       layers && live - before == layers,
                                                  graphDelayUs};
                }
            }
            commands.pop();
            ++inputs;
        }

        if (trace && i + 2 == stereo.size()) {
            auto next = commands.front();
            trace->finishInputBlock(inputs, submitted,
                                    next ? std::optional(next->frame) : std::nullopt);
        }
        float l = 0, r = 0;
        for (size_t j = 0; j < live;) {
            auto &v = voices[j].clip;
            if (!voices[j].muted) {
                l += v[0] * voices[j].gain;
                r += v[1] * voices[j].gain;
            }

            auto &phase = voices[j].phase;
            phase += step;
            v = v.subspan(std::min(v.size(), size_t(phase / 4) * 2));
            phase %= 4;
            if (v.empty()) {
                voices[j] = voices[--live];
            } else {
                ++j;
            }
        }
        stereo[i] = limitSample(l);
        stereo[i + 1] = limitSample(r);
    }
}

namespace {
fs::path soundFile(const fs::path &dir, const char *name) {
    if (!dir.empty()) {
        for (auto ext : {".wav", ".flac", ".ogg", ".mp3"}) {
            auto file = dir / (std::string(name) + ext);
            std::error_code ec;
            if (fs::is_regular_file(file, ec)) {
                return file;
            }
        }
    }

    return {};
}

fs::path chooseSet(fs::path root, const char *variable, const char *marker, std::mt19937 &rng) {
    if (auto value = std::getenv(variable)) {
        root = value;
    }

    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(root, ec))) {
        return {};
    }

    std::vector<fs::path> sets;
    auto add = [&](const fs::path &dir) {
        if (!soundFile(dir, marker).empty()) {
            sets.push_back(dir);
        }
    };
    add(root);
    for (fs::recursive_directory_iterator
             it(root, fs::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        if (fs::is_directory(it->symlink_status(ec))) {
            add(it->path());
        }
    }

    if (sets.empty()) {
        return {};
    }

    return sets[std::uniform_int_distribution<size_t>(0, sets.size() - 1)(rng)];
}
} // namespace

bool Sounds::load(const fs::path &root, std::mt19937 &rng) {
    const char *names[Count] = {"",        "select",    "clear",    "fail",    "resultclose",
                                "decide",  "playready", "playstop", "scratch", "f-open",
                                "f-close", "o-open",    "o-close",  "o-change"};
    auto bgm = chooseSet(root / "Luxe_Flat/bgm", "SEPTONE_BGM", "select", rng);
    auto fx = chooseSet(root / "Luxe_Flat/sound", "SEPTONE_SOUND", "clear", rng);
    Sounds fresh;
    auto loop = std::getenv("SEPTONE_LOOP_RESULT");
    fresh.loopResult = loop && std::string_view(loop) == "1";
    if (auto value = std::getenv("SEPTONE_SYSTEM_VOLUME")) {
        unsigned n;
        auto [end, error] = std::from_chars(value, value + std::string_view(value).size(), n);
        if (error == std::errc{} && !*end && n <= 100) {
            fresh.volume = n;
        }
    }
    PcmBudget budget(256);
    for (int i = 1; i < Count; i++) {
        auto path = soundFile(i == Select || i == Decide ? bgm : fx, names[i]);
        if (path.empty()) {
            path = soundFile("defaultsound", names[i]);
        }

        if (path.empty()) {
            continue;
        }

        try {
            auto remaining = budget;
            fresh.pcm[i] = decode(path, remaining);
            budget = remaining;
        } catch (const std::exception &e) {
            diagnostics::record("warn assets system_sound_decode_failed");
            std::fprintf(stderr, "Cannot decode system sound %s: %s\n", names[i], e.what());
        }
    }
    replace(fresh, false);
    return std::ranges::any_of(pcm, [](auto &clip) { return !clip.empty(); });
}

// Called with callbacks excluded. Move buffers only. The caller releases
// the replaced PCM after unlocking the non-RT PipeWire thread loop.
void Sounds::replace(Sounds &fresh, bool continuous) noexcept {
    foreground = {};
    effects = {};
    menu.discard();
    play(Silence);
    for (unsigned i = 0; i < shots.size(); ++i) {
        auto &voice = transitions[i];
        bool pending = shots[i].exchange(false);
        if (!continuous) {
            voice = {};
        } else if (pending && Decide + i == Stop) {
            voice = {Stop};
        }

        if (voice.cue != Silence && !voice.tail) {
            tails[i].swap(pcm[voice.cue]);
            voice.tail = true;
        }

        if (voice.cue == Silence) {
            tails[i].swap(fresh.tails[i]);
        }
    }
    fresh.pcm.swap(pcm);
    volume = fresh.volume;
    loopResult = fresh.loopResult;
}

void Sounds::play(Sound cue) noexcept {
    if (cue == Close && pcm[Close].empty()) {
        return;
    }

    if (cue <= Close) {
        requested = ((requested.load() & ~255u) + 256u) | unsigned(cue);
    } else if (cue <= Stop) {
        shots[cue - Decide] = true;
    } else {
        menu.push({requested.load(), cue});
    }
}

void Sounds::mix(std::span<float> out, int64_t) {
    std::ranges::fill(out, 0.f);
    // Observe transition starts before sampling the foreground. A Decide
    // observed here must also see the earlier stop of selection music.
    for (unsigned i = 0; i < shots.size(); i++) {
        if (shots[i].exchange(false)) {
            transitions[i] = {Sound(Decide + i)};
        }
    }

    auto revision = requested.load();
    if (current != revision) {
        current = revision;
        auto cue = Sound(current & 255);
        foreground = {cue, 0, cue == Select || (loopResult && (cue == Clear || cue == Fail))};
    }

    for (unsigned n = 0; n < 256; n++) {
        auto event = menu.front();
        if (!event) {
            break;
        }

        if (event->revision != current && requested.load() != current) {
            break;
        }

        if (event->revision == current) {
            for (auto &voice : effects) {
                if (voice.cue == Silence) {
                    voice = {event->cue};
                    break;
                }
            }
        }
        menu.pop();
    }

    const auto musicLevel = music.load() / 100.f, keyLevel = keys.load() / 100.f,
               effectLevel = effectsLevel.load() / 100.f;
    auto render = [&](Voice &voice) {
        auto &samples = voice.tail ? tails[voice.cue - Decide] : pcm[voice.cue];
        if (samples.empty()) {
            if (voice.cue != Select) {
                voice = {};
            }
            return;
        }

        for (auto &x : out) {
            x += samples[voice.offset++] * (voice.cue == Select ? musicLevel : effectLevel);
            if (voice.offset == samples.size()) {
                if (!voice.loop) {
                    voice = {};
                    break;
                }

                voice.offset = 0;
            }
        }
    };
    if (foreground.cue != Select || audition.offset >= audition.music.size()) {
        render(foreground);
    }
    for (auto &voice : transitions) {
        render(voice);
    }

    for (auto &voice : effects) {
        render(voice);
    }
    const float gain = master.load() / 100.f;
    const float factor = normalize.load() ? audition.gain : 1.f;
    for (auto &x : out) {
        x *= volume / 100.f;
        if (foreground.cue == Select && audition.offset < audition.music.size()) {
            auto i = audition.offset++;
            x += factor * (musicLevel * audition.music[i] +
                           (audition.keys.empty() ? 0 : keyLevel * audition.keys[i]));
        }
        x = limitSample(x * gain);
    }
}
} // namespace audio
