FROM python:3.11-slim
# Compiler is only used if no prebuilt llama-cpp-python wheel matches.
RUN apt-get update && apt-get install -y --no-install-recommends build-essential cmake && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir --prefer-binary \
      --extra-index-url https://abetlen.github.io/llama-cpp-python/whl/cpu -r requirements.txt
COPY . .
RUN useradd -m app && chown -R app /app
USER app
ENV HF_HOME=/tmp/hf
EXPOSE 7860
CMD ["uvicorn", "app:app", "--host", "0.0.0.0", "--port", "7860"]
