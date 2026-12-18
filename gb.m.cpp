#include "Graphics.h"
#include "Cart.h"
#include "cpu.h"
#include <SDL.h>

#include <iostream>
#include <stdexcept>

int main(int argc, char *argv[]) {
    using namespace gbemu;

    if (argc != 2) {
        std::cout << "Usage: ./GB_Kiwi <path_to_rom>\n";
        return 1;
    }

    Cartridge cartridge;
    try {
        cartridge.load_rom(argv[1]);
    } catch (const std::runtime_error &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    Graphics graphics;
    CPU cpu(&cartridge, &graphics);

    constexpr unsigned batchCycles = 16384; // Check input about every 3.9 ms.
    auto &buttons = cpu.memory();

    while (true) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) return 0;
            if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) continue;
            const bool pressed = event.type == SDL_KEYDOWN;
            switch (event.key.keysym.sym) {
                case SDLK_LEFT:   buttons.left = pressed; break;
                case SDLK_RIGHT:  buttons.right = pressed; break;
                case SDLK_UP:     buttons.up = pressed; break;
                case SDLK_DOWN:   buttons.down = pressed; break;
                case SDLK_SPACE:  buttons.select = pressed; break;
                case SDLK_RETURN: buttons.start = pressed; break;
                case SDLK_x:      buttons.b = pressed; break;
                case SDLK_z:      buttons.a = pressed; break;
            }
        }

        bool frameReady = false;
        const auto end = cpu.CLK + batchCycles;
        while (cpu.CLK < end) {
            const auto before = cpu.CLK;
            cpu.fetch_and_execute();
            if (cpu.CLK == before) break;
            frameReady = graphics.takeFrame();
            if (frameReady) break;
        }

        if (frameReady) graphics.dump_display();
    }
}
