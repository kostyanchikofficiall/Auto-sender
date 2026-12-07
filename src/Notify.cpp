#include "Notify.hpp"
#include "Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <thread>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include "external/stb_image_write.h"

using namespace geode::prelude;
using cfg::Service;

namespace {
    constexpr size_t MAX_QUEUE = 60;         // pending uploads (all services)
    constexpr int MAX_ENCODING = 2;          // screenshots being encoded at once
    constexpr int MAX_WIDTH = 1920;          // screenshots are downscaled above this width
    constexpr int JPEG_QUALITY = 88;
    constexpr size_t PHOTO_LIMIT = 8 * 1024 * 1024; // Discord's default upload limit is 10 MB
    constexpr size_t TELEGRAM_CAPTION_LIMIT = 1024;
    constexpr size_t DISCORD_CAPTION_LIMIT = 2000;
    constexpr size_t TELEGRAM_TEXT_LIMIT = 4000;
    constexpr char const* DISCORD_UA = "DiscordBot (https://github.com/geode-sdk/geode, 1.0)";

    struct Job {
        std::shared_ptr<ByteVector> jpeg; // shared between services; null for a text-only job
        std::string caption;              // photo caption, or the text of a text-only job
        Service service;
        std::string chat;                 // one channel
        std::string discordText;          // text-only jobs: what Discord gets
        bool silent = false;              // no notification sound
    };

    std::deque<Job> s_queue;
    bool s_sending = false;
    std::atomic<int> s_encoding = 0;

    struct RawImage {
        std::vector<uint8_t> rgba;
        int width = 0;
        int height = 0;
    };

    char const* serviceName(Service service) {
        return service == Service::Telegram ? "Telegram" : "Discord";
    }

    // Counts characters conservatively by bytes; never cuts a UTF-8 sequence in half.
    std::string trimText(std::string text, size_t limit) {
        if (text.size() <= limit) return text;
        size_t cut = limit;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) cut--;
        text.resize(cut);
        return text;
    }

    std::string describeError(web::WebResponse const& res) {
        if (auto json = res.json(); json.isOk()) {
            auto& value = json.unwrap();
            // Telegram: {"description": "..."}   Discord: {"message": "..."}
            for (auto field : { "description", "message" }) {
                auto text = value[field].asString();
                if (text.isOk()) return fmt::format("HTTP {}: {}", res.code(), text.unwrap());
            }
        }
        auto msg = res.errorMessage();
        if (!msg.empty()) return std::string(msg);
        return fmt::format("HTTP {}", res.code());
    }

    void notifyError(std::string const& text) {
        log::error("{}", text);
        // avoid spamming notifications when many uploads fail in a row
        static std::optional<std::chrono::steady_clock::time_point> lastShown;
        auto now = std::chrono::steady_clock::now();
        if (lastShown && now - *lastShown < std::chrono::seconds(5)) return;
        lastShown = now;
        Notification::create(text, NotificationIcon::Error, 3.f)->show();
    }

    void sendNext();

    void finishCurrent() {
        s_sending = false;
        sendNext();
    }

    void onResult(Service service, web::WebResponse res) {
        if (!res.ok()) {
            notifyError(fmt::format("{}: upload failed ({})", serviceName(service), describeError(res)));
        }
        finishCurrent();
    }

    // "chatId#topicId" -> chat id and optional topic (message_thread_id)
    std::pair<std::string, int> splitTopic(std::string const& chat) {
        auto hash = chat.find('#');
        if (hash == std::string::npos) return { chat, 0 };
        return { chat.substr(0, hash), geode::utils::numFromString<int>(chat.substr(hash + 1)).unwrapOr(0) };
    }

    void sendNext() {
        if (s_sending || s_queue.empty()) return;

        Job job = std::move(s_queue.front());
        s_queue.pop_front();

        // credentials may have been cleared while the job was waiting
        auto token = cfg::token(job.service);
        auto const& chat = job.chat;
        if (token.empty() || chat.empty()) {
            sendNext();
            return;
        }

        s_sending = true;
        auto req = web::WebRequest();
        req.timeout(asp::Duration::fromSecsF32(60.f));

        if (!job.jpeg) {
            // text-only job (summary after a completion)
            if (job.service == Service::Telegram) {
                auto [chatId, topic] = splitTopic(chat);
                auto body = matjson::makeObject({
                    { "chat_id", chatId },
                    { "text", trimText(job.caption, TELEGRAM_TEXT_LIMIT) },
                    { "parse_mode", "HTML" },
                });
                if (topic > 0) body["message_thread_id"] = topic;
                if (job.silent) body["disable_notification"] = true;
                req.bodyJSON(body);
                async::spawn(
                    req.post(fmt::format("https://api.telegram.org/bot{}/sendMessage", token)),
                    [](web::WebResponse res) { onResult(Service::Telegram, std::move(res)); }
                );
            }
            else {
                auto body = matjson::makeObject({
                    { "content", trimText(job.discordText, DISCORD_CAPTION_LIMIT) },
                });
                if (job.silent) body["flags"] = 4096; // SUPPRESS_NOTIFICATIONS
                req.bodyJSON(body);
                req.header("Authorization", "Bot " + token);
                req.userAgent(DISCORD_UA);
                async::spawn(
                    req.post(fmt::format("https://discord.com/api/v10/channels/{}/messages", chat)),
                    [](web::WebResponse res) { onResult(Service::Discord, std::move(res)); }
                );
            }
            return;
        }

        auto span = ByteSpan(job.jpeg->data(), job.jpeg->size());

        if (job.service == Service::Telegram) {
            web::MultipartForm form;
            auto [chatId, topic] = splitTopic(chat);
            form.param("chat_id", chatId);
            if (topic > 0) form.param("message_thread_id", std::to_string(topic));
            if (job.silent) form.param("disable_notification", "true");
            if (!job.caption.empty()) {
                form.param("caption", trimText(job.caption, TELEGRAM_CAPTION_LIMIT));
            }
            form.file("photo", span, "screenshot.jpg", "image/jpeg");
            req.bodyMultipart(form);
            async::spawn(
                req.post(fmt::format("https://api.telegram.org/bot{}/sendPhoto", token)),
                [](web::WebResponse res) { onResult(Service::Telegram, std::move(res)); }
            );
        }
        else {
            web::MultipartForm form;
            auto payload = matjson::makeObject({
                { "content", trimText(job.caption, DISCORD_CAPTION_LIMIT) },
            });
            if (job.silent) payload["flags"] = 4096;
            form.param("payload_json", payload.dump(matjson::NO_INDENTATION));
            form.file("files[0]", span, "screenshot.jpg", "image/jpeg");
            req.bodyMultipart(form);
            req.header("Authorization", "Bot " + token);
            req.userAgent(DISCORD_UA);
            async::spawn(
                req.post(fmt::format("https://discord.com/api/v10/channels/{}/messages", chat)),
                [](web::WebResponse res) { onResult(Service::Discord, std::move(res)); }
            );
        }
    }

    void pushText(std::vector<notify::Target> const& targets, std::string const& tg, std::string const& dc);

    void enqueue(
        ByteVector jpeg, std::string const& caption, std::vector<notify::Target> const& targets,
        std::optional<notify::Followup> const& followup
    ) {
        if (jpeg.empty() || jpeg.size() > PHOTO_LIMIT) {
            log::warn("Notifier: screenshot is empty or larger than 8 MiB, sending the text only");
            pushText(targets, notify::escapeHtml(caption), caption);
        }
        else {
            auto shared = std::make_shared<ByteVector>(std::move(jpeg));
            for (auto const& target : targets) {
                if (s_queue.size() >= MAX_QUEUE) {
                    log::warn("Upload queue is full, screenshot dropped");
                    break;
                }
                s_queue.push_back({ shared, caption, target.service, target.chat, "", target.silent });
            }
        }
        if (followup) pushText(targets, followup->telegramHtml, followup->discordText);
        sendNext();
    }

    std::optional<RawImage> capture() {
        auto director = CCDirector::get();
        auto scene = director->getRunningScene();
        if (!scene) return std::nullopt;

        auto size = director->getWinSize();
        auto rt = CCRenderTexture::create(
            static_cast<int>(size.width), static_cast<int>(size.height), kCCTexture2DPixelFormat_RGBA8888
        );
        if (!rt) return std::nullopt;

        rt->begin();
        scene->visit();
        rt->end();

        auto image = rt->newCCImage(true);
        if (!image) return std::nullopt;

        RawImage raw;
        raw.width = image->getWidth();
        raw.height = image->getHeight();
        auto data = image->getData();
        size_t bytes = static_cast<size_t>(raw.width) * raw.height * 4;
        if (data && bytes > 0) {
            raw.rgba.assign(data, data + bytes);
        }
        image->release();

        if (raw.rgba.empty()) return std::nullopt;
        return raw;
    }

    // Integer box downscale so the photo stays within MAX_WIDTH.
    void downscale(RawImage& img) {
        int factor = (img.width + MAX_WIDTH - 1) / MAX_WIDTH;
        if (factor <= 1) return;

        int w = img.width / factor;
        int h = img.height / factor;
        std::vector<uint8_t> out(static_cast<size_t>(w) * h * 4);
        int area = factor * factor;

        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int sum[4] = { 0, 0, 0, 0 };
                for (int dy = 0; dy < factor; dy++) {
                    auto row = &img.rgba[(static_cast<size_t>(y * factor + dy) * img.width + x * factor) * 4];
                    for (int dx = 0; dx < factor; dx++) {
                        for (int c = 0; c < 4; c++) sum[c] += row[dx * 4 + c];
                    }
                }
                auto dst = &out[(static_cast<size_t>(y) * w + x) * 4];
                for (int c = 0; c < 4; c++) dst[c] = static_cast<uint8_t>(sum[c] / area);
            }
        }

        img.rgba = std::move(out);
        img.width = w;
        img.height = h;
    }

    ByteVector encodeJPEG(RawImage const& img) {
        ByteVector out;
        stbi_write_jpg_to_func(
            [](void* ctx, void* data, int size) {
                auto vec = static_cast<ByteVector*>(ctx);
                auto bytes = static_cast<uint8_t*>(data);
                vec->insert(vec->end(), bytes, bytes + size);
            },
            &out, img.width, img.height, 4, img.rgba.data(), JPEG_QUALITY
        );
        return out;
    }

    // Text-only jobs for every channel: `tg` for Telegram (HTML), `dc` for Discord.
    void pushText(std::vector<notify::Target> const& targets, std::string const& tg, std::string const& dc) {
        for (auto const& target : targets) {
            if (s_queue.size() >= MAX_QUEUE) return;
            s_queue.push_back({ nullptr, tg, target.service, target.chat, dc, target.silent });
        }
    }

    void captureAndSend(
        std::string caption, std::optional<notify::Followup> followup, std::vector<notify::Target> targets, int attempt
    ) {
        if (!cfg::setting<bool>("screenshots-enabled")) {
            // screenshots are switched off: text only
            pushText(targets, notify::escapeHtml(caption), caption);
            if (followup) pushText(targets, followup->telegramHtml, followup->discordText);
            sendNext();
            return;
        }
        if (s_encoding.load() >= MAX_ENCODING) {
            // never lose the message: wait for the encoder, then give up on the picture only
            if (attempt < 30) {
                std::thread([caption = std::move(caption), followup = std::move(followup),
                             targets = std::move(targets), attempt]() mutable {
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                    geode::queueInMainThread([caption = std::move(caption), followup = std::move(followup),
                                              targets = std::move(targets), attempt]() mutable {
                        captureAndSend(std::move(caption), std::move(followup), std::move(targets), attempt + 1);
                    });
                }).detach();
                return;
            }
            log::warn("Notifier: encoder stuck, sending the text only");
            pushText(targets, notify::escapeHtml(caption), caption);
            if (followup) pushText(targets, followup->telegramHtml, followup->discordText);
            sendNext();
            return;
        }

        auto raw = capture();
        if (!raw) {
            log::error("Notifier: screenshot capture failed (try {})", attempt + 1);
            if (attempt < 3) {
                // try again on the next frame
                geode::queueInMainThread([caption = std::move(caption), followup = std::move(followup),
                                          targets = std::move(targets), attempt]() mutable {
                    captureAndSend(std::move(caption), std::move(followup), std::move(targets), attempt + 1);
                });
                return;
            }
            // last resort: the text must not be lost
            pushText(targets, notify::escapeHtml(caption), caption);
            if (followup) pushText(targets, followup->telegramHtml, followup->discordText);
            sendNext();
            return;
        }

        s_encoding++;
        std::thread([img = std::move(*raw), caption = std::move(caption), targets = std::move(targets),
                     followup = std::move(followup)]() mutable {
            downscale(img);
            auto jpeg = encodeJPEG(img);
            s_encoding--;
            geode::queueInMainThread(
                [jpeg = std::move(jpeg), caption = std::move(caption), targets = std::move(targets),
                 followup = std::move(followup)]() mutable {
                    enqueue(std::move(jpeg), caption, targets, followup);
                }
            );
        }).detach();
    }
}

namespace notify {
    void sendScreenshot(std::string caption, std::optional<Followup> followup, std::optional<std::vector<Target>> routed) {
        std::vector<Target> targets;
        if (routed) {
            targets = std::move(*routed);
        }
        else {
            for (auto service : { Service::Telegram, Service::Discord }) {
                if (!cfg::serviceReady(service)) continue;
                for (auto const& chat : cfg::chatIDs(service)) targets.push_back({ service, chat });
            }
        }
        if (targets.empty()) {
            notifyError("Notifier: no service is set up (open the pause menu -> Telegram button)");
            return;
        }

        // A short delay lets other mods (hitboxes on death) draw before the picture is taken.
        auto delay = cfg::setting<int64_t>("screenshot-delay-ms");
        if (delay <= 0) {
            captureAndSend(std::move(caption), std::move(followup), std::move(targets), 0);
            return;
        }
        std::thread([delay, caption = std::move(caption), followup = std::move(followup),
                     targets = std::move(targets)]() mutable {
            std::this_thread::sleep_for(std::chrono::milliseconds(delay));
            geode::queueInMainThread([caption = std::move(caption), followup = std::move(followup),
                                      targets = std::move(targets)]() mutable {
                captureAndSend(std::move(caption), std::move(followup), std::move(targets), 0);
            });
        }).detach();
    }

    void manageTopic(Target target, TopicAction action, Function<void(bool, std::string)> callback) {
        auto token = cfg::token(target.service);
        if (token.empty() || target.chat.empty()) {
            callback(false, "No token or target");
            return;
        }
        auto req = web::WebRequest();
        req.timeout(asp::Duration::fromSecsF32(20.f));

        if (target.service == Service::Telegram) {
            auto [chatId, topic] = splitTopic(target.chat);
            if (topic <= 1) {
                callback(false, "Only a topic (chatId#topicId, not the General topic) can be closed or deleted");
                return;
            }
            req.bodyJSON(matjson::makeObject({
                { "chat_id", chatId },
                { "message_thread_id", topic },
            }));
            auto method = action == TopicAction::Close ? "closeForumTopic" : "deleteForumTopic";
            async::spawn(
                req.post(fmt::format("https://api.telegram.org/bot{}/{}", token, method)),
                [callback = std::move(callback)](web::WebResponse res) mutable {
                    callback(res.ok(), res.ok() ? "" : describeError(res));
                }
            );
            return;
        }

        if (action == TopicAction::Close) {
            callback(false, "Discord channels cannot be closed, only deleted");
            return;
        }
        req.header("Authorization", "Bot " + token);
        req.userAgent(DISCORD_UA);
        async::spawn(
            req.send("DELETE", fmt::format("https://discord.com/api/v10/channels/{}", target.chat)),
            [callback = std::move(callback)](web::WebResponse res) mutable {
                callback(res.ok(), res.ok() ? "" : describeError(res));
            }
        );
    }

    void createTopic(Service service, std::string reference, std::string name, Function<void(bool, std::string)> callback) {
        auto token = cfg::token(service);
        if (token.empty() || reference.empty() || name.empty()) {
            callback(false, "Needs a token, a main chat / channel (Services tab) and a name");
            return;
        }
        auto cb = std::make_shared<Function<void(bool, std::string)>>(std::move(callback));

        if (service == Service::Telegram) {
            auto chatId = splitTopic(reference).first;
            auto req = web::WebRequest();
            req.timeout(asp::Duration::fromSecsF32(20.f));
            req.bodyJSON(matjson::makeObject({ { "chat_id", chatId }, { "name", name } }));
            async::spawn(
                req.post(fmt::format("https://api.telegram.org/bot{}/createForumTopic", token)),
                [cb, chatId](web::WebResponse res) {
                    if (!res.ok()) return (*cb)(false, describeError(res));
                    if (auto json = res.json(); json.isOk()) {
                        auto id = json.unwrap()["result"]["message_thread_id"].asInt();
                        if (id.isOk()) return (*cb)(true, fmt::format("{}#{}", chatId, id.unwrap()));
                    }
                    (*cb)(false, "Telegram answered without a topic id");
                }
            );
            return;
        }

        // Discord: find the server of the reference channel, then create a text channel there
        auto make = [token]() {
            auto req = web::WebRequest();
            req.timeout(asp::Duration::fromSecsF32(20.f));
            req.header("Authorization", "Bot " + token);
            req.userAgent(DISCORD_UA);
            return req;
        };
        async::spawn(
            make().get(fmt::format("https://discord.com/api/v10/channels/{}", reference)),
            [cb, make, name](web::WebResponse res) {
                if (!res.ok()) return (*cb)(false, describeError(res));
                std::string guild;
                if (auto json = res.json(); json.isOk()) {
                    auto value = json.unwrap()["guild_id"].asString();
                    if (value.isOk()) guild = value.unwrap();
                }
                if (guild.empty()) return (*cb)(false, "Could not find the Discord server of the main channel");

                auto clean = name;
                for (auto& c : clean) if (c == ' ') c = '-';
                auto req = make();
                req.bodyJSON(matjson::makeObject({ { "name", clean }, { "type", 0 } }));
                async::spawn(
                    req.post(fmt::format("https://discord.com/api/v10/guilds/{}/channels", guild)),
                    [cb](web::WebResponse res) {
                        if (!res.ok()) return (*cb)(false, describeError(res));
                        if (auto json = res.json(); json.isOk()) {
                            auto id = json.unwrap()["id"].asString();
                            if (id.isOk()) return (*cb)(true, id.unwrap());
                        }
                        (*cb)(false, "Discord answered without a channel id");
                    }
                );
            }
        );
    }

    void sendTest(Service service, std::string token, std::string chatText, Function<void(bool, std::string)> callback) {
        auto chats = cfg::splitChats(chatText);
        if (token.empty() || chats.empty()) {
            callback(false, token.empty() ? "Bot token is missing" : "Channel is missing");
            return;
        }

        struct Pending {
            int left = 0;
            bool ok = true;
            std::string error;
            Function<void(bool, std::string)> callback;
        };
        auto pending = std::make_shared<Pending>();
        pending->left = static_cast<int>(chats.size());
        pending->callback = std::move(callback);

        for (auto const& chatID : chats) {
            auto req = web::WebRequest();
            req.timeout(asp::Duration::fromSecsF32(20.f));

            std::string url;
            if (service == Service::Telegram) {
                auto [chatId, topic] = splitTopic(chatID);
                auto body = matjson::makeObject({
                    { "chat_id", chatId },
                    { "text", "Telegram Death Notifier is connected." },
                });
                if (topic > 0) body["message_thread_id"] = topic;
                req.bodyJSON(body);
                url = fmt::format("https://api.telegram.org/bot{}/sendMessage", token);
            }
            else {
                req.bodyJSON(matjson::makeObject({
                    { "content", "Death Notifier is connected." },
                }));
                req.header("Authorization", "Bot " + token);
                req.userAgent(DISCORD_UA);
                url = fmt::format("https://discord.com/api/v10/channels/{}/messages", chatID);
            }

            async::spawn(req.post(url), [pending, chatID](web::WebResponse res) {
                if (!res.ok() && pending->ok) {
                    pending->ok = false;
                    pending->error = fmt::format("{}: {}", chatID, describeError(res));
                }
                if (--pending->left == 0) pending->callback(pending->ok, pending->error);
            });
        }
    }

    std::string escapeHtml(std::string const& text) {
        std::string out;
        out.reserve(text.size());
        for (char c : text) {
            switch (c) {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                default: out += c;
            }
        }
        return out;
    }

    void sendText(std::string telegramHtml, std::string discordText, Function<void(bool, std::string)> callback) {
        // statistics may have their own channels / topics (Routes tab); empty = the main ones
        std::vector<Target> targets;
        for (auto service : { Service::Telegram, Service::Discord }) {
            if (!cfg::serviceReady(service)) continue;
            auto own = cfg::splitChats(cfg::setting<std::string>(
                service == Service::Telegram ? "stats-telegram" : "stats-discord"
            ));
            for (auto const& chat : own.empty() ? cfg::chatIDs(service) : own) targets.push_back({ service, chat });
        }
        sendTextTo(std::move(targets), std::move(telegramHtml), std::move(discordText), std::move(callback));
    }

    void sendTextTo(
        std::vector<Target> list, std::string telegramHtml, std::string discordText,
        Function<void(bool, std::string)> callback
    ) {
        if (list.empty()) {
            callback(false, "No service is set up (Services tab)");
            return;
        }

        struct Pending {
            int left = 0;
            bool ok = true;
            std::string error;
            Function<void(bool, std::string)> callback;
        };
        auto pending = std::make_shared<Pending>();
        auto& targets = list;
        pending->left = static_cast<int>(targets.size());
        pending->callback = std::move(callback);

        for (auto const& target : targets) {
            auto service = target.service;
            auto const& chat = target.chat;
            auto token = cfg::token(service);
            auto req = web::WebRequest();
            req.timeout(asp::Duration::fromSecsF32(20.f));

            std::string url;
            if (service == Service::Telegram) {
                // cut at a line end so a tag is never left open
                auto text = trimText(telegramHtml, TELEGRAM_TEXT_LIMIT);
                if (text.size() < telegramHtml.size()) {
                    auto nl = text.rfind('\n');
                    if (nl != std::string::npos) text.resize(nl);
                }
                auto [chatId, topic] = splitTopic(chat);
                auto body = matjson::makeObject({
                    { "chat_id", chatId },
                    { "text", text },
                    { "parse_mode", "HTML" },
                });
                if (topic > 0) body["message_thread_id"] = topic;
                if (target.silent) body["disable_notification"] = true;
                req.bodyJSON(body);
                url = fmt::format("https://api.telegram.org/bot{}/sendMessage", token);
            }
            else {
                auto body = matjson::makeObject({
                    { "content", trimText(discordText, DISCORD_CAPTION_LIMIT) },
                });
                if (target.silent) body["flags"] = 4096;
                req.bodyJSON(body);
                req.header("Authorization", "Bot " + token);
                req.userAgent(DISCORD_UA);
                url = fmt::format("https://discord.com/api/v10/channels/{}/messages", chat);
            }

            async::spawn(req.post(url), [pending, service, chat](web::WebResponse res) {
                if (!res.ok() && pending->ok) {
                    pending->ok = false;
                    pending->error = fmt::format("{} {}: {}", serviceName(service), chat, describeError(res));
                }
                if (--pending->left == 0) pending->callback(pending->ok, pending->error);
            });
        }
    }
}
