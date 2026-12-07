#pragma once

#include "Config.hpp"

#include <Geode/utils/function.hpp>
#include <optional>
#include <string>
#include <vector>

namespace notify {
    // One destination. Telegram: "chatId" or "chatId#topicId" (a topic of a forum chat);
    // Discord: a channel id.
    struct Target {
        cfg::Service service;
        std::string chat;
        bool silent = false; // no notification sound (quiet hours)
        int quiet = 0;       // quiet-hours choice of the rule that picked it (see routes::Rule::quiet)
    };

    // Captures the current scene, encodes it to JPEG on a worker thread and sends it
    // with the caption to every enabled service (Telegram and/or Discord).
    // Must be called on the main thread.
    // `followup` (optional) is a text message sent right after the photo, in the same queue
    // (Telegram gets HTML, Discord plain markdown).
    struct Followup {
        std::string telegramHtml;
        std::string discordText;
    };
    // `targets` (optional): only these destinations; without it every ready service and channel
    // of the Services tab is used.
    void sendScreenshot(
        std::string caption, std::optional<Followup> followup = std::nullopt,
        std::optional<std::vector<Target>> targets = std::nullopt
    );

    // Sends a text message (no screenshot) to every ready service. Telegram gets `telegramHtml`
    // (parse mode HTML: <u> is allowed, everything else must be escaped), Discord gets `discordText`
    // (markdown, __underline__). The callback runs on the main thread once all services answered:
    // (success, first error).
    void sendText(
        std::string telegramHtml,
        std::string discordText,
        geode::Function<void(bool, std::string)> callback
    );

    // Same as sendText, to the given destinations only.
    void sendTextTo(
        std::vector<Target> targets,
        std::string telegramHtml,
        std::string discordText,
        geode::Function<void(bool, std::string)> callback
    );

    // Closes or deletes a forum topic (Telegram, target "chatId#topicId") or deletes a channel
    // (Discord). The bot needs the matching admin right. The callback runs on the main thread.
    enum class TopicAction { Close, Delete };
    void manageTopic(Target target, TopicAction action, geode::Function<void(bool, std::string)> callback);

    // Creates a Telegram forum topic in the chat `reference` (a chat id) or a Discord text channel
    // in the same server as the channel `reference`. The callback gets (ok, new target or error);
    // the new target is "chatId#topicId" for Telegram or the channel id for Discord.
    void createTopic(
        cfg::Service service, std::string reference, std::string name,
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
