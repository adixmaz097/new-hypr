# Rabit

Rabit is a clean, browser-based chat workspace for models served by **llama.cpp**. It uses Next.js and JavaScript, with a Roboto interface, animated chat/history sidebar, White and Carbon Black themes, streamed assistant responses, and browser-local conversation history.

## Run Rabit

```bash
npm install
npm run dev
```

Open [http://localhost:3000](http://localhost:3000).

## Connect llama.cpp

Start a llama.cpp OpenAI-compatible server on this same machine. For example:

```bash
./llama-server -m /path/to/model.gguf --port 8080
```

Rabit checks for a running server every eight seconds. It looks for llama.cpp at `127.0.0.1` on ports `8080`, `8081`, `8000`, `1234`, and `5000`; models returned by `GET /v1/models` appear in the model picker. Chat requests are streamed through llama.cpp's OpenAI-compatible `POST /v1/chat/completions` endpoint.

If your server uses a different address, set it in **Settings → Local AI connection**. You can also configure a default server URL before starting Rabit:

```bash
LLAMA_SERVER_URL=http://127.0.0.1:8080 npm run dev
```

To check multiple custom endpoints, set `LLAMA_SERVER_URLS` to a comma-separated list. The Settings URL takes priority, followed by these environment values and then the built-in local ports.

> **Where the server runs matters:** the Next.js server makes the llama.cpp requests. Run Rabit on the same machine as llama.cpp, or enter a server address that the Rabit server can reach. A hosted preview cannot use `127.0.0.1` to reach a llama.cpp process running on your personal computer; that address refers to the preview server itself.

## Notes

- Chat history, selected theme, model, and connection preference are stored in this browser's local storage.
- No account or external AI API key is required. The chat proxy is same-origin, so browser CORS settings are not needed.
- The interface is responsive and supports keyboard shortcuts: `⌘/Ctrl + K` for a new conversation, `⌘/Ctrl + ,` for Settings, `Enter` to send, and `Shift + Enter` for a new line.
