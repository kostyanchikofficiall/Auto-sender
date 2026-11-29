#pragma once

#include <Geode/utils/function.hpp>
#include <string>

namespace telegram {
    // Captures the current scene, encodes it to JPEG on a worker thread
    // and sends it to the configured channel with the given caption.
    // Must be called on the main thread.
    void sendScreenshot(std::string caption);

    // Sends a plain text message with the given credentials (used by the "Test" button).
    // The callback runs on the main thread with (success, error description).
    void sendTestMessage(
        std::string token,
        std::string chatID,
        geode::Function<void(bool, std::string)> callback
    );
}
