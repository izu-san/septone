#include <SDL3/SDL.h>
#include <sanitizer/allocator_interface.h>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

static void sample(const char *screen, unsigned index) {
    std::ifstream rollup("/proc/self/smaps_rollup");
    std::string name, line;
    long rss = -1, anon = -1, file = -1, shared = -1;
    while (rollup >> name) {
        if (name == "Swap:") {
            long swap;
            if (!(rollup >> swap)) {
                throw std::runtime_error("Cannot read swap");
            }

            fprintf(stderr, "SWAP %ld\n", swap);
        }
        if (name == "Rss:") {
            rollup >> rss;
        }
        if (name == "Pss_Anon:") {
            rollup >> anon;
        }
        if (name == "Pss_File:") {
            rollup >> file;
        }
        if (name == "Pss_Shmem:") {
            rollup >> shared;
        }
        std::getline(rollup, line);
    }
    if (rss < 0 || anon < 0 || file < 0 || shared < 0) {
        throw std::runtime_error("Missing smaps fields");
    }

    fprintf(stderr, "MEM %s %u %llu %ld %ld %ld %ld %zu %zu\n", screen, index,
            (unsigned long long)SDL_GetTicks(), rss, anon, file, shared,
            __sanitizer_get_current_allocated_bytes() / 1024, __sanitizer_get_heap_size() / 1024);
}
