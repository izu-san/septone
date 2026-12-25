#include "obs.hpp"
#include <algorithm>
#include <cctype>
#include <nlohmann/json.hpp>
#include <sqlite3.h>

namespace obs {
std::string_view option(int mode) {
    static constexpr std::array names{"OFF",    "MIRROR",   "RANDOM",  "R-RANDOM",  "S-RANDOM",
                                      "SPIRAL", "H-RANDOM", "ALL-SCR", "RANDOM-EX", "S-RANDOM-EX"};
    return names.at(mode);
}

int clearId(int lamp) {
    static constexpr std::array ids{1, 3, 4, 5, 6, 7, 8, 9, 10, 2};
    return ids.at(lamp);
}

namespace {
int expired(void *limit) {
    return Clock::now() >= *static_cast<Clock::time_point *>(limit);
}

nlohmann::json plays(sqlite3 *db, const std::string &hash) {
    constexpr auto sql =
        "SELECT utc,ex,pg+great+good+bad+miss,bp,lamp,mode FROM attempts INDEXED BY chart_history "
        "WHERE chart=? AND completed=1 ORDER BY seq DESC LIMIT 100";
    sqlite3_stmt *raw = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK) {
        throw std::runtime_error("History unavailable");
    }
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(raw, sqlite3_finalize);
    sqlite3_bind_text(raw, 1, hash.c_str(), -1, SQLITE_STATIC);
    auto rows = nlohmann::json::array();
    auto value = [raw](int i) { return sqlite3_column_int64(raw, i); };
    int result;
    while ((result = sqlite3_step(raw)) == SQLITE_ROW) {
        rows.push_back({{"date", value(0)},
                        {"exscore", value(1)},
                        {"notes", value(2)},
                        {"minbp", value(3)},
                        {"clear", clearId(value(4))},
                        {"randomOption", option(value(5))},
                        {"bestOnly", false}});
    }
    if (result != SQLITE_DONE) {
        throw std::runtime_error("History interrupted");
    }
    std::reverse(rows.begin(), rows.end());
    return rows;
}
}

std::optional<int> bestScore(const std::filesystem::path &path, const std::string &hash) {
    std::error_code error;
    if (!std::filesystem::exists(path, error) && !error) {
        return 0;
    }
    sqlite3 *raw = nullptr;
    auto deadline = Clock::now() + std::chrono::milliseconds(100);
    auto code =
        sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW, nullptr);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    if (code != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_progress_handler(raw, 500, expired, &deadline);
    constexpr auto sql = "SELECT max(ex) FROM attempts INDEXED BY chart_history "
                         "WHERE chart=?1 AND completed=1 AND rules=(SELECT rules FROM attempts "
                         "INDEXED BY chart_history WHERE chart=?1 AND completed=1 AND "
                         "rules NOT LIKE 'assist-%' ORDER BY seq DESC LIMIT 1)";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(raw, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(stmt, sqlite3_finalize);
    sqlite3_bind_text(stmt, 1, hash.c_str(), -1, SQLITE_STATIC);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        return std::nullopt;
    }
    return std::clamp(sqlite3_column_int(stmt, 0), 0, 2000000);
}

nlohmann::json historyJson(const std::filesystem::path &path, std::string hash) {
    nlohmann::json data = {{"sha256", hash}, {"plays", nlohmann::json::array()}};
    if (!std::filesystem::exists(path)) {
        return data;
    }
    std::ranges::transform(hash, hash.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
    sqlite3 *raw = nullptr;
    auto deadline = Clock::now() + std::chrono::milliseconds(100);
    auto code =
        sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW, nullptr);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    if (code != SQLITE_OK) {
        throw std::runtime_error("Cannot open history");
    }
    sqlite3_progress_handler(raw, 500, expired, &deadline);
    data["plays"] = plays(raw, hash);
    return data;
}
} // namespace obs
