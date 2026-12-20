import os
import json
import requests
import tempfile
from telegram import Update, InlineKeyboardButton, InlineKeyboardMarkup
from telegram.ext import ApplicationBuilder, CommandHandler, MessageHandler, CallbackQueryHandler, filters, ContextTypes

# ── Config ─────────────────────────────────────────────────────────────────
BOT_TOKEN = os.environ["BOT_TOKEN"]
ELEVENLABS_API_KEY = os.environ["ELEVENLABS_API_KEY"]
VOICES_FILE = "voices.json"

# ── Default voices ──────────────────────────────────────────────────────────
DEFAULT_VOICES = {
    "female": {"name": "Sarah", "voice_id": "EXAVITQu4vr4xnSDxMaL"},
    "male":   {"name": "Brian", "voice_id": "nPczCjzI2devNBz1zQrb"},
}

# ── Voice storage ───────────────────────────────────────────────────────────
def load_voices():
    if os.path.exists(VOICES_FILE):
        with open(VOICES_FILE, "r", encoding="utf-8") as f:
            return json.load(f)
    return {}

def save_voices(data):
    with open(VOICES_FILE, "w", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)

def get_user_voice(user_id: int, voices: dict) -> dict:
    uid = str(user_id)
    if uid in voices and "current" in voices[uid]:
        return voices[uid]["current"]
    return DEFAULT_VOICES["female"]

# ── ElevenLabs TTS ──────────────────────────────────────────────────────────
def synthesize(text: str, voice_id: str) -> bytes:
    url = f"https://api.elevenlabs.io/v1/text-to-speech/{voice_id}"
    headers = {
        "xi-api-key": ELEVENLABS_API_KEY,
        "Content-Type": "application/json",
    }
    payload = {
        "text": text,
        "model_id": "eleven_multilingual_v2",
        "voice_settings": {"stability": 0.5, "similarity_boost": 0.75},
    }
    resp = requests.post(url, headers=headers, json=payload, timeout=30)
    resp.raise_for_status()
    return resp.content

# ── Handlers ────────────────────────────────────────────────────────────────
async def cmd_start(update: Update, ctx: ContextTypes.DEFAULT_TYPE):
    await update.message.reply_text(
        "🎙 *TTS Bot* — озвучу любой текст\n\n"
        "Просто отправь текст — получишь голосовое сообщение\n\n"
        "📋 *Команды:*\n"
        "/voice — выбрать голос\n"
        "/voices — список голосов\n"
        "/addvoice Имя voice\\_id — добавить голос\n"
        "/help — помощь",
        parse_mode="Markdown"
    )

async def cmd_help(update: Update, ctx: ContextTypes.DEFAULT_TYPE):
    await update.message.reply_text(
        "📖 *Помощь*\n\n"
        "• Отправь любой текст → получишь голосовое\n"
        "• /voice — переключить голос\n"
        "• /voices — посмотреть все доступные голоса\n"
        "• /addvoice Маша EXAVITQu4vr4xnSDxMaL — добавить свой голос\n\n"
        "💡 *Голоса ElevenLabs:* [список](https://elevenlabs.io/voice-library)",
        parse_mode="Markdown", disable_web_page_preview=True
    )

async def cmd_voice(update: Update, ctx: ContextTypes.DEFAULT_TYPE):
    voices = load_voices()
    uid = str(update.effective_user.id)
    custom = voices.get(uid, {}).get("custom", {})

    buttons = [
        [InlineKeyboardButton("👩 Sarah (женский)", callback_data="voice:female")],
        [InlineKeyboardButton("👨 Brian (мужской)", callback_data="voice:male")],
    ]
    for name, vid in custom.items():
        buttons.append([InlineKeyboardButton(f"⭐ {name}", callback_data=f"voice:custom:{name}")])

    await update.message.reply_text(
        "🎙 Выбери голос:",
        reply_markup=InlineKeyboardMarkup(buttons)
    )

async def cmd_voices(update: Update, ctx: ContextTypes.DEFAULT_TYPE):
    voices = load_voices()
    uid = str(update.effective_user.id)
    custom = voices.get(uid, {}).get("custom", {})
    current = get_user_voice(update.effective_user.id, voices)

    text = f"🎙 *Текущий голос:* {current['name']}\n\n"
    text += "👩 Sarah — женский (по умолчанию)\n"
    text += "👨 Brian — мужской\n"
    if custom:
        text += "\n⭐ *Твои голоса:*\n"
        for name in custom:
            text += f"• {name}\n"

    await update.message.reply_text(text, parse_mode="Markdown")

async def cmd_addvoice(update: Update, ctx: ContextTypes.DEFAULT_TYPE):
    if len(ctx.args) < 2:
        await update.message.reply_text(
            "❌ Используй: /addvoice Имя voice_id\n\n"
            "Пример: /addvoice Маша EXAVITQu4vr4xnSDxMaL\n"
            "ID голосов: [elevenlabs.io/voice-library](https://elevenlabs.io/voice-library)",
            parse_mode="Markdown"
        )
        return
    name = ctx.args[0]
    vid = ctx.args[1]
    voices = load_voices()
    uid = str(update.effective_user.id)
    if uid not in voices:
        voices[uid] = {}
    if "custom" not in voices[uid]:
        voices[uid]["custom"] = {}
    voices[uid]["custom"][name] = vid
    save_voices(voices)
    await update.message.reply_text(f"✅ Голос *{name}* добавлен!", parse_mode="Markdown")

async def on_callback(update: Update, ctx: ContextTypes.DEFAULT_TYPE):
    query = update.callback_query
    await query.answer()
    data = query.data
    voices = load_voices()
    uid = str(query.from_user.id)
    if uid not in voices:
        voices[uid] = {}

    if data == "voice:female":
        voices[uid]["current"] = DEFAULT_VOICES["female"]
        name = "Sarah (женский)"
    elif data == "voice:male":
        voices[uid]["current"] = DEFAULT_VOICES["male"]
        name = "Brian (мужской)"
    elif data.startswith("voice:custom:"):
        cname = data.split(":", 2)[2]
        vid = voices.get(uid, {}).get("custom", {}).get(cname)
        if vid:
            voices[uid]["current"] = {"name": cname, "voice_id": vid}
            name = cname
        else:
            await query.edit_message_text("❌ Голос не найден")
            return
    else:
        return

    save_voices(voices)
    await query.edit_message_text(f"✅ Голос изменён на *{name}*", parse_mode="Markdown")

async def on_text(update: Update, ctx: ContextTypes.DEFAULT_TYPE):
    text = update.message.text
    if not text or len(text) > 2000:
        await update.message.reply_text("❌ Текст должен быть до 2000 символов")
        return

    voices = load_voices()
    voice = get_user_voice(update.effective_user.id, voices)
    msg = await update.message.reply_text(f"⏳ Озвучиваю голосом *{voice['name']}*...", parse_mode="Markdown")

    try:
        audio = synthesize(text, voice["voice_id"])
        with tempfile.NamedTemporaryFile(suffix=".mp3", delete=False) as f:
            f.write(audio)
            f.flush()
            await update.message.reply_voice(voice=open(f.name, "rb"))
        await msg.delete()
    except Exception as e:
        await msg.edit_text(f"❌ Ошибка: {e}")

# ── Main ─────────────────────────────────────────────────────────────────────
app = ApplicationBuilder().token(BOT_TOKEN).build()
app.add_handler(CommandHandler("start", cmd_start))
app.add_handler(CommandHandler("help", cmd_help))
app.add_handler(CommandHandler("voice", cmd_voice))
app.add_handler(CommandHandler("voices", cmd_voices))
app.add_handler(CommandHandler("addvoice", cmd_addvoice))
app.add_handler(CallbackQueryHandler(on_callback))
app.add_handler(MessageHandler(filters.TEXT & ~filters.COMMAND, on_text))

print("Bot started")
app.run_polling()
