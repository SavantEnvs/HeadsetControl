// libFuzzer harness: the headsetcontrol CLI (cli/main.cpp, compiled with -Dmain=hc_main) end to end,
// against a headset whose identity, product string and HID replies come from the fuzz input
// (fake hidapi, mayhem/harness/fake_hidapi.cpp). Exercises argument parsing (sidetone/equalizer/
// parametric-EQ/colour/ANC/volume parsers), feature dispatch, every device driver's reply parsing
// and the JSON/YAML/ENV/standard output writers (which escape the device-supplied strings).
//
// Input: [fake device header, see fake_hidapi.h] then [argc:1] and per argument
// [option index:1][value len:1][value bytes], then the HID reply stream.
// Options are allow-listed: --follow (loops forever by design), --dev (raw mode), -u/--readme-helper
// (print static tables, the latter exit()s), --timeout and --test-device (process-global settings)
// are not offered, so each input's result depends only on that input.
#include "fake_hidapi.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

int hc_main(int argc, char* argv[]);

namespace {
struct Opt {
    const char* name;
    bool takes_value;
};
const Opt kOpts[] = {
    { "--sidetone", false }, { "--sidetone", true }, { "--battery", false }, { "--light", true },
    { "--light-color", true }, { "--voice-prompt", true }, { "--inactive-time", true },
    { "--chatmix", false }, { "--notificate", true }, { "--rotate-to-mute", true },
    { "--equalizer-preset", true }, { "--noise-filter", true }, { "--anc", true },
    { "--anc-startup-mode", true }, { "--anc-button-modes", true },
    { "--microphone-attachment-status", false }, { "--microphone-mute-status", false },
    { "--equalizer", true }, { "--parametric-equalizer", true },
    { "--microphone-mute-led-brightness", true }, { "--microphone-volume", true },
    { "--volume", false }, { "--volume", true }, { "--volume-limiter", true },
    { "--bt-when-powered-on", true }, { "--bt-call-volume", true }, { "--output", true },
    { "--short-output", false }, { "--capabilities", false }, { "--connected", false },
    { "--device", true }, { "--help", false }, { "--help-all", false }, { "--version", false },
};
const size_t kNOpts = sizeof(kOpts) / sizeof(kOpts[0]);
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (!fakehid::begin(data, size, nullptr, 0))
        return -1;

    std::vector<std::string> args;
    args.emplace_back("headsetcontrol");
    int n = fakehid::take_byte() % 8;
    for (int i = 0; i < n && fakehid::remaining() > 0; i++) {
        const Opt& o = kOpts[fakehid::take_byte() % kNOpts];
        std::string a = o.name;
        if (o.takes_value) {
            size_t got = 0;
            const uint8_t* v = fakehid::take_bytes(fakehid::take_byte(), &got);
            a += '=';
            a.append(reinterpret_cast<const char*>(v), strnlen(reinterpret_cast<const char*>(v), got));
        }
        args.push_back(std::move(a));
    }
    std::vector<char*> argv;
    for (auto& s : args)
        argv.push_back(s.data());
    argv.push_back(nullptr);

    (void)hc_main((int)args.size(), argv.data());
    return 0;
}
