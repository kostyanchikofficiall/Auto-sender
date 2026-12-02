#pragma once

#include "Config.hpp"

#include <Geode/utils/function.hpp>
#include <string>

namespace notify {
    void sendScreenshot(std::string caption);

    void sendTest(
        cfg::Service service,
        std::string token,
        std::string chatID,
        geode::Function<void(bool, std::string)> callback
    );
}