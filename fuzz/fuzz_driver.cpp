// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone deterministic fuzz driver for environments without libFuzzer (for example Xcode's
// clang). Build with sanitizers:
//   clang++ -std=c++11 -O1 -g -fsanitize=address,undefined -Icore \
//     fuzz/fuzz_driver.cpp fuzz/fuzz_adv360_layout.cpp core/*.cpp -o build/fuzz_driver
//   ./build/fuzz_driver 5000
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

namespace {

struct Rng {
    uint64_t state;
    explicit Rng(uint64_t seed) : state(seed ? seed : 1) {}
    uint64_t next() {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return state * 2685821657736338717ULL;
    }
    size_t range(size_t n) { return static_cast<size_t>(next() % n); }
};

std::string mutate(Rng &rng, const std::string &seed) {
    std::string out = seed;
    const size_t ops = 1 + rng.range(12);
    static const char interesting[] = "[]{}<>()=*+->\r\n\t\0\xef\xbb\xbf";
    const size_t interesting_len = sizeof(interesting) - 1;
    for (size_t i = 0; i < ops; ++i) {
        const size_t kind = rng.range(3);
        if (kind == 0 && !out.empty()) {
            out.erase(rng.range(out.size()), 1);
        } else if (kind == 1) {
            const size_t pos = out.empty() ? 0 : rng.range(out.size() + 1);
            out.insert(pos, 1, interesting[rng.range(interesting_len)]);
        } else if (!out.empty()) {
            out[rng.range(out.size())] = static_cast<char>(rng.range(256));
        }
        if (out.size() > 4096) out.resize(4096);
    }
    return out;
}

} // namespace

int main(int argc, char **argv) {
    const int iterations = argc > 1 ? std::atoi(argv[1]) : 2000;
    std::vector<std::string> seeds;
    seeds.push_back("");
    seeds.push_back("<base>\r\n[a]>[b]\r\n");
    seeds.push_back("[IND1]>[caps][1][2][3]\r\n");
    seeds.push_back("profile=1\nstatus=2\n");
    seeds.push_back("{lctr}{hk4}>{a}{b}{s5}{x2}{d100}{dran}{-a}{+b}\n");
    seeds.push_back("[a]>[a][t&h200][lctr]\n");
    seeds.push_back("[kp-escape]>[F1]\r\n[menu]>[a]\r\n{lalt}{kp-a}>{speed3}{h}\r\n*[b]>[c]");
    seeds.push_back("fn [mute]>[vol-]\r\nfn {lctrl}{q}>{s5}{x2}{-lshift}{a}{+lshift}\r\n[a]>[b]\r\n[a]>[c]");
    seeds.push_back("[lpedal]>[a]\r\n{mpedal}>{-lctrl}{c}{+lctrl}\r\n[rpedal]>\r\n[lpedal]>[b]");
    Rng rng(0x9e3779b97f4a7c15ULL);
    for (int i = 0; i < iterations; ++i) {
        const std::string &seed = seeds[static_cast<size_t>(i) % seeds.size()];
        const std::string input = (i < static_cast<int>(seeds.size())) ? seed : mutate(rng, seed);
        if (LLVMFuzzerTestOneInput(reinterpret_cast<const uint8_t *>(input.data()),
                                   input.size()) != 0) {
            std::fprintf(stderr, "fuzz invariant failed at iteration %d\n", i);
            return 1;
        }
    }
    std::printf("fuzz_driver OK: %d iterations\n", iterations);
    return 0;
}
