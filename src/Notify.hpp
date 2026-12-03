#pragma once

#include "Config.hpp"

#include <Geode/utils/function.hpp>
#include <string>

namespace notify {
    // Captures the current scene, encodes it to JPEG on a worker thread and sends it
    // with the caption to every enabled service (Telegram and/or Discord).
    // Must be called on the main thread.
    void sendScreenshot(std::string caption);

    // Sends a plain text message with the given credentials (the "Send test" button).
    // The callback runs on the main thread with (success, error description).
    void sendTest(
        cfg::Service service,
        std::string token,
        std::string chatID,
        geode::Function<void(bool, std::string)> callback
    );
}
