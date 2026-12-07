#include "workload.h"
#include <cstdlib>
#include <memory>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
uint32_t count(const std::string& arg) {
    if (arg.empty() || arg.find_first_not_of("0123456789") != std::string::npos)
        throw std::invalid_argument("expected a positive decimal integer");
    const auto value = std::stoull(arg);
    if (!value || value > UINT32_MAX - 5) throw std::out_of_range("count");
    return static_cast<uint32_t>(value);
}
}
int main(int argc, char** argv) {
    try {
        uint32_t boards = 1, cycles = 500, channels = obc::channelsPerBoard;
        bool explicitCycles = false;
        std::string name = "mixed";
        std::unique_ptr<FILE, decltype(&std::fclose)> trace(nullptr, &std::fclose);
        for (int i = 1; i < argc; i += 2) {
            if (i + 1 == argc) throw std::invalid_argument("missing option value");
            const std::string opt = argv[i], value = argv[i + 1];
            if (opt == "--cycles") {
                cycles = count(value);
                explicitCycles = true;
            }
            else if (opt == "--slaves") boards = count(value);
            else if (opt == "--channels") channels = count(value);
            else if (opt == "--scenario") name = value;
            else if (opt == "--trace") {
                trace.reset(std::fopen(value.c_str(), "w"));
                if (!trace) throw std::runtime_error("cannot create cycle trace");
                std::fputs("cycle,end_us,duration_us,max_channel_growth_bytes\n", trace.get());
            } else throw std::invalid_argument("unknown option");
        }
#ifdef _WIN32
        if (_setmode(_fileno(stdout), _O_BINARY) == -1) throw std::runtime_error("binary stdout");
#endif
        const auto type = simulation::scenario(name);
        if (channels > obc::channelsPerBoard) throw std::invalid_argument("expected 1 to 4 channels");
        if (type == simulation::Scenario::showcase && !explicitCycles) cycles = 6;
        const uint8_t ch = static_cast<uint8_t>(channels);
        simulation::Run run;
        switch (boards) {
        case 1: run = simulation::exercise<1>(type, cycles, stdout, trace.get(), true, ch); break;
        case 2: run = simulation::exercise<2>(type, cycles, stdout, trace.get(), true, ch); break;
        case 4: run = simulation::exercise<4>(type, cycles, stdout, trace.get(), true, ch); break;
        default: throw std::invalid_argument("expected 1, 2 or 4 slaves");
        }
        if (std::fflush(stdout)) throw std::runtime_error("stream flush failed");
        simulation::report(stderr, name, boards, run);
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "demo: %s\n", error.what());
        return EXIT_FAILURE;
    }
}
