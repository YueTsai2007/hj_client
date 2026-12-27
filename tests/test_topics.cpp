#include "topics.h"
#include "rm2027/api/detail/registry.h"

#include <cstdio>
#include <set>
#include <string>

int main() {
    std::set<std::string> remaining;
    for (const auto &spec : topics::kSpecs) {
        if (!remaining.insert(spec.topic).second) {
            std::fprintf(stderr, "Duplicate topic: %s\n", spec.topic);
            return 1;
        }
    }

    bool valid = true;
    std::size_t count = 0;
    const auto *table = rm2027::messageTable(&count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto &desc = table[i];
        if (desc.direction != rm2027::Direction::ServerToClient) continue;
        const auto hz = topics::hz(desc.name);
        if (!remaining.erase(desc.name) || hz != desc.default_hz ||
            (hz == 0) != bool(desc.triggered)) {
            std::fprintf(stderr, "Downlink mismatch: %s (%d Hz, expected %g)\n",
                         desc.name, hz, desc.default_hz);
            valid = false;
        }
        if (desc.default_hz > 0 && topics::timeoutMs(desc.name) * desc.default_hz <= 1000) {
            std::fprintf(stderr, "Expires within one send period: %s\n", desc.name);
            valid = false;
        }
    }
    for (const auto &name : remaining)
        std::fprintf(stderr, "Unexpected client topic: %s\n", name.c_str());
    return valid && remaining.empty() ? 0 : 1;
}
