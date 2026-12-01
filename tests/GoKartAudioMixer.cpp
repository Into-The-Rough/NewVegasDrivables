#include "../audio/VehicleAudioMixer.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv)
{
    assert(argc == 2);
    std::ifstream file(argv[1]);
    assert(file);
    std::string text((std::istreambuf_iterator<char>(file)), {});
    const std::string section = "[AudioProfile engine]";
    auto start = text.find(section);
    assert(start != std::string::npos);
    text.replace(start, section.size(), "[AudioProfile.kart]");
    VehicleAudio::ParseResult parsed;
    assert(VehicleAudio::ParseProfileText(text.c_str(), parsed));
    assert(parsed.rejected.empty() && parsed.profiles.size() == 1 && parsed.unknownKeys == 0);
    auto& profile = parsed.profiles[0];
    assert(profile.engineGainDb == -4);
    VehicleAudio::Mixer mixer;
    mixer.Begin(&profile, false, false, false);
    std::cout << "frame,slot,path,gain,pitch\n";
    for (int frame = 0; frame < 1200; ++frame) {
        float t = frame / 50.0f;
        float fraction = t < 3 ? 0 : t < 11 ? (t-3)/8 : t < 14 ? 1 : t < 22 ? (22-t)/8 : 0;
        VehicleAudio::Controls input;
        input.dt = .02f;
        input.rpm = 1800 + 7700*fraction;
        input.throttle = t >= 3 && t < 14 ? 1 : 0;
        input.torqueNorm = input.throttle;
        VehicleAudio::Frame output;
        mixer.Update(input, output);
        float total = 0;
        for (int slot = 0; slot < VehicleAudio::kMaxVoices; ++slot) {
            auto& voice = output.voices[slot];
            if (!voice.active || !voice.path || voice.gain <= 0) continue;
            assert(std::isfinite(voice.gain) && voice.gain <= 1);
            assert(voice.speed >= profile.pitchMin-.001f && voice.speed <= profile.pitchMax+.001f);
            total += voice.gain;
            std::cout << frame << ',' << slot << ',' << voice.path << ',' << voice.gain << ',' << voice.speed << '\n';
        }
        if (frame > 20) assert(total > .05f);
    }
    std::cerr << "PASS: production parser and mixer, 24-second idle/accelerate/hold/coast cycle, bounded gains/pitch, no silent gaps\n";
}
