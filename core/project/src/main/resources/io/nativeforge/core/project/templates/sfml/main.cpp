#include <SFML/Graphics.hpp>

#include <algorithm>
#include <cmath>

int main() {
    sf::RenderWindow window(sf::VideoMode::getDesktopMode(), "@PROJECT_NAME@");
    window.setFramerateLimit(60);

    sf::CircleShape shape;
    shape.setFillColor(sf::Color(152, 195, 121));
    sf::Vector2f direction(0.8f, 0.6f);
    sf::Clock clock;

    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) window.close();
        }

        // Sizes follow the screen's short side, so the ball looks the same on every phone.
        const sf::Vector2f size(window.getSize());
        const float unit = std::min(size.x, size.y) / 360.f;
        const float radius = 24.f * unit;
        shape.setRadius(radius);
        sf::Vector2f position = shape.getPosition() + direction * (180.f * unit * clock.restart().asSeconds());
        if (position.x < 0) direction.x = std::abs(direction.x);
        if (position.x > size.x - 2 * radius) direction.x = -std::abs(direction.x);
        if (position.y < 0) direction.y = std::abs(direction.y);
        if (position.y > size.y - 2 * radius) direction.y = -std::abs(direction.y);
        shape.setPosition(position);

        window.clear(sf::Color(24, 26, 33));
        window.draw(shape);
        window.display();
    }
    return 0;
}
