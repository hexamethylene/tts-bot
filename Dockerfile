FROM python:3.11-slim

WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY bot.py voices.json ./

ENV BOT_TOKEN=""
ENV ELEVENLABS_API_KEY=""

CMD ["python", "bot.py"]
