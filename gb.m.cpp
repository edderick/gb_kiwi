#include "EmulationClock.h"
#include "Graphics.h"
#include "Cart.h"
#include "cpu.h"
#include <SDL.h>

#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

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
} // namespace

int main(int argc, char *argv[]) {
    using namespace gbemu;

    const bool original = argc == 3 && std::string(argv[1]) == "--original";
    if (argc != 2 && !original) {
        std::cout << "Usage: ./GB_Kiwi [--original] <path_to_rom>\n";
        return 1;
    }

    Cartridge cartridge;
    try {
        cartridge.load_rom(argv[argc - 1], original ? Cartridge::LoadMode::Original
                                                    : Cartridge::LoadMode::Compatible);
    } catch (const std::runtime_error &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    Controls controls;
    controls.selectForCartridge(cartridge);
    Graphics graphics;
    graphics.applyControls(controls);
    AudioOutput audio;
    CPU cpu(&cartridge, &graphics);

    using Clock = EmulationClock::Clock;
    EmulationClock pacing(Clock::now());
    constexpr unsigned batchCycles = 16384; // Check input about every 3.9 ms.
    auto &memory = cpu.memory();
    const auto saveInterval = std::chrono::seconds(5);
    auto nextSave = Clock::now() + saveInterval;
    auto save = [&]() {
        try {
            cartridge.saveBattery();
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
            const bool pressed = event.type == SDL_KEYDOWN;
            switch (event.key.keysym.sym) {
                case SDLK_LEFT:   memory.left = pressed; break;
                case SDLK_RIGHT:  memory.right = pressed; break;
                case SDLK_UP:     memory.up = pressed; break;
                case SDLK_DOWN:   memory.down = pressed; break;
                case SDLK_SPACE:  memory.select = pressed; break;
                case SDLK_RETURN: memory.start = pressed; break;
                case SDLK_x:      memory.b = pressed; break;
                case SDLK_z:      memory.a = pressed; break;
            }
        }

        bool frameReady = false;
        const auto end = memory.baseClocks() + batchCycles;
        while (memory.baseClocks() < end) {
            const auto before = memory.baseClocks();
            cpu.fetch_and_execute();
            if (memory.baseClocks() == before) {
                // STOP freezes the clock until a button wakes the CPU.
                // Yield on any non-advancing opcode so input stays responsive.
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
                pacing.reset(Clock::now(), memory.baseClocks());
                break;
            }
            frameReady = graphics.takeFrame();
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
        if (frameReady) graphics.dump_display();
    }
}
