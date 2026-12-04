#pragma once

#include "Config.hpp"

#include <Geode/utils/function.hpp>
#include <string>

namespace notify {
    // Captures the current scene, encodes it to JPEG on a worker thread and sends it
    // with the caption to every enabled service (Telegram and/or Discord).
    // Must be called on the main thread.
    void sendScreenshot(std::string caption);

    // Sends a text message (no screenshot) to every ready service. Telegram gets `telegramHtml`
    // (parse mode HTML: <u> is allowed, everything else must be escaped), Discord gets `discordText`
    // (markdown, __underline__). The callback runs on the main thread once all services answered:
    // (success, first error).
    void sendText(
        std::string telegramHtml,
        std::string discordText,
        geode::Function<void(bool, std::string)> callback
    );

    // Escapes & < > for Telegram's HTML parse mode.
    std::string escapeHtml(std::string const& text);

    // Sends a plain text message with the given credentials (the "Send test" button).
    // The callback runs on the main thread with (success, error description).
    void sendTest(
        cfg::Service service,
        std::string token,
        std::string chatID,
        geode::Function<void(bool, std::string)> callback
    );
}
