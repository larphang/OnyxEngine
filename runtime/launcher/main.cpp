#include "engine.hpp"

#include <iostream>

int main(int argc, const char* argv[]) {
    std::filesystem::path gameFolder;
    if (argc == 2) {
        gameFolder = argv[1];
    }

    if (!(argc == 2 ? gEngine.init(gameFolder) : gEngine.init())) {
        gEngine.shutdown();
        return -1;
    }

    gEngine.run();
    gEngine.shutdown();

    return 0;
}
