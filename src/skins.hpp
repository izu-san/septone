#pragma once
#include <SDL3/SDL.h>
#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Selection;
class TextRenderer;
struct SelectionStart;
struct ResultScores;

namespace skins {
inline constexpr std::array types{5, 6, 0, 7, 15};
int previewScene(const std::filesystem::path &, std::optional<int>);
using Values = std::map<std::string, std::string>;

struct Field {
    std::string key, label, value;
    Values labels;
    std::vector<std::string> choices;
    void change(int);
};

struct Header {
    int type = -1;
    std::vector<Field> fields;
};

struct Profile {
    std::array<std::string, 5> entries;
    std::map<std::string, Values> values;
    bool operator==(const Profile &) const = default;
};

struct Set {
    std::array<std::string, 3> paths;
    Profile profile;
    std::string entry(int) const;
    std::unique_ptr<Selection> load(int, const std::filesystem::path &, ResultScores,
                                    SelectionStart, Header *draft = nullptr) const;
    std::string read(const std::filesystem::path &);
};

struct Editor {
    explicit Editor(Set, const std::filesystem::path &);
    Set draft;
    int scene = 0, row = 0;
    std::string error;
    bool press(SDL_Scancode);
    void render(SDL_Surface *, TextRenderer &) const;
    bool applied = false;

private:
    int phase = 0, skipped = 0;
    std::filesystem::path file;
    std::string original, protection;
    Profile saved;
    std::array<std::vector<std::string>, 5> list;
    Header header;
    std::shared_ptr<SDL_Surface> preview;
    void refresh();
    void commit();
};
}
