#include "gpu.hpp"
#include "bitmap_font.hpp"
#include "selection.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace skin {
namespace {
void require(bool ok) {
    if (!ok)
        throw std::runtime_error("invalid BMFont field or page");
}

int integer(std::string_view field) {
    int n{};
    auto [end, err] =
        std::from_chars(field.data(), field.data() + field.size(), n);
    require(err == std::errc{} && end == field.data() + field.size() &&
            n >= -65536 && n <= 0x10ffff);
    return n;
}

std::string_view field(std::string_view line, std::string_view key) {
    auto pos = line.find(key);
    require(pos != line.npos);
    line.remove_prefix(pos + key.size());
    return line.substr(0, line.find_first_of(" \t\r"));
}
} // namespace

BitmapFont::BitmapFont(const std::filesystem::path &file) {
    try {
        namespace fs = std::filesystem;
        require(fs::file_size(file) <= 16 * 1024 * 1024);
        std::ifstream input(file);
        int base = 0, vertical = 0, pageCount = 0;
        for (std::string line; std::getline(input, line);) {
            require(line.size() <= 8192 && !line.contains('\0'));
            auto num = [&](std::string_view name) {
                return integer(field(line, name));
            };
            if (line.starts_with("info ")) {
                // Quoted face names can contain strings that look like fields.
                bool quoted = false;
                for (char &c : line) {
                    if (c == '"')
                        quoted = !quoted;
                    else if (quoted)
                        c = '_';
                }
                require(!quoted);
                size = num(" size=");
                if (line.contains(" padding=")) {
                    auto padding = field(line, " padding=");
                    int values[4]{};
                    for (int i = 0; i < 4; ++i) {
                        auto sep = padding.find(',');
                        require((sep == padding.npos) == (i == 3));
                        values[i] = integer(padding.substr(0, sep));
                        if (i < 3)
                            padding.remove_prefix(sep + 1);
                    }
                    vertical = values[0] + values[2];
                    left = values[3];
                    right = values[1];
                }
            } else if (line.starts_with("common ")) {
                base = num(" base=");
                pageCount = num(" pages=");
                require(!line.contains(" packed=") || num(" packed=") == 0);
            } else if (line.starts_with("page ")) {
                auto start = line.find(" file=\"");
                require(start != line.npos);
                start += 7;
                auto end = line.find('"', start);
                require(end != line.npos);
                fs::path name = line.substr(start, end - start);
                require(!name.has_parent_path() &&
                        (name.extension() == ".png" ||
                         name.extension() == ".tga") &&
                        pages.size() < 256);
                auto path = file.parent_path() / name;
                require(fs::is_regular_file(fs::symlink_status(path)));
                int id = num(" id=");
                require(id >= 0 && id < pageCount);
                require(pages.emplace(id, Page{path.string(), {}}).second);
            } else if (line.starts_with("char ")) {
                int code = num(" id=");
                Letter g{num(" x="),        num(" y="),       num(" width="),
                         num(" height="),   num(" xoffset="), num(" yoffset="),
                         num(" xadvance="), num(" page=")};
                require(code >= 0 && g.x >= 0 && g.y >= 0 && g.width >= 0 &&
                        g.height >= 0 && letters.size() < 65536);
                letters[code] = g;
            } else if (line.starts_with("kerning ")) {
                require(kerning.size() < 65536);
                kerning[{num(" first="), num(" second=")}] = num(" amount=");
            }
        }
        require(input.eof() && size > 0 && !letters.empty() && !pages.empty() &&
                pageCount == int(pages.size()));
        int cap = 0;
        for (char c : std::string_view("MNBDCEFKAGHIJLOPQRSTUVWXYZ")) {
            if (auto i = letters.find(c); i != letters.end()) {
                cap = i->second.height;
                break;
            }
        }
        ascent = base - (cap ? cap - vertical : size);
        auto &last = pages.rbegin()->second;
        last.sheet.emplace(last.path, remainingPixels);
        remainingPixels -= last.sheet->pixels.size();
        if (last.sheet->pixels.empty())
            throw std::runtime_error(
                "Cannot decode bitmap page or pixel budget exceeded: " +
                last.path);
        valid = true;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Cannot load bitmap font %s: %s\n", file.c_str(),
                     e.what());
    }
}

std::optional<TextMetrics> BitmapFont::draw(const std::string &text,
                                            const TextStyle &style,
                                            Target target, SDL_FRect clip) {
    if (!valid)
        return {};
    auto [x, y, w, h] = style.box;
    float scale = float(style.size > 0 ? style.size : size) / size;
    float pen = 0, width = 0;

    struct Positioned {
        const Letter *g;
        float x;
    };

    std::vector<Positioned> line;
    int previous = -1;
    auto str = text.c_str();
    while (*str) {
        int code = SDL_StepUTF8(&str, nullptr);
        auto it = letters.find(code);
        if (it == letters.end()) {
            if (!reportedMissing)
                std::fprintf(
                    stderr,
                    "Missing bitmap glyph U+%04X in %s, using system font for line\n",
                    unsigned(code), style.font.c_str());
            reportedMissing = true;
            return {};
        }
        auto &g = it->second;
        if (line.empty())
            pen = -g.left - left;
        if (auto k = kerning.find({previous, code}); k != kerning.end())
            pen += k->second;
        float next = std::max(width, pen + g.left + g.width - right);
        if (code == 32 && !g.width && !*str)
            next = std::max(width, pen + g.advance);
        if (style.overflow == 2 && next * scale > w)
            break;
        if (g.width && g.height) {
            auto p = pages.find(g.page);
            if (p == pages.end()) {
                valid = false;
                std::fprintf(stderr, "Unknown bitmap font page %d\n", g.page);
                return {};
            }
            auto &page = p->second;
            if (!page.sheet) {
                page.sheet.emplace(page.path, remainingPixels);
                remainingPixels -= page.sheet->pixels.size();
            }
            if (page.sheet->pixels.empty()) {
                valid = false;
                std::fprintf(
                    stderr,
                    "Cannot decode bitmap page or pixel budget exceeded: %s\n",
                    page.path.c_str());
                return {};
            }
            if (g.x + g.width > page.sheet->width ||
                g.y + g.height > page.sheet->height) {
                valid = false;
                std::fprintf(stderr, "Invalid bitmap glyph on page %s\n",
                             page.path.c_str());
                return {};
            }
        }
        line.push_back({&g, pen + g.left});
        width = next;
        pen += g.advance;
        previous = code;
    }
    float sx = style.overflow == 1 && width * scale > w ? w / width : scale;
    float origin = x - width * sx *
                           (style.align == 2   ? 1.f
                            : style.align == 1 ? .5f
                                               : 0.f);
    if (sx < scale) {
        // GlyphLayout remeasures the shrunken line in single precision before
        // aligning it. BitmapFontCache then accumulates the scaled advances.
        float step = sx * target.scaleX;
        float previous = 0, cursor = 0, extent = 0;
        for (auto &letter : line) {
            float pos = letter.x - letter.g->left;
            letter.x = (pos - previous) * step;
            previous = pos;
            cursor += letter.x;
            extent = std::max(
                extent,
                cursor + (letter.g->left + letter.g->width - right) * step);
        }
        cursor = x * target.scaleX - extent * (style.align == 2   ? 1.f
                                               : style.align == 1 ? .5f
                                                                  : 0.f);
        for (auto &letter : line) {
            cursor += letter.x;
            letter.x = (cursor + letter.g->left * step) / target.scaleX;
        }
    } else {
        for (auto &letter : line)
            letter.x = origin + letter.x * sx;
    }
    Element q{};
    q.tint = style.color;
    q.clip = clip;
    q.filter = true;
    // BitmapFontCache submits each atlas page as a separate batch.
    std::stable_sort(line.begin(), line.end(),
                     [](auto a, auto b) { return a.g->page < b.g->page; });
    for (auto [letter, pos] : line) {
        auto &g = *letter;
        if (!g.width || !g.height)
            continue;
        q.x = pos;
        q.y = y + h + (ascent - g.top - g.height) * scale;
        q.w = g.width * sx;
        q.h = g.height * scale;
        q.sx = g.x;
        q.sy = g.y;
        q.sw = g.width;
        q.sh = g.height;
        if (target.gpu)
            target.gpu->retain(*pages.at(g.page).sheet);
        target.draw(*pages.at(g.page).sheet, q, false,
                    &*pages.rbegin()->second.sheet);
    }
    return TextMetrics{origin, width * sx, line.size(), 0};
}
} // namespace skin
