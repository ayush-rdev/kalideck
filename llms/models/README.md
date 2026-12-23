# Local Models Directory

Place quantized `.gguf` weights (or `.safetensors`/`.bin` files) in this directory for offline security triage with `llama-server` or Ollama.

Kali Deck automatically scans this directory and exposes detected model files in the **LLMs** tab without sending any data off your machine.

Example using `llama.cpp`:

```bash
llama-server -m llms/models/<model>.gguf --host 127.0.0.1 --port 8081
```

Example using Ollama:

```bash
ollama serve
ollama pull qwen2.5-coder:7b
```
