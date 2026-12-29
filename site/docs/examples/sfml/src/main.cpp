#include <SFML/Graphics.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// On Android, SFML opens files only inside the APK, where a project run from the IDE has none.
// Reading the file with the standard library works in the IDE and in the exported app.
static std::vector<char> readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

int main() {
    sf::RenderWindow window(sf::VideoMode::getDesktopMode(), "SFML");
    window.setFramerateLimit(60);

    const std::vector<char> fontData = readFile("/system/fonts/Roboto-Regular.ttf");  // must outlive the font
    sf::Font font;
    const bool hasFont = !fontData.empty() && font.openFromMemory(fontData.data(), fontData.size());

    const std::vector<char> pictureData = readFile("assets/player.png");
    sf::Texture picture;
    const bool hasPicture = !pictureData.empty() && picture.loadFromMemory(pictureData.data(), pictureData.size());

    sf::Vector2f finger(200.f, 400.f);
    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) window.close();
            if (const auto* touch = event->getIf<sf::Event::TouchBegan>()) finger = sf::Vector2f(touch->position);
            if (const auto* touch = event->getIf<sf::Event::TouchMoved>()) finger = sf::Vector2f(touch->position);
        }

        const float unit = static_cast<float>(std::min(window.getSize().x, window.getSize().y)) / 360.f;
        window.clear(sf::Color(24, 26, 33));
        if (hasPicture) {
            sf::Sprite sprite(picture);
            sprite.setPosition(finger);
            window.draw(sprite);
        }
        if (hasFont) {
            sf::Text text(font, "Touch the screen", static_cast<unsigned>(24 * unit));
            text.setPosition(finger);
            window.draw(text);
        }
        window.display();
    }
    return 0;
}
