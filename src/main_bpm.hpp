#pragma once
#include <bit>
#include <cstdint>
#include <iterator>
#include <list>
#include <map>
#include <stdexcept>
#include <vector>

namespace play::detail {
// Only needed when several tempos share the largest judgment count.
// LaneRenderer takes the first maximum in Java 21 HashMap<Double,...>
// iteration order. A crowded bucket can move its red-black root to the
// front, even if the tempo that caused the change has no notes.
class TempoOrder {
    struct Entry {
        double bpm;
        int32_t hash;
        Entry *parent{}, *child[2]{};
        bool red{};
        std::list<Entry>::iterator position;
    };

    struct Bucket {
        Bucket() = default;
        Bucket(const Bucket &) = delete;
        Bucket(Bucket &&) = default;
        std::list<Entry> entries;
        Entry *root{};

        void rotate(Entry *lower, int side) {
            auto *upper = lower->child[side];
            auto *middle = upper->child[!side];
            lower->child[side] = middle;
            if (middle) {
                middle->parent = lower;
            }

            auto *parent = lower->parent;
            if (parent) {
                parent->child[parent->child[1] == lower] = upper;
            } else {
                root = upper;
            }
            upper->parent = parent;
            upper->child[!side] = lower;
            lower->parent = upper;
        }

        // Returns the original insertion parent for the iteration list.
        Entry *insert(Entry *node) {
            Entry *parent = nullptr;
            Entry **link = &root;
            while (*link) {
                parent = *link;
                bool right = node->hash == parent->hash ? node->bpm > parent->bpm
                                                        : node->hash > parent->hash;
                link = &parent->child[right];
            }
            *link = node;
            node->parent = parent;
            node->child[0] = node->child[1] = nullptr;
            node->red = true;
            while (node->parent && node->parent->red) {
                auto *p = node->parent;
                auto *g = p->parent;
                int side = g->child[1] == p;
                auto *uncle = g->child[!side];
                if (uncle && uncle->red) {
                    p->red = uncle->red = false;
                    g->red = true;
                    node = g;
                    continue;
                }

                if (p->child[!side] == node) {
                    rotate(p, !side);
                }
                g->red = true;
                g->child[side]->red = false;
                rotate(g, side);
                break;
            }

            root->red = false;
            return parent;
        }

        void build() {
            root = nullptr;
            for (auto &e : entries) {
                insert(&e);
            }
            entries.splice(entries.begin(), entries, root->position);
        }

        void add(double bpm, int32_t hash, size_t capacity) {
            auto &e = entries.emplace_back();
            e.bpm = bpm;
            e.hash = hash;
            e.position = std::prev(entries.end());
            if (root) {
                auto *parent = insert(&e);
                entries.splice(std::next(parent->position), entries, e.position);
                entries.splice(entries.begin(), entries, root->position);
            } else if (capacity >= 64 && entries.size() > 8) {
                build();
            }
        }
    };

    std::vector<Bucket> bins{16};
    size_t size{};

    void grow() {
        size_t count = bins.size();
        bins.resize(2 * count);
        for (size_t i = 0; i < count; ++i) {
            auto &low = bins[i], &high = bins[i + count];
            for (auto it = low.entries.begin(); it != low.entries.end();) {
                auto current = it++;
                if (current->hash & count) {
                    high.entries.splice(high.entries.end(), low.entries, current);
                }
            }

            if (!low.root || high.entries.empty()) {
                continue;
            }

            if (low.entries.empty()) {
                high.root = low.root;
                low.root = nullptr;
                continue;
            }

            low.root = nullptr;
            if (low.entries.size() > 6) {
                low.build();
            }

            if (high.entries.size() > 6) {
                high.build();
            }
        }
    }

public:
    void add(double bpm) {
        auto bits = std::bit_cast<uint64_t>(bpm);
        uint32_t hash = uint32_t(bits) ^ uint32_t(bits >> 32);
        hash ^= hash >> 16;
        auto &bin = bins[hash & (bins.size() - 1)];
        bin.add(bpm, std::bit_cast<int32_t>(hash), bins.size());
        ++size;
        if (size > bins.size() * 3 / 4 || (bins.size() < 64 && bin.entries.size() > 8)) {
            grow();
        }
    }

    double first(const std::map<double, int> &counts, int maximum) const {
        for (auto &bin : bins) {
            for (auto &e : bin.entries) {
                if (counts.at(e.bpm) == maximum) {
                    return e.bpm;
                }
            }
        }
        throw std::logic_error("Missing main tempo");
    }
};
} // namespace play::detail
