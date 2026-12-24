#include "history.hpp"
#include <algorithm>
#include <charconv>
#include <ctime>
#include <format>
#include <random>
#include <sqlite3.h>
extern "C" {
#include <libavutil/hash.h>
}

namespace history {
namespace fs = std::filesystem;

namespace {
std::string_view rulePrefix(const bms::ChartRules &rules) {
    if (rules.cn)
        return rules.hcn ? "normal-cn-hcn-r" : "normal-cn-r";
    return rules.hcn ? "normal-hcn-r" : "normal-ln-r";
}

std::string holdLabel(const bms::ChartRules &rules) {
    if (rules.cn)
        return rules.hcn ? "CN/HCN" : "CN";
    return rules.hcn ? "HCN" : "LN";
}

std::string ruleKey(const bms::ChartRules &rules) {
    if (!rules.supported())
        throw std::runtime_error("Unsupported history rules");
    return std::format("{}{}-t{}", rulePrefix(rules), rules.rank, rules.total);
}

std::string describe(std::string_view key) {
    std::string label;
    if (key.starts_with("assist-")) {
        key.remove_prefix(7);
        if (key.starts_with("v2-"))
            key.remove_prefix(3);
        label = "Assist ";
    }
    if (key.starts_with("g")) {
        if (key.size() < 5 || key[1] < '0' || key[1] > '5' || key[2] < '0' ||
            key[2] > '4' || key[3] != '-')
            throw std::runtime_error("Unknown gauge");
        label += std::format("Gauge {} / Shift {} ", key[1], key[2]);
        bool adaptive = key[2] >= '3';
        key.remove_prefix(4);
        if (adaptive && (key.starts_with("b1-") || key.starts_with("b2-"))) {
            label += std::format("Floor {} ", key[1]);
            key.remove_prefix(3);
        }
    }
    bms::ChartRules rules;
    auto parse = [](std::string_view part, auto &value) {
        auto end = part.data() + part.size();
        auto result = std::from_chars(part.data(), end, value);
        return result.ec == std::errc{} && result.ptr == end;
    };
    rules.cn = key.starts_with("normal-cn-");
    rules.hcn =
        key.starts_with("normal-hcn-") || key.starts_with("normal-cn-hcn-");
    auto prefix = rulePrefix(rules);
    auto split = key.find("-t", prefix.size());
    if (!key.starts_with(prefix) || split == key.npos ||
        !parse(key.substr(prefix.size(), split - prefix.size()), rules.rank) ||
        !parse(key.substr(split + 2), rules.total) || ruleKey(rules) != key)
        throw std::runtime_error("Unknown score rules");
    return label.empty()
               ? conditions(rules)
               : label + (rules.cn || rules.hcn ? holdLabel(rules) + " " : "") +
                     rules.label();
}

std::string digest(std::string_view data, const char *algorithm) {
    AVHashContext *ctx = nullptr;
    if (av_hash_alloc(&ctx, algorithm) < 0)
        throw std::runtime_error("Chart hash unavailable");
    av_hash_init(ctx);
    av_hash_update(ctx, reinterpret_cast<const uint8_t *>(data.data()),
                   data.size());
    uint8_t hex[65];
    av_hash_final_hex(ctx, hex, sizeof hex);
    av_hash_freep(&ctx);
    return reinterpret_cast<char *>(hex);
}

struct Database {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> handle{nullptr,
                                                              sqlite3_close};

    void check(int status) {
        if (status != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(handle.get()));
    }

    Database(const fs::path &path, bool write) {
        sqlite3 *db = nullptr;
        int rc =
            sqlite3_open_v2(path.c_str(), &db,
                            write ? SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE
                                  : SQLITE_OPEN_READONLY,
                            nullptr);
        handle.reset(db);
        check(rc);
    }

    void exec(const char *sql) {
        check(sqlite3_exec(handle.get(), sql, nullptr, nullptr, nullptr));
    }
};

struct Statement {
    Database &db;
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt{
        nullptr, sqlite3_finalize};

    Statement(Database &db, const char *sql) : db(db) {
        sqlite3_stmt *p = nullptr;
        db.check(sqlite3_prepare_v2(db.handle.get(), sql, -1, &p, nullptr));
        stmt.reset(p);
    }

    void bind(int i, const std::string &s) {
        db.check(sqlite3_bind_text(stmt.get(), i, s.data(), s.size(),
                                   SQLITE_TRANSIENT));
    }

    void bind(int i, int64_t n) {
        db.check(sqlite3_bind_int64(stmt.get(), i, n));
    }

    bool next() {
        int rc = sqlite3_step(stmt.get());
        if (rc == SQLITE_ROW)
            return true;
        if (rc != SQLITE_DONE)
            db.check(rc);
        return false;
    }

    int64_t number(int i) {
        if (sqlite3_column_type(stmt.get(), i) != SQLITE_INTEGER)
            throw std::runtime_error("Invalid score integer");
        return sqlite3_column_int64(stmt.get(), i);
    }

    std::string text(int i) {
        auto p = sqlite3_column_text(stmt.get(), i);
        if (!p || sqlite3_column_bytes(stmt.get(), i) > 128)
            throw std::runtime_error("Invalid score history");
        return {reinterpret_cast<const char *>(p),
                size_t(sqlite3_column_bytes(stmt.get(), i))};
    }

    Record record() {
        Record r{text(1),
                 text(2),
                 number(3),
                 uint32_t(number(4)),
                 int(number(5)),
                 text(6),
                 bool(number(7)),
                 int(number(8)),
                 number(9),
                 scoring::Lamp(number(10)),
                 {},
                 text(17)};
        for (int i = 0; i < 6; i++)
            r.counts[i] = number(11 + i);
        if (sqlite3_column_count(stmt.get()) > 19 &&
            sqlite3_column_type(stmt.get(), 19) != SQLITE_NULL) {
            r.timing = Timing{number(19), number(20), number(21), number(22)};
            for (int i = 19; i <= 22; ++i)
                if (number(i) < 0 || number(i) > INT32_MAX)
                    throw std::runtime_error("Invalid attempt timing");
        }
        auto lanes = r.mapping;
        std::ranges::sort(lanes);
        for (auto count : r.counts)
            if (count < 0 || count > INT32_MAX)
                throw std::runtime_error("Invalid judgment count");
        if (number(4) < 0 || number(4) > UINT32_MAX || number(7) < 0 ||
            number(7) > 1 || number(8) != 2 * r.counts[0] + r.counts[1] ||
            number(8) > 2000000 ||
            r.bp != r.counts[3] + r.counts[4] + r.counts[5] || number(5) < 0 ||
            number(5) > 9 || number(10) < 0 || number(10) > 9 ||
            lanes != "01234567" || r.mapping.back() != '7')
            throw std::runtime_error("Invalid record");
        return r;
    }
};

int64_t scalar(Database &db, const char *sql) {
    Statement q(db, sql);
    if (!q.next())
        throw std::runtime_error("Missing database metadata");
    return q.number(0);
}

bool initialized(Database &db) {
    auto version = scalar(db, "PRAGMA user_version");
    if (version == 1)
        return true;
    if (version != 0 || scalar(db, "SELECT count(*) FROM sqlite_master") != 0)
        throw std::runtime_error("Unsupported history schema");
    return false;
}

void schema(Database &db) {
    if (initialized(db))
        return;
    db.exec(R"(
 CREATE TABLE attempts(
 seq INTEGER PRIMARY KEY, id TEXT UNIQUE NOT NULL, chart TEXT NOT NULL,
 utc INTEGER NOT NULL, seed INTEGER NOT NULL, mode INTEGER NOT NULL,
 mapping TEXT NOT NULL, loss INTEGER NOT NULL, ex INTEGER NOT NULL,
 bp INTEGER NOT NULL, lamp INTEGER NOT NULL, pg INTEGER NOT NULL,
 great INTEGER NOT NULL, good INTEGER NOT NULL, bad INTEGER NOT NULL,
 miss INTEGER NOT NULL, empty INTEGER NOT NULL,
 rules TEXT NOT NULL, completed INTEGER NOT NULL);
 CREATE INDEX chart_history ON attempts(chart,rules,seq);
 PRAGMA user_version=1;
 )");
}

bool hasTiming(Database &db) {
    return scalar(db,
                  "SELECT count(*) FROM sqlite_master WHERE type='table' AND "
                  "name='attempt_timing'");
}

Summary summarize(Database &db, const std::string &chart,
                  const std::string &rules, int64_t before) {
    bool detailed = hasTiming(db);
    Statement q(
        db,
        detailed
            ? "SELECT a.*, t.combo, t.early, t.late, t.seconds FROM attempts a "
              "LEFT JOIN attempt_timing t ON t.id=a.id WHERE chart=? "
              "AND rules=? AND completed=1 AND seq<? ORDER BY seq"
            : "SELECT * FROM attempts WHERE chart=? AND rules=? AND "
              "completed=1 AND seq<? ORDER BY seq");
    q.bind(1, chart);
    q.bind(2, rules);
    q.bind(3, before);
    Summary s;
    while (q.next()) {
        auto r = q.record();
        ++s.plays;
        if (r.lamp != scoring::Lamp::Failed)
            ++s.clears;
        s.previous = r;
        if (r.timing && (!s.combo || *s.combo < r.timing->combo))
            s.combo = r.timing->combo;
        if (!s.ex || s.ex->ex < r.ex)
            s.ex = r;
        if (!s.bp || s.bp->bp > r.bp)
            s.bp = r;
        auto rank = [](scoring::Lamp lamp) {
            return lamp == scoring::Lamp::AssistEasy ? 1 : 2 * int(lamp);
        };
        if (!s.lamp || rank(s.lamp->lamp) < rank(r.lamp))
            s.lamp = r;
    }
    return s;
}
} // namespace

std::string conditions(const bms::ChartRules &rules) {
    return "Normal " + holdLabel(rules) + "   " + rules.label();
}

std::string competitiveKey(const bms::ChartRules &rules, int gauge, int shift,
                           int bottom) {
    return (gauge == 2 && !shift ? std::string{}
                                 : std::format("g{}{}-", gauge, shift)) +
           (shift >= 3 && bottom ? std::format("b{}-", bottom)
                                 : std::string{}) +
           ruleKey(rules);
}

void visitCompetitive(
    const fs::path &path,
    const std::function<void(int64_t, const Record &)> &visit) {
    if (!fs::exists(path))
        return;
    Database db(path, false);
    db.exec("BEGIN");
    if (!initialized(db))
        return;
    Statement rows(db, "SELECT * FROM attempts WHERE completed=1 AND "
                       "rules NOT LIKE 'assist-%' ORDER BY seq DESC");
    while (rows.next()) {
        auto record = rows.record();
        describe(record.rules);
        visit(rows.number(0), record);
    }
}

Totals totals(const fs::path &path) {
    if (!fs::exists(path))
        return {};
    Database db(path, false);
    if (!initialized(db))
        return {};
    Statement q(db, "SELECT count(*),coalesce(sum(lamp>0),0),"
                    "coalesce(sum(pg+great+good+bad),0) "
                    "FROM attempts WHERE completed=1");
    if (!q.next())
        throw std::runtime_error("Missing play totals");
    Totals result{q.number(0), q.number(1), q.number(2)};
    if (result.plays) {
        result.seconds.reset();
        if (hasTiming(db)) {
            Statement timing(db,
                             "SELECT count(*),sum(seconds) FROM attempts JOIN "
                             "attempt_timing USING(id) WHERE completed=1");
            if (timing.next() && timing.number(0) == result.plays)
                result.seconds = timing.number(1);
        }
    }
    return result;
}

Summary read(const fs::path &path, const std::string &chart, bool competitive) {
    if (!fs::exists(path))
        return {};
    Database db(path, false);
    db.exec("BEGIN");
    if (!initialized(db))
        return {};
    Statement latest(db, "SELECT rules FROM attempts WHERE chart=? AND "
                         "completed=1 AND (?=0 OR rules NOT LIKE 'assist-%') "
                         "ORDER BY seq DESC LIMIT 1");
    latest.bind(2, competitive);
    latest.bind(1, chart);
    if (!latest.next())
        return {};
    auto rules = latest.text(0);
    describe(rules);
    return summarize(db, chart, rules, INT64_MAX);
}

Summary save(const fs::path &path, const Record &r) {
    describe(r.rules);
    if (path.has_parent_path())
        fs::create_directories(path.parent_path());
    Database db(path, true);
    // Closing the connection rolls back any unfinished transaction.
    db.exec("PRAGMA synchronous=FULL; BEGIN IMMEDIATE");
    schema(db);
    Statement insert(db, "INSERT INTO attempts "
                         "VALUES(NULL,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,1) ON "
                         "CONFLICT(id) DO NOTHING");
    insert.bind(1, r.id);
    insert.bind(2, r.chart);
    insert.bind(3, r.utc);
    insert.bind(4, r.seed);
    insert.bind(5, r.mode);
    insert.bind(6, r.mapping);
    insert.bind(7, r.loss);
    insert.bind(8, r.ex);
    insert.bind(9, r.bp);
    insert.bind(10, int(r.lamp));
    for (int i = 0; i < 6; i++)
        insert.bind(11 + i, r.counts[i]);
    insert.bind(17, r.rules);
    insert.next();
    const bool added = sqlite3_changes(db.handle.get()) != 0;
    // Keep the original v1 attempts layout readable by older clients.
    db.exec(
        "CREATE TABLE IF NOT EXISTS attempt_timing(id TEXT PRIMARY KEY, combo "
        "INTEGER NOT NULL, early INTEGER NOT NULL, late INTEGER NOT NULL, "
        "seconds INTEGER NOT NULL)");
    if (added && r.timing) {
        Statement timing(db, "INSERT INTO attempt_timing VALUES(?,?,?,?,?) ON "
                             "CONFLICT(id) DO NOTHING");
        timing.bind(1, r.id);
        timing.bind(2, r.timing->combo);
        timing.bind(3, r.timing->early);
        timing.bind(4, r.timing->late);
        timing.bind(5, r.timing->seconds);
        timing.next();
        if (!sqlite3_changes(db.handle.get()))
            throw std::runtime_error("Conflicting attempt ID");
    }
    Statement find(
        db, "SELECT a.*, t.combo, t.early, t.late, t.seconds FROM "
            "attempts a LEFT JOIN "
            "attempt_timing t ON t.id=a.id WHERE a.id=? AND completed=1");
    find.bind(1, r.id);
    if (!find.next() || find.record() != r)
        throw std::runtime_error("Conflicting attempt ID");
    auto s = summarize(db, r.chart, r.rules, find.number(0));
    db.exec("COMMIT");
    return s;
}

void saveCourse(const fs::path &path, const std::string &id,
                const std::string &payload) {
    fs::create_directories(path.parent_path());
    Database db(path, true);
    db.exec("CREATE TABLE IF NOT EXISTS attempts(id TEXT PRIMARY KEY, payload "
            "TEXT NOT NULL)");
    Statement insert(
        db, "INSERT INTO attempts VALUES(?,?) ON CONFLICT(id) DO UPDATE SET "
            "payload=excluded.payload WHERE attempts.payload=excluded.payload");
    insert.bind(1, id);
    insert.bind(2, payload);
    insert.next();
    if (sqlite3_changes(db.handle.get()) != 1)
        throw std::runtime_error("Conflicting course attempt");
}

fs::path database() {
    auto base = std::getenv("XDG_DATA_HOME");
    if (base && fs::path(base).is_absolute())
        return fs::path(base) / "septone/history.sqlite3";
    auto home = std::getenv("HOME");
    if (!home || !fs::path(home).is_absolute())
        throw std::runtime_error("Missing history directory");
    return fs::path(home) / ".local/share/septone/history.sqlite3";
}

std::string sha256(std::string_view data) { return digest(data, "sha256"); }

std::string identity(std::string_view bytes, const std::string &expected) {
    auto sha = digest(bytes, "sha256");
    if ((expected.size() == 32 ? digest(bytes, "md5") : sha) != expected)
        throw std::runtime_error("Chart changed. Rescan tables.");
    return sha;
}

Record finish(std::string chart, uint32_t seed, int mode, bms::Mapping mapping,
              bool loss, const scoring::Result &result,
              const bms::ChartRules &rules, int gauge, int shift, bool assisted,
              size_t heads, int bottom) {
    std::random_device rng;
    Record r{
        std::format("{:08x}{:08x}{:08x}{:08x}", rng(), rng(), rng(), rng()),
        chart,
        std::time(nullptr),
        seed,
        mode,
        {},
        loss,
        result.trace.empty() ? 0 : result.trace.back().ex,
        0,
        result.lamp,
        {},
        std::string(assisted ? "assist-v2-" : "") +
            competitiveKey(rules, gauge, shift, bottom)};
    for (int lane : mapping)
        r.mapping += char('0' + lane);
    auto &timing = r.timing.emplace();
    for (auto &o : result.trace) {
        ++r.counts.at(int(o.grade));
        timing.combo = std::max<int64_t>(timing.combo, o.combo);
        // Offset is scheduled note time minus event time in microseconds.
        int64_t scheduled;
        if (o.grade != scoring::Grade::Empty &&
            !__builtin_add_overflow(o.time, o.offset, &scheduled))
            timing.seconds = std::max(timing.seconds, scheduled / 1000000);
        if (o.grade != scoring::Grade::PG)
            ++(o.offset >= 0 ? timing.early : timing.late);
    }
    // Survival failure stops the judge. The remaining heads count toward
    // result BP without adding synthetic outcomes or timing samples.
    if (result.stopped) {
        size_t judged = result.trace.size() - r.counts[5];
        if (heads > judged)
            r.counts[4] += heads - judged;
    }
    r.bp = r.counts[3] + r.counts[4] + r.counts[5];
    return r;
}

std::string Summary::heading() const {
    return previous ? "SCORE HISTORY   /   " + describe(previous->rules)
                    : "SCORE HISTORY";
}

Lines Summary::lines() const {
    if (!previous)
        return {"Unplayed"};
    static constexpr const char *lamps[] = {
        "FAILED",  "ASSIST", "EASY",    "CLEAR", "HARD",
        "EX HARD", "FC",     "PERFECT", "MAX",   "ASSIST EASY"};
    auto info = [](const Record &r) {
        auto lanes = r.mapping.substr(0, 7);
        for (auto &lane : lanes)
            ++lane;
        std::time_t t = r.utc;
        std::tm tm{};
        char date[32]{};
        if (gmtime_r(&t, &tm))
            std::strftime(date, sizeof date, "%Y-%m-%d", &tm);
        static constexpr const char *names[] = {
            "Normal", "Mirror",   "Random",  "R-Random", "S-Random",
            "Spiral", "H-Random", "All-Scr", "Random+",  "S-Random+"};
        auto name = r.mode >= 0 && r.mode < 10 ? names[r.mode] : "Unknown";
        return std::format("  {} UTC  {} {}  seed {}{}", date, name,
                           r.mode < 4 ? lanes : "", r.seed,
                           r.loss ? " LOSS" : "");
    };
    return {std::format("Previous   EX {}  BP {}  {}", previous->ex,
                        previous->bp, lamps[int(previous->lamp)]) +
                info(*previous),
            std::format("Best EX    {}", ex->ex) + info(*ex),
            std::format("Best BP    {}", bp->bp) + info(*bp),
            std::string("Best lamp  ") + lamps[int(lamp->lamp)] + info(*lamp)};
}

std::string Match::report(int ex) const {
    auto outcome = early         ? "Early exit"
                   : ex > target ? "Win"
                   : ex < target ? "Loss"
                                 : "Tie";
    return std::format("{} {} EX   {} {:+}", name, target, outcome,
                       ex - target);
}

struct MatchConflict : std::runtime_error {
    using std::runtime_error::runtime_error;
};

void saveMatch(const fs::path &path, const Record &r, const Match &m) {
    if (path.has_parent_path())
        fs::create_directories(path.parent_path());
    Database db(path, true);
    db.exec("PRAGMA synchronous=FULL; BEGIN IMMEDIATE");
    schema(db);
    db.exec(R"(CREATE TABLE IF NOT EXISTS matches(
    seq INTEGER PRIMARY KEY,id TEXT UNIQUE NOT NULL,chart TEXT NOT NULL,
    utc INTEGER NOT NULL,rules TEXT NOT NULL,ex INTEGER NOT NULL,
    opponent TEXT NOT NULL,target INTEGER NOT NULL,parameters TEXT NOT NULL,
    early INTEGER NOT NULL,report TEXT NOT NULL);
    CREATE INDEX IF NOT EXISTS chart_matches ON matches(chart,seq))");
    Statement insert(db, R"(INSERT INTO matches VALUES(NULL,?,?,?,?,?,?,?,?,?,?)
    ON CONFLICT(id) DO UPDATE SET id=excluded.id
    WHERE (chart,utc,rules,ex,opponent,target,parameters,early,report)=
    (excluded.chart,excluded.utc,excluded.rules,excluded.ex,excluded.opponent,
    excluded.target,excluded.parameters,excluded.early,excluded.report))");
    insert.bind(1, r.id);
    insert.bind(2, r.chart);
    insert.bind(3, r.utc);
    insert.bind(4, r.rules);
    insert.bind(5, r.ex);
    insert.bind(6, m.name);
    insert.bind(7, m.target);
    insert.bind(8, m.parameters);
    insert.bind(9, m.early);
    insert.bind(10, m.report(r.ex));
    insert.next();
    if (!sqlite3_changes(db.handle.get()))
        throw MatchConflict("Conflicting match ID");
    db.exec("COMMIT");
}

std::string lastMatch(const fs::path &path, const std::string &chart) {
    if (!fs::exists(path))
        return {};
    Database db(path, false);
    if (!initialized(db) ||
        !scalar(db, "SELECT count(*) FROM sqlite_master "
                    "WHERE type='table' AND name='matches'"))
        return {};
    Statement q(
        db,
        "SELECT report FROM matches WHERE chart=? ORDER BY seq DESC LIMIT 1");
    q.bind(1, chart);
    return q.next() ? q.text(0) : std::string{};
}

std::optional<int> bestFor(const fs::path &path, const std::string &chart,
                           const std::string &rules) {
    if (!fs::exists(path))
        return {};
    Database db(path, false);
    db.exec("BEGIN");
    if (!initialized(db))
        return {};
    auto best = summarize(db, chart, rules, INT64_MAX).ex;
    if (best)
        return best->ex;
    return {};
}

void Matches::submit(const fs::path &path, const Record &record,
                     const Match &match) {
    queue.emplace_back(record, match);
    retry(path);
}

void Matches::retry(const fs::path &path) {
    while (!queue.empty()) {
        try {
            saveMatch(path, queue.front().first, queue.front().second);
        } catch (const MatchConflict &) {
            conflicts.push_back(std::move(queue.front()));
            std::fprintf(stderr, "Conflicting match ID\n");
        } catch (const std::exception &e) {
            std::fprintf(stderr, "Match not saved: %s\n", e.what());
            return;
        }
        queue.pop_front();
    }
}
} // namespace history
