#include "diagnostics.hpp"
#include "course.hpp"
#include "failure.hpp"
#include "play.hpp"
#include <charconv>
#include <ctime>
#include <format>
#include <nlohmann/json.hpp>
#include <utility>

namespace course {
namespace {
int category(std::string_view name) {
    if (name == "grade" || name == "grade_mirror" || name == "grade_random") {
        return 0;
    }

    if (name == "no_speed") {
        return 1;
    }

    if (name == "no_good" || name == "no_great") {
        return 2;
    }

    if (name == "gauge_lr2" || name == "gauge_5k" || name == "gauge_7k" || name == "gauge_9k" ||
        name == "gauge_24k") {
        return 3;
    }

    if (name == "ln" || name == "cn" || name == "hcn") {
        return 4;
    }

    return -1;
}

std::filesystem::path pathFromHex(const std::string &hex) {
    if (hex.size() > 8190 || hex.size() % 2 ||
        hex.find_first_not_of("0123456789abcdef") != std::string::npos) {
        return {};
    }

    std::string path;
    for (size_t i = 0; i < hex.size(); i += 2) {
        unsigned char byte{};
        auto first = hex.data() + i;
        auto result = std::from_chars(first, first + 2, byte, 16);
        if (result.ec != std::errc{} || result.ptr != first + 2 || !byte) {
            return {};
        }

        path.push_back(static_cast<char>(byte));
    }

    return path.starts_with('/') ? path : "";
}
} // namespace

settings::LaneView Plan::apply(settings::LaneView view) const {
    view.mode = mode;
    // The hard slot carries the active survival value in the six-channel trace.
    view.gauge = 3;
    view.shift = 0;
    view.assist = play::Assist::None;
    if (!rules[1].empty()) {
        view.speed = 100;
        view.fix = view.cover = view.lift = 0;
        view.lifted = view.sudden = false;
    }

    return view;
}

std::optional<Description> describe(const std::string &payload) {
    using Json = nlohmann::json;
    if (payload.size() > 600000) {
        return {};
    }

    auto data = Json::parse(
        payload,
        [](int depth, Json::parse_event_t, Json &) {
            if (depth > 4) {
                throw std::runtime_error("Invalid course nesting.");
            }

            return true;
        },
        false);
    if (!data.is_object() || data.size() != 2 || !data["constraint"].is_array() ||
        data["constraint"].size() > 32 || !data["songs"].is_array() || data["songs"].empty() ||
        data["songs"].size() > 64) {
        return {};
    }

    Description plan;
    for (const auto &rule : data["constraint"]) {
        if (!rule.is_string()) {
            return {};
        }

        const auto &name = rule.get_ref<const std::string &>();
        int index = category(name);
        if (index < 0) {
            plan.unsupported = true;
            continue;
        }

        if (plan.rules[index].empty()) {
            plan.rules[index] = name;
        }
    }

    for (const auto &slot : data["songs"]) {
        if (!slot.is_array() || slot.size() != 2 || !slot[0].is_string() || !slot[1].is_string()) {
            return {};
        }

        auto digest = slot[0].get<std::string>();
        if ((digest.size() != 32 && digest.size() != 64) ||
            digest.find_first_not_of("0123456789abcdef") != std::string::npos) {
            return {};
        }

        const auto &encoded = slot[1].get_ref<const std::string &>();
        auto path = pathFromHex(encoded);
        if (path.empty() && encoded != "-") {
            return {};
        }

        plan.songs.push_back({std::move(path), std::move(digest)});
    }

    return plan;
}

Result check(const std::string &payload, bms::Mode mode, int gauge, std::stop_token stop) {
    auto details = describe(payload);
    if (!details || !bms::valid(mode) || gauge < 0 || gauge > 5) {
        return std::unexpected(std::string("Invalid course data. Refresh tables."));
    }

    if (details->unsupported) {
        return std::unexpected(std::string("Unsupported course constraint."));
    }

    Plan plan;
    plan.rules = std::move(details->rules);
    const auto &layout = plan.rules[0];
    plan.mode = (layout == "grade" || (layout == "grade_mirror" && mode != bms::Mode::Mirror) ||
                 (layout == "grade_random" && mode > bms::Mode::Spiral))
                    ? bms::Mode::Normal
                    : mode;
    plan.gauge = gauge <= 2 ? 6 : gauge == 3 ? 7 : 8;

    for (const auto &[path, digest] : details->songs) {
        if (stop.stop_requested()) {
            return std::unexpected(std::string("Course check cancelled."));
        }
        auto prefix = std::format("Song {}: ", plan.songs.size() + 1);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, ec))) {
            return std::unexpected(prefix + "missing. Rescan tables.");
        }

        try {
            auto source = bms::source(path);
            history::identity(source.bytes, digest);
            play::Timeline timeline(source.decode(0, true, plan.fallback()));
        } catch (const std::exception &e) {
            switch (failure::classify(e)) {
            case failure::Kind::Changed:
                return std::unexpected(prefix + "changed. Rescan tables.");
            case failure::Kind::Missing:
                return std::unexpected(prefix + "missing. Rescan tables.");
            case failure::Kind::UnsupportedMode:
                return std::unexpected(prefix + "requires seven-key SP.");
            default:
                return std::unexpected(prefix + "unreadable or unsupported chart.");
            }
        }

        plan.songs.push_back({path, digest});
    }

    return plan;
}

std::optional<Plan> Entry::take() {
    return std::exchange(ready, std::nullopt);
}

void Entry::clear() {
    cancel.request_stop();
    ready.reset();
    next.reset();
    lines = {};
}

void Entry::start(const std::string &data, const settings::LaneView &view) {
    Request request{data, view.mode, view.gauge};
    if (active == request && !cancel.stop_requested()) {
        return;
    }

    cancel.request_stop();
    ready.reset();
    next = std::move(request);
    lines = {};
    poll();
}

void Entry::poll() {
    if (pending.valid()) {
        if (pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }

        active.reset();
        try {
            auto result = pending.get();
            if (result && !cancel.stop_requested()) {
                ready = std::move(*result);
            }

            if (!cancel.stop_requested()) {
                lines = result ? history::Lines{} : history::Lines{result.error()};
            }
        } catch (const std::exception &) {
            if (!cancel.stop_requested()) {
                lines = {"Cannot check course."};
            }
        }
    }

    if (!next) {
        return;
    }

    active = std::exchange(next, std::nullopt);
    cancel = std::stop_source{};
    try {
        pending = std::async(std::launch::async, check, active->data, active->mode, active->gauge,
                             cancel.get_token());
    } catch (const std::exception &) {
        active.reset();
        lines = {"Cannot start course check."};
    }
}

using Json = nlohmann::json;

Run::Run(Plan p, std::string key)
    : plan(std::move(p)), version(std::move(key)), utc(std::time(nullptr)) {
    std::random_device rng;
    id = std::format("{:08x}{:08x}{:08x}{:08x}", rng(), rng(), rng(), rng());
    gauge.index = plan.gauge - 6;
    auto &profile = plan.rules[3];
    using G = scoring::CourseGauge;
    gauge.profile = profile == "gauge_lr2"   ? G::LR2
                    : profile == "gauge_5k"  ? G::Five
                    : profile == "gauge_9k"  ? G::Nine
                    : profile == "gauge_24k" ? G::Keyboard
                                             : G::Seven;
    if (plan.rules[2] == "no_good") {
        gauge.limit = scoring::Grade::Great;
    }

    if (plan.rules[2] == "no_great") {
        gauge.limit = scoring::Grade::PG;
    }
}

void Run::record(const history::Record &r, float life, bool complete) {
    if (outcome != "running") {
        return;
    }

    if (stages.size() >= plan.songs.size()) {
        throw std::logic_error("Unexpected course stage");
    }

    for (size_t i = 0; i < counts.size(); ++i) {
        counts[i] += r.counts[i];
    }
    total.ex += r.ex;
    total.bp += r.bp;
    if (life <= 0) {
        outcome = "failed";
    } else if (!complete) {
        outcome = "withdrawn";
    } else if (stages.size() + 1 == plan.songs.size()) {
        outcome = "passed";
    }
    stages.push_back(Json{
        {"chart", r.chart},
        {"placement", r.seed},
        {"branch", 0},
        {"start", gauge.initial},
        {"end", life},
        {"ex", r.ex},
        {"bp", r.bp},
        {"counts", r.counts},
        {"complete", complete && life > 0},
        {"loss", r.loss}}.dump());
    if (life > 0) {
        gauge.initial = life;
    }
}

void Run::interrupt(const std::exception &error) {
    if (outcome != "running") {
        return;
    }

    outcome = "error";
    // Keep paths and backend diagnostics out of the persisted record.
    switch (failure::classify(error)) {
    case failure::Kind::AudioOutput:
        reason = "Audio unavailable";
        break;
    case failure::Kind::Rendering:
        reason = "Rendering failed";
        break;
    case failure::Kind::Changed:
        reason = "Chart changed";
        break;
    case failure::Kind::Missing:
        reason = "Chart missing";
        break;
    default:
        reason = "Chart or stage preparation failed";
    }
}

bool Run::save(const std::filesystem::path &path) {
    if (outcome == "running") {
        return false;
    }

    if (!saveAttempt) {
        saveAttempt = diagnostics::context().attempt;
    }

    try {
        Json data = {{"utc", utc},          {"version", version},
                     {"rules", plan.rules}, {"mode", std::to_underlying(plan.mode)},
                     {"gauge", plan.gauge}, {"outcome", outcome}};
        for (auto &song : plan.songs) {
            data["slots"].push_back(song.digest);
        }
        data["results"] = Json::array();
        for (auto &stage : stages) {
            data["results"].push_back(Json::parse(stage));
        }

        if (outcome == "error") {
            data["error"] = {{"stage", activeStage}, {"reason", reason}};
        }
        history::saveCourse(path, id, data.dump());
        diagnostics::recordFor(*saveAttempt, "info course saved");
        return saved = true;
    } catch (const std::exception &) {
        diagnostics::recordFor(*saveAttempt, "error course database_save_failed");
        return false;
    }
}
} // namespace course
