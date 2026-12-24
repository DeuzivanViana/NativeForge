// Pictures of the notes: importing a picked file and showing it.
#pragma once

#include <SDL3/SDL.h>

#include <string>

// Copies a picture into `target` as a JPEG of a sensible size, turned upright.
bool importPhoto(const std::string& source, const std::string& target);

// The picture as a texture, kept until another one is asked for. nullptr when it cannot be read.
SDL_Texture* photoTexture(SDL_Renderer* renderer, const std::string& path);
void forgetPhoto();
