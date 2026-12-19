#include "Cart.h"
#include "EmulationClock.h"
#include "Gba.h"
#include "Graphics.h"
#include "cpu.h"
#include <SDL.h>

#include <filesystem>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>

namespace {
class AudioOutput {
    SDL_AudioDeviceID device = 0;
    bool started = false;

public:
    AudioOutput() {
        SDL_AudioSpec spec{};
        spec.freq = gbemu::Apu::rate;
        spec.format = AUDIO_S16SYS;
        spec.channels = 2;
        spec.samples = 512;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
            device = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
        if (!device) std::cerr << "Audio unavailable: " << SDL_GetError() << '\n';
    }

    ~AudioOutput() {
        if (device) SDL_CloseAudioDevice(device);
    }

    void play(gbemu::Apu &apu) {
        constexpr unsigned bytesPerFrame = 2 * sizeof(std::int16_t);
        const auto &data = apu.buffer();
        // Prebuffer 20 ms and cap latency when catching up after a stall.
        if (device && !data.empty() && SDL_GetQueuedAudioSize(device) < gbemu::Apu::rate * bytesPerFrame / 20) {
            if (SDL_QueueAudio(device, data.data(), data.size() * sizeof(data[0])) != 0) {
                std::cerr << "Audio playback failed: " << SDL_GetError() << '\n';
                SDL_CloseAudioDevice(device);
                device = 0;
            } else if (!started && SDL_GetQueuedAudioSize(device) >= gbemu::Apu::rate * bytesPerFrame / 50) {
                SDL_PauseAudioDevice(device, 0);
                started = true;
            }
        }
        apu.clear();
    }
};
using namespace gbemu;

// Adapt the original CPU and LCD to the same input and frame loop as Advance.
struct GameBoy {
    Cartridge &cart;
    Graphics &graphics;
    CPU cpu{&cart, &graphics};

    auto baseClocks() { return cpu.memory().baseClocks(); }
    Apu &apu() { return cpu.memory().apu(); }
    void saveBattery() { cart.saveBattery(); }
    void keys(unsigned mask) {
        auto &m = cpu.memory();
        m.a = mask & 1;
        m.b = mask & 2;
        m.select = mask & 4;
        m.start = mask & 8;
        m.right = mask & 16;
        m.left = mask & 32;
        m.up = mask & 64;
        m.down = mask & 128;
    }
    void step() { cpu.fetch_and_execute(); }
    bool takeFrame() { return graphics.takeFrame(); }
};

template<class Machine>
int run(Machine &memory, Graphics &graphics, Controls &controls) {
    graphics.applyControls(controls);
    AudioOutput audio;
    unsigned pressed = 0;
    constexpr SDL_Keycode buttons[] = {SDLK_z, SDLK_x, SDLK_SPACE, SDLK_RETURN, SDLK_RIGHT,
                                       SDLK_LEFT, SDLK_UP, SDLK_DOWN, SDLK_s, SDLK_a};
    using Clock = EmulationClock::Clock;
    EmulationClock pacing(Clock::now());
    constexpr unsigned batchCycles = 16384; // Check input about every 3.9 ms.
    const auto saveInterval = std::chrono::seconds(5);
    auto nextSave = Clock::now() + saveInterval;
    auto save = [&]() {
        try {
            memory.saveBattery();
            return true;
        } catch (const std::runtime_error &error) {
            std::cerr << error.what() << '\n';
            return false;
        }
    };

    while (true) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) return save() ? 0 : 1;
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_EXPOSED)
                graphics.present();
            const int previousSpeed = controls.speed;
            if (controls.handle(event)) {
                if (controls.speed != previousSpeed) {
                    pacing.setSpeed(controls.speed, Clock::now(), memory.baseClocks());
                    memory.apu().setClockHz(pacing.hz());
                }
                graphics.applyControls(controls);
                continue;
            }
            if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) continue;
            for (unsigned i=0; i<std::size(buttons); ++i) {
                if (event.key.keysym.sym != buttons[i]) continue;
                if (event.type == SDL_KEYDOWN) pressed |= 1u << i;
                else pressed &= ~(1u << i);
                memory.keys(pressed);
            }
        }

        bool frameReady = false;
        const auto end = memory.baseClocks() + batchCycles;
        while (memory.baseClocks() < end) {
            const auto before = memory.baseClocks();
            memory.step();
            if (!std::is_same_v<Machine, Gba> && memory.baseClocks() == before) {
                // STOP freezes the clock until a button wakes the CPU.
                // Yield on any non-advancing opcode so input stays responsive.
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
                pacing.reset(Clock::now(), memory.baseClocks());
                break;
            }
            frameReady = memory.takeFrame();
            if (frameReady) break;
        }

        memory.apu().applyVolume(controls.volume);
        audio.play(memory.apu());
        if (Clock::now() >= nextSave) {
            save();
            nextSave = Clock::now() + saveInterval;
        }
        const auto now = Clock::now();
        const auto target = pacing.deadline(memory.baseClocks(), now);
        if (target > now) std::this_thread::sleep_until(target);
        if (frameReady) {
            if constexpr (std::is_same_v<Machine, Gba>) graphics.showAdvance(memory.pixels());
            else graphics.dump_display();
        }
    }
}
} // namespace

int main(int argc, char *argv[]) {
    using namespace gbemu;

    const bool original = argc == 3 && std::string(argv[1]) == "--original";
    if (argc != 2 && !original) {
        std::cout << "Usage: ./GB_Kiwi [--original] <path_to_rom>\n";
        return 1;
    }

    try {
        const std::string path = argv[argc - 1];
        const auto extension = std::filesystem::path(path).extension().string();
        Controls controls;
        if (SDL_strcasecmp(extension.c_str(), ".gba") == 0) {
            auto machine = std::make_unique<Gba>(path);
            controls.advance = controls.nativeColor = true;
            Graphics graphics(Graphics::Display::Window, true);
            return run(*machine, graphics, controls);
        }
        Cartridge cartridge;
        cartridge.load_rom(path, original ? Cartridge::LoadMode::Original
                                          : Cartridge::LoadMode::Compatible);
        controls.selectForCartridge(cartridge);
        Graphics graphics;
        GameBoy machine{cartridge, graphics};
        return run(machine, graphics, controls);
    } catch (const std::runtime_error &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
