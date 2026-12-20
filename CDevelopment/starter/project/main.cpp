#include "Inlay.hpp"

#include <exception>
#include <iostream>

int main()
{
    try {
        Assets::setRoot(GAME_ASSET_DIR);
        Window window("My Game", 1280, 720, WindowFlags::Resizable);

        while (EventBus::PollEvents()) {
            if (Input::GetDown(KeyCode::Escape)) break;
            if (!window.beginFrame({0.04f, 0.06f, 0.1f, 1.0f})) continue;
            window.present();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
