#pragma once
#include "diagnostics.hpp"

namespace diagnostics {
struct Packet {
    Context id;
    int64_t utcUs, elapsedUs;
    uint64_t dropped;
    Event event;
    int64_t value;
};

void writeJournal(int socket);
}
