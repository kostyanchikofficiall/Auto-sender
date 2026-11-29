#include "Telegram.hpp"
#include "Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

#include <atomic>
#include <deque>
#include <thread>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include "external/stb_image_write.h"

using namespace geode::prelude;

namespace {
    constexpr size_t MAX_QUEUE = 8;          // pending uploads
    constexpr int MAX_ENCODING = 2;          // screenshots being encoded at once
    constexpr int MAX_WIDTH = 1920;          // screenshots are downscaled above this width
    constexpr int JPEG_QUALITY = 88;
    constexpr size_t TELEGRAM_PHOTO_LIMIT = 10 * 1024 * 1024;
    constexpr size_t TELEGRAM_CAPTION_LIMIT = 1024;

    struct Job {
        ByteVector jpeg;
        std::string caption;
    };

    std::deque<Job> s_queue;
    bool s_sending = false;
    std::atomic<int> s_encoding = 0;

    struct RawImage {
        std::vector<uint8_t> rgba;
        int width = 0;
        int height = 0;
    };

    std::string apiURL(std::string const& token, std::string_view method) {
        return fmt::format("https://api.telegram.org/bot{}/{}", token, method);
    }

    // Telegram counts characters, not bytes; cutting bytes is a safe upper bound.
    std::string trimCaption(std::string text) {
        if (text.size() <= TELEGRAM_CAPTION_LIMIT) return text;
        size_t cut = TELEGRAM_CAPTION_LIMIT;
        // don't cut a UTF-8 sequence in half
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) cut--;
        text.resize(cut);
        return text;
    }

    std::string describeError(web::WebResponse const& res) {
        if (auto json = res.json(); json.isOk()) {
            auto desc = json.unwrap()["description"].asString();
            if (desc.isOk()) return fmt::format("HTTP {}: {}", res.code(), desc.unwrap());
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
        Notification::create("Telegram: " + text, NotificationIcon::Error, 3.f)->show();
    }

    void sendNext();

    void finishCurrent() {
        s_sending = false;
        sendNext();
    }

    void sendNext() {
        if (s_sending || s_queue.empty()) return;

        auto token = cfg::token();
        auto chat = cfg::chatID();
        if (token.empty() || chat.empty()) {
            s_queue.clear();
            notifyError(token.empty() ? "bot token is missing" : "channel is missing");
            return;
        }

        Job job = std::move(s_queue.front());
        s_queue.pop_front();
        s_sending = true;

        web::MultipartForm form;
        form.param("chat_id", chat);
        if (!job.caption.empty()) {
            form.param("caption", trimCaption(job.caption));
        }
        form.file("photo", ByteSpan(job.jpeg.data(), job.jpeg.size()), "screenshot.jpg", "image/jpeg");

        auto req = web::WebRequest();
        req.bodyMultipart(form);
        req.timeout(asp::Duration::fromSecsF32(60.f));

        async::spawn(req.post(apiURL(token, "sendPhoto")), [](web::WebResponse res) {
            if (!res.ok()) {
                notifyError("upload failed (" + describeError(res) + ")");
            }
            finishCurrent();
        });
    }

    void enqueue(ByteVector jpeg, std::string caption) {
        if (jpeg.empty() || jpeg.size() > TELEGRAM_PHOTO_LIMIT) {
            log::warn("Screenshot is empty or larger than 10 MiB, dropped");
            return;
        }
        if (s_queue.size() >= MAX_QUEUE) {
            log::warn("Upload queue is full, screenshot dropped");
            return;
        }
        s_queue.push_back({ std::move(jpeg), std::move(caption) });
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
}

namespace telegram {
    void sendScreenshot(std::string caption) {
        if (cfg::token().empty() || cfg::chatID().empty()) {
            notifyError(cfg::token().empty() ? "bot token is missing" : "channel is missing");
            return;
        }
        if (s_encoding.load() >= MAX_ENCODING) {
            log::warn("Previous screenshots are still being encoded, frame dropped");
            return;
        }

        auto raw = capture();
        if (!raw) {
            log::error("Screenshot capture failed");
            return;
        }

        s_encoding++;
        std::thread([img = std::move(*raw), caption = std::move(caption)]() mutable {
            downscale(img);
            auto jpeg = encodeJPEG(img);
            s_encoding--;
            geode::queueInMainThread([jpeg = std::move(jpeg), caption = std::move(caption)]() mutable {
                enqueue(std::move(jpeg), std::move(caption));
            });
        }).detach();
    }

    void sendTestMessage(std::string token, std::string chatID, Function<void(bool, std::string)> callback) {
        if (token.empty() || chatID.empty()) {
            callback(false, token.empty() ? "Bot token is missing" : "Channel is missing");
            return;
        }

        auto body = matjson::makeObject({
            { "chat_id", chatID },
            { "text", "Telegram Death Notifier is connected." },
        });

        auto req = web::WebRequest();
        req.bodyJSON(body);
        req.timeout(asp::Duration::fromSecsF32(20.f));

        async::spawn(req.post(apiURL(token, "sendMessage")), [callback = std::move(callback)](web::WebResponse res) mutable {
            if (res.ok()) callback(true, "");
            else callback(false, describeError(res));
        });
    }
}
