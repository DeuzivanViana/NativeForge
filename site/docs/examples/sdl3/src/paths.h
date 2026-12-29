#pragma once
#include <SDL3/SDL.h>

#include <string>

// The full path of a file of the project, such as "assets/player.png". SDL looks for relative
// paths in the app's private folder, which is not where the project is when the IDE runs it;
// the current folder is right both in the IDE and in the exported app.
inline std::string assetPath(const std::string& relative) {
    char* folder = SDL_GetCurrentDirectory();  // ends with '/'
    std::string path = (folder != nullptr ? folder : "") + relative;
    SDL_free(folder);
    return path;
}

// A folder of this program for saves and settings. SDL_GetPrefPath ignores its arguments on
// Android, so programs run from the IDE share one folder: make one of your own inside it.
inline std::string savePath(const std::string& program, const std::string& file) {
    char* base = SDL_GetPrefPath("", "");
    const std::string folder = (base != nullptr ? base : "") + program;
    SDL_free(base);
    SDL_CreateDirectory(folder.c_str());
    return folder + "/" + file;
}
