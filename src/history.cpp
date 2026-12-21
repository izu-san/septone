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
constexpr std::string_view prefix = "normal-ln-r";
std::string ruleKey(const bms::ChartRules &rules) {
  if (!rules.supported())
    throw std::runtime_error("Unsupported history rules");
  return std::format("{}{}-t{}", prefix, rules.rank, rules.total);
}

std::string describe(std::string_view key) {
  bms::ChartRules rules;
  auto parse = [](std::string_view part, auto &value) {
    auto end = part.data() + part.size();
    auto result = std::from_chars(part.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
  };
  auto split = key.find("-t", prefix.size());
  if (!key.starts_with(prefix) || split == key.npos ||
      !parse(key.substr(prefix.size(), split - prefix.size()), rules.rank) ||
      !parse(key.substr(split + 2), rules.total) || ruleKey(rules) != key)
    throw std::runtime_error("Unknown score rules");
  return conditions(rules);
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
    int rc = sqlite3_open_v2(path.c_str(), &db,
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
    db.check(
        sqlite3_bind_text(stmt.get(), i, s.data(), s.size(), SQLITE_TRANSIENT));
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
    auto lanes = r.mapping;
    std::ranges::sort(lanes);
    for (auto count : r.counts)
      if (count < 0 || count > INT32_MAX)
        throw std::runtime_error("Invalid judgment count");
    if (number(4) < 0 || number(4) > UINT32_MAX || number(7) < 0 ||
        number(7) > 1 || number(8) != 2 * r.counts[0] + r.counts[1] ||
        number(8) > 2000000 ||
        r.bp != r.counts[3] + r.counts[4] + r.counts[5] || number(5) < 0 ||
        number(5) > 2 || number(10) < 0 || number(10) > 8 ||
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
Summary summarize(Database &db, const std::string &chart,
                  const std::string &rules, int64_t before) {
  Statement q(db, "SELECT * FROM attempts WHERE chart=? AND rules=? "
                  "AND completed=1 AND seq<? ORDER BY seq");
  q.bind(1, chart);
  q.bind(2, rules);
  q.bind(3, before);
  Summary s;
  while (q.next()) {
    auto r = q.record();
    s.previous = r;
    if (!s.ex || s.ex->ex < r.ex)
      s.ex = r;
    if (!s.bp || s.bp->bp > r.bp)
      s.bp = r;
    if (!s.lamp || s.lamp->lamp < r.lamp)
      s.lamp = r;
  }
  return s;
}
} // namespace
std::string conditions(const bms::ChartRules &rules) {
  return "Normal LN   " + rules.label();
}

Summary read(const fs::path &path, const std::string &chart) {
  return Browser{}.read(path, chart);
}

Summary Browser::read(const fs::path &path, const std::string &chart,
                      int step) {
  if (!fs::exists(path))
    return {};
  Database db(path, false);
  db.exec("BEGIN");
  if (!initialized(db))
    return {};
  Statement count(db, "SELECT count(DISTINCT rules) FROM attempts "
                      "WHERE chart=? AND completed=1");
  count.bind(1, chart);
  if (!count.next() || !count.number(0))
    return {};
  const auto groups = count.number(0);
  if (index >= groups)
    index = 0;
  // Advance before decoding so a damaged group never traps navigation.
  if (step > 0)
    index = index == groups - 1 ? 0 : index + 1;
  if (step < 0)
    index = index == 0 ? groups - 1 : index - 1;
  Statement selected(
      db, "SELECT rules FROM attempts WHERE chart=? AND "
          "completed=1 GROUP BY rules ORDER BY max(seq) DESC LIMIT 1 OFFSET ?");
  selected.bind(1, chart);
  selected.bind(2, index);
  if (!selected.next())
    throw std::runtime_error("Missing history group");
  auto rules = selected.text(0);
  describe(rules);
  auto summary = summarize(db, chart, rules, INT64_MAX);
  summary.position = index + 1;
  summary.groups = groups;
  return summary;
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
  Statement find(db, "SELECT * FROM attempts WHERE id=? AND "
                     "completed=1");
  find.bind(1, r.id);
  if (!find.next() || find.record() != r)
    throw std::runtime_error("Conflicting attempt ID");
  auto s = summarize(db, r.chart, r.rules, find.number(0));
  db.exec("COMMIT");
  return s;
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
std::string identity(std::string_view bytes, const std::string &expected) {
  auto sha = digest(bytes, "sha256");
  if ((expected.size() == 32 ? digest(bytes, "md5") : sha) != expected)
    throw std::runtime_error("Chart changed. Rescan tables.");
  return sha;
}
Record finish(std::string chart, uint32_t seed, int mode, bms::Mapping mapping,
              bool loss, const scoring::Result &result,
              const bms::ChartRules &rules) {
  std::random_device rng;
  Record r{std::format("{:08x}{:08x}{:08x}{:08x}", rng(), rng(), rng(), rng()),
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
           ruleKey(rules)};
  for (int lane : mapping)
    r.mapping += char('0' + lane);
  for (auto &o : result.trace)
    ++r.counts.at(int(o.grade));
  r.bp = r.counts[3] + r.counts[4] + r.counts[5];
  return r;
}
std::string Summary::heading() const {
  std::string title = "H  SCORE HISTORY";
  if (previous)
    title += "   /   " + describe(previous->rules);
  if (groups > 1)
    title += std::format("   Left/Right {}/{}", position, groups);
  return title;
}
Lines Summary::lines() const {
  if (!previous)
    return {"Unplayed"};
  static constexpr const char *lamps[] = {"FAILED", "ASSIST",  "EASY",
                                          "CLEAR",  "HARD",    "EX HARD",
                                          "FC",     "PERFECT", "MAX"};
  auto info = [](const Record &r) {
    auto lanes = r.mapping.substr(0, 7);
    for (auto &lane : lanes)
      ++lane;
    std::time_t t = r.utc;
    std::tm tm{};
    char date[32]{};
    if (gmtime_r(&t, &tm))
      std::strftime(date, sizeof date, "%Y-%m-%d", &tm);
    return std::format("  {} UTC  {} {}  seed {}{}", date,
                       r.mode == 0   ? "Normal"
                       : r.mode == 1 ? "Mirror"
                                     : "Random",
                       lanes, r.seed, r.loss ? " LOSS" : "");
  };
  return {std::format("Previous   EX {}  BP {}  {}", previous->ex, previous->bp,
                      lamps[int(previous->lamp)]) +
              info(*previous),
          std::format("Best EX    {}", ex->ex) + info(*ex),
          std::format("Best BP    {}", bp->bp) + info(*bp),
          std::string("Best lamp  ") + lamps[int(lamp->lamp)] + info(*lamp)};
}
} // namespace history
