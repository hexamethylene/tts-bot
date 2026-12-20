// ============================================================
//  tts_bot — Telegram bot with ElevenLabs text-to-speech
//  Requires: tgbot-cpp, libcurl, nlohmann/json, OpenSSL
// ============================================================
#include <tgbot/tgbot.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <stdexcept>
#include <iostream>

using json = nlohmann::json;
namespace fs = std::filesystem;

// ── Configuration ──────────────────────────────────────────────────────────

// Tokens are read from environment variables at startup.
// Set BOT_TOKEN and ELEVENLABS_API_KEY before running.
static std::string BOT_TOKEN;
static std::string ELEVENLABS_KEY;
static const std::string VOICES_FILE = "voices.json";

// Load required env vars; throws if either is missing.
static void loadEnv() {
    const char* tok = std::getenv("BOT_TOKEN");
    const char* key = std::getenv("ELEVENLABS_API_KEY");
    if (!tok || std::string(tok).empty())
        throw std::runtime_error("BOT_TOKEN environment variable is not set");
    if (!key || std::string(key).empty())
        throw std::runtime_error("ELEVENLABS_API_KEY environment variable is not set");
    BOT_TOKEN      = tok;
    ELEVENLABS_KEY = key;
}

// ElevenLabs TTS endpoint template
// https://api.elevenlabs.io/v1/text-to-speech/{voice_id}
static const std::string EL_BASE = "https://api.elevenlabs.io/v1/text-to-speech/";

// ── Voice registry ─────────────────────────────────────────────────────────

struct Voice {
    std::string name;
    std::string voice_id;
};

struct VoiceRegistry {
    Voice female;   // default female
    Voice male;     // default male
    // per-user custom voices: user_id -> list of Voice
    std::map<int64_t, std::vector<Voice>> user_voices;
    // per-user selected voice: user_id -> voice_id (empty = use female default)
    std::map<int64_t, std::string> selected;
    std::mutex mtx;

    void load() {
        std::lock_guard<std::mutex> lk(mtx);
        if (!fs::exists(VOICES_FILE)) return;
        std::ifstream f(VOICES_FILE);
        json j; f >> j;

        female = { j["default_voices"]["female"]["name"],
                   j["default_voices"]["female"]["voice_id"] };
        male   = { j["default_voices"]["male"]["name"],
                   j["default_voices"]["male"]["voice_id"] };

        if (j.contains("user_voices")) {
            for (auto& [uid_str, arr] : j["user_voices"].items()) {
                int64_t uid = std::stoll(uid_str);
                for (auto& v : arr)
                    user_voices[uid].push_back({ v["name"], v["voice_id"] });
            }
        }
        if (j.contains("selected")) {
            for (auto& [uid_str, vid] : j["selected"].items())
                selected[std::stoll(uid_str)] = vid.get<std::string>();
        }
    }

    void save() {
        // must be called with mtx held
        json j;
        j["default_voices"]["female"] = { {"name", female.name}, {"voice_id", female.voice_id} };
        j["default_voices"]["male"]   = { {"name", male.name},   {"voice_id", male.voice_id}   };
        json uv = json::object();
        for (auto& [uid, voices] : user_voices) {
            json arr = json::array();
            for (auto& v : voices)
                arr.push_back({ {"name", v.name}, {"voice_id", v.voice_id} });
            uv[std::to_string(uid)] = arr;
        }
        j["user_voices"] = uv;
        json sel = json::object();
        for (auto& [uid, vid] : selected)
            sel[std::to_string(uid)] = vid;
        j["selected"] = sel;

        std::ofstream f(VOICES_FILE);
        f << j.dump(2);
    }

    // Returns the active voice_id for a user (default = female)
    std::string activeVoiceId(int64_t uid) {
        std::lock_guard<std::mutex> lk(mtx);
        if (selected.count(uid) && !selected[uid].empty())
            return selected[uid];
        return female.voice_id;
    }

    std::string activeVoiceName(int64_t uid) {
        std::lock_guard<std::mutex> lk(mtx);
        std::string vid = selected.count(uid) ? selected[uid] : female.voice_id;
        if (vid == female.voice_id) return female.name;
        if (vid == male.voice_id)   return male.name;
        if (user_voices.count(uid))
            for (auto& v : user_voices[uid])
                if (v.voice_id == vid) return v.name;
        return vid;
    }

    void setSelected(int64_t uid, const std::string& vid) {
        std::lock_guard<std::mutex> lk(mtx);
        selected[uid] = vid;
        save();
    }

    bool addUserVoice(int64_t uid, const std::string& name, const std::string& vid) {
        std::lock_guard<std::mutex> lk(mtx);
        auto& vec = user_voices[uid];
        // prevent duplicate voice_id
        for (auto& v : vec)
            if (v.voice_id == vid) return false;
        vec.push_back({ name, vid });
        save();
        return true;
    }

    std::vector<Voice> getUserVoices(int64_t uid) {
        std::lock_guard<std::mutex> lk(mtx);
        if (user_voices.count(uid)) return user_voices[uid];
        return {};
    }
};

static VoiceRegistry g_voices;

// ── CURL helpers ───────────────────────────────────────────────────────────

static size_t curlWriteBytes(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* buf = reinterpret_cast<std::vector<uint8_t>*>(userdata);
    buf->insert(buf->end(), ptr, ptr + size * nmemb);
    return size * nmemb;
}

// Calls ElevenLabs TTS. Returns raw OGG/Opus bytes or throws on error.
std::vector<uint8_t> elevenLabsTTS(const std::string& text, const std::string& voice_id) {
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("curl_easy_init failed");

    std::string url = EL_BASE + voice_id;

    // Build JSON body
    json body;
    body["text"] = text;
    body["model_id"] = "eleven_multilingual_v2";
    body["voice_settings"] = {
        {"stability",        0.5},
        {"similarity_boost", 0.75},
        {"style",            0.0},
        {"use_speaker_boost", true}
    };
    std::string bodyStr = body.dump();

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, ("xi-api-key: " + ELEVENLABS_KEY).c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, "Accept: audio/ogg");   // request OGG/Opus

    std::vector<uint8_t> response;

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, bodyStr.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)bodyStr.size());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteBytes);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK)
        throw std::runtime_error(std::string("CURL error: ") + curl_easy_strerror(res));
    if (httpCode != 200) {
        std::string errBody(response.begin(), response.end());
        throw std::runtime_error("ElevenLabs HTTP " + std::to_string(httpCode) + ": " + errBody);
    }
    return response;
}

// Write bytes to a temp file and return its path
std::string writeTempFile(const std::vector<uint8_t>& data, const std::string& ext) {
    std::string path = "tmp_" + std::to_string(std::time(nullptr))
                     + "_" + std::to_string(std::rand() % 100000) + ext;
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(data.data()), (std::streamsize)data.size());
    return path;
}

// ── Telegram keyboard builders ─────────────────────────────────────────────

TgBot::InlineKeyboardMarkup::Ptr makeVoiceMenu(int64_t uid) {
    auto kb = std::make_shared<TgBot::InlineKeyboardMarkup>();

    auto row1 = std::vector<TgBot::InlineKeyboardButton::Ptr>();
    auto btn1 = std::make_shared<TgBot::InlineKeyboardButton>();
    btn1->text = "🙎‍♀️ Женский (Sarah)";
    btn1->callbackData = "voice_set_female";
    row1.push_back(btn1);

    auto row2 = std::vector<TgBot::InlineKeyboardButton::Ptr>();
    auto btn2 = std::make_shared<TgBot::InlineKeyboardButton>();
    btn2->text = "🙎 Мужской (Brian)";
    btn2->callbackData = "voice_set_male";
    row2.push_back(btn2);

    auto row3 = std::vector<TgBot::InlineKeyboardButton::Ptr>();
    auto btn3 = std::make_shared<TgBot::InlineKeyboardButton>();
    btn3->text = "📋 Мои голоса";
    btn3->callbackData = "voice_list_user";
    row3.push_back(btn3);

    kb->inlineKeyboard.push_back(row1);
    kb->inlineKeyboard.push_back(row2);
    kb->inlineKeyboard.push_back(row3);
    return kb;
}

TgBot::InlineKeyboardMarkup::Ptr makeUserVoicesMenu(int64_t uid) {
    auto kb = std::make_shared<TgBot::InlineKeyboardMarkup>();
    auto voices = g_voices.getUserVoices(uid);

    if (voices.empty()) {
        // just a "back" button
        auto row = std::vector<TgBot::InlineKeyboardButton::Ptr>();
        auto btn = std::make_shared<TgBot::InlineKeyboardButton>();
        btn->text = "⬅️ Назад";
        btn->callbackData = "voice_menu_back";
        row.push_back(btn);
        kb->inlineKeyboard.push_back(row);
        return kb;
    }

    for (auto& v : voices) {
        auto row = std::vector<TgBot::InlineKeyboardButton::Ptr>();
        auto btn = std::make_shared<TgBot::InlineKeyboardButton>();
        btn->text = "🎤 " + v.name;
        btn->callbackData = "voice_set_custom_" + v.voice_id;
        row.push_back(btn);
        kb->inlineKeyboard.push_back(row);
    }

    auto backRow = std::vector<TgBot::InlineKeyboardButton::Ptr>();
    auto backBtn = std::make_shared<TgBot::InlineKeyboardButton>();
    backBtn->text = "⬅️ Назад";
    backBtn->callbackData = "voice_menu_back";
    backRow.push_back(backBtn);
    kb->inlineKeyboard.push_back(backRow);
    return kb;
}

// ── Main ───────────────────────────────────────────────────────────────────

int main() {
    std::srand((unsigned)std::time(nullptr));
    curl_global_init(CURL_GLOBAL_ALL);
    loadEnv();
    g_voices.load();

    TgBot::Bot bot(BOT_TOKEN);
    auto& api = bot.getApi();

    // /start
    bot.getEvents().onCommand("start", [&](TgBot::Message::Ptr msg) {
        std::string text =
            "👋 Привет! Я бот озвучки на ElevenLabs.\n\n"
            "📌 *Как пользоваться:*\n"
            "• Просто напиши текст — получишь голосовое сообщение\n"
            "• /voice — выбрать голос\n"
            "• /voices — список всех голосов\n"
            "• /addvoice \\[имя\\] \\[voice\\_id\\] — добавить свой голос\n"
            "• /help — подробная помощь\n\n"
            "🎙 Текущий голос: *" + g_voices.activeVoiceName(msg->from->id) + "*";
        api.sendMessage(msg->chat->id, text, false, 0, nullptr, "Markdown");
    });

    // /help
    bot.getEvents().onCommand("help", [&](TgBot::Message::Ptr msg) {
        std::string text =
            "📖 *Помощь*\n\n"
            "*Озвучка текста:*\n"
            "Напиши любой текст — бот ответит голосовым сообщением.\n\n"
            "*Команды:*\n"
            "`/start` — приветствие\n"
            "`/voice` — меню выбора голоса\n"
            "`/voices` — список всех голосов\n"
            "`/addvoice Sarah EXAVITQu4vr4xnSDxMaL` — добавить голос\n"
            "`/help` — эта справка\n\n"
            "*Доступные голоса по умолчанию:*\n"
            "• Sarah (женский, voice\\_id: EXAVITQu4vr4xnSDxMaL)\n"
            "• Brian (мужской, voice\\_id: nPczCjzI2devNBz1zQrb)\n\n"
            "*Пример:*\n"
            "Напиши: `Привет, как дела?` — и получишь аудио 🎧";
        api.sendMessage(msg->chat->id, text, false, 0, nullptr, "Markdown");
    });

    // /voice — show inline keyboard
    bot.getEvents().onCommand("voice", [&](TgBot::Message::Ptr msg) {
        std::string current = g_voices.activeVoiceName(msg->from->id);
        api.sendMessage(msg->chat->id,
            "🎙 Выберите голос. Текущий: *" + current + "*",
            false, 0, makeVoiceMenu(msg->from->id), "Markdown");
    });

    // /voices — list all voices for user
    bot.getEvents().onCommand("voices", [&](TgBot::Message::Ptr msg) {
        int64_t uid = msg->from->id;
        std::string text = "📋 *Доступные голоса:*\n\n"
            "• Sarah (женский) — `EXAVITQu4vr4xnSDxMaL`\n"
            "• Brian (мужской) — `nPczCjzI2devNBz1zQrb`\n";

        auto custom = g_voices.getUserVoices(uid);
        if (!custom.empty()) {
            text += "\n*Ваши голоса:*\n";
            for (auto& v : custom)
                text += "• " + v.name + " — `" + v.voice_id + "`\n";
        }

        std::string active = g_voices.activeVoiceName(uid);
        text += "\n✅ Активный голос: *" + active + "*";
        api.sendMessage(msg->chat->id, text, false, 0, nullptr, "Markdown");
    });

    // /addvoice [name] [voice_id]
    bot.getEvents().onCommand("addvoice", [&](TgBot::Message::Ptr msg) {
        // msg->text = "/addvoice Sarah EXAVITQu4vr4xnSDxMaL"
        std::istringstream ss(msg->text);
        std::string cmd, name, voice_id;
        ss >> cmd >> name >> voice_id;

        if (name.empty() || voice_id.empty()) {
            api.sendMessage(msg->chat->id,
                "⚠️ Использование: `/addvoice Имя voice_id`\n"
                "Пример: `/addvoice Sarah EXAVITQu4vr4xnSDxMaL`",
                false, 0, nullptr, "Markdown");
            return;
        }

        bool ok = g_voices.addUserVoice(msg->from->id, name, voice_id);
        if (ok)
            api.sendMessage(msg->chat->id,
                "✅ Голос *" + name + "* добавлен!\nИспользуй /voice чтобы выбрать его.",
                false, 0, nullptr, "Markdown");
        else
            api.sendMessage(msg->chat->id,
                "⚠️ Голос с таким voice\\_id уже есть.",
                false, 0, nullptr, "Markdown");
    });

    // Callback queries from inline keyboard
    bot.getEvents().onCallbackQuery([&](TgBot::CallbackQuery::Ptr query) {
        int64_t uid  = query->from->id;
        int64_t chat = query->message->chat->id;
        int32_t mid  = query->message->messageId;
        std::string data = query->data;

        if (data == "voice_set_female") {
            g_voices.setSelected(uid, g_voices.female.voice_id);
            api.answerCallbackQuery(query->id, "✅ Голос: Sarah");
            api.editMessageText("🎙 Голос установлен: *Sarah* (женский)",
                chat, mid, "", "Markdown");

        } else if (data == "voice_set_male") {
            g_voices.setSelected(uid, g_voices.male.voice_id);
            api.answerCallbackQuery(query->id, "✅ Голос: Brian");
            api.editMessageText("🎙 Голос установлен: *Brian* (мужской)",
                chat, mid, "", "Markdown");

        } else if (data == "voice_list_user") {
            auto custom = g_voices.getUserVoices(uid);
            std::string txt = custom.empty()
                ? "😔 У вас нет кастомных голосов.\nДобавьте через /addvoice"
                : "📋 Ваши голоса — выберите:";
            api.editMessageText(txt, chat, mid, "", "Markdown",
                makeUserVoicesMenu(uid));

        } else if (data == "voice_menu_back") {
            std::string current = g_voices.activeVoiceName(uid);
            api.editMessageText(
                "🎙 Выберите голос. Текущий: *" + current + "*",
                chat, mid, "", "Markdown", makeVoiceMenu(uid));

        } else if (data.rfind("voice_set_custom_", 0) == 0) {
            std::string vid = data.substr(std::string("voice_set_custom_").size());
            g_voices.setSelected(uid, vid);
            std::string vname = g_voices.activeVoiceName(uid);
            api.answerCallbackQuery(query->id, "✅ Голос: " + vname);
            api.editMessageText("🎙 Голос установлен: *" + vname + "*",
                chat, mid, "", "Markdown");
        }

        api.answerCallbackQuery(query->id);  // acknowledge (safe duplicate)
    });

    // Any text message → TTS
    bot.getEvents().onAnyMessage([&](TgBot::Message::Ptr msg) {
        if (!msg->text || msg->text->empty()) return;
        // ignore commands (handled above)
        if (msg->text->at(0) == '/') return;

        int64_t uid  = msg->from->id;
        int64_t chat = msg->chat->id;
        std::string text = *msg->text;

        // Clamp to 5000 chars (ElevenLabs limit per request)
        if (text.size() > 5000) {
            text = text.substr(0, 5000);
            api.sendMessage(chat, "⚠️ Текст обрезан до 5000 символов.");
        }

        std::string voice_id = g_voices.activeVoiceId(uid);
        std::string vname    = g_voices.activeVoiceName(uid);

        // Typing indicator
        api.sendChatAction(chat, "record_voice");

        try {
            auto audio = elevenLabsTTS(text, voice_id);
            std::string tmpPath = writeTempFile(audio, ".ogg");

            // Send as voice (OGG/Opus)
            {
                std::ifstream f(tmpPath, std::ios::binary);
                api.sendVoice(chat,
                    TgBot::InputFile::fromFile(tmpPath, "audio/ogg"),
                    "🎙 " + vname, 0, msg->messageId);
            }
            fs::remove(tmpPath);

        } catch (std::exception& e) {
            api.sendMessage(chat,
                "❌ Ошибка озвучки:\n`" + std::string(e.what()) + "`",
                false, 0, nullptr, "Markdown");
        }
    });

    // ── Start long-polling ─────────────────────────────────────────────────
    std::cout << "Bot started. Username: " << bot.getApi().getMe()->username << "\n";
    TgBot::TgLongPoll longPoll(bot);
    while (true) {
        try {
            longPoll.start();
        } catch (TgBot::TgException& e) {
            std::cerr << "TgBot error: " << e.what() << "\n";
        } catch (std::exception& e) {
            std::cerr << "Error: " << e.what() << "\n";
        }
    }

    curl_global_cleanup();
    return 0;
}
