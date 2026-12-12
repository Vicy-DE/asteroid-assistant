# Ask

A voice assistant app for [AsteroidOS](https://asteroidos.org/) watches. Hold the
button, ask a question, and the answer streams onto the round screen.

- **Answers** from Claude (with a Claude API key), from OpenAI (with an OpenAI
  API key), or from your ChatGPT plan through "Sign in with ChatGPT".
- **Speech to text** through any OpenAI-compatible `/audio/transcriptions`
  endpoint: OpenAI's, or your own Whisper server.
- **Set up on the watch**, without a computer: API keys come from your phone's
  browser, and "Continue with ChatGPT" runs on the watch.
- Follow-up questions in the same conversation, a history of conversations,
  and a confirm step with a 2-second countdown before a question is sent.

Developed on a Fossil Gen 6 (hoki). The package is `asteroid-assistant`; the
launcher shows it as **Ask**.

**Status (version 0.1):** recording, transcription upload, streaming
answers, history, the phone setup page and the ChatGPT sign-in (also the
on-watch sign-in page) were tested on the watch against a local mock of the
three services (`tools/mock-provider.py`), not yet with real accounts. OpenAI's
real sign-in page opens in the on-watch page ("Sign in to ChatGPT – To continue
to Ask for AsteroidOS"); a complete sign-in with a real account is untested.

## Using it

1. Hold the blue button and speak. Release to send; slide off the button to
   cancel. Recording stops by itself after 30 seconds.
2. The transcript appears with a 2-second countdown and is then sent. Tap the
   text to stop the countdown; then you can edit it, add to it by holding the
   small mic button, cancel, or send.
3. The answer streams in. Turn the crown or swipe to scroll. Hold the mic
   button to ask a follow-up in the same conversation; **New** starts a new one,
   **More** asks the model to continue an answer that was cut off.
4. History (clock icon) lists earlier conversations. Tap one to read it and
   continue it; hold an entry to delete it.

If you lower your wrist while an answer is still coming, Ask keeps running
until it is complete, and the watch vibrates when it is done.

## Setting it up

Ask needs two things: an **answer provider** and **speech to text**.

| You have | Answers | Speech to text |
|---|---|---|
| An OpenAI API key | OpenAI | OpenAI (same key) |
| A ChatGPT Plus or Pro plan **and** an OpenAI API key | ChatGPT plan | OpenAI API key |
| A ChatGPT plan and your own Whisper server | ChatGPT plan | your server |
| A Claude API key and an OpenAI API key | Claude | OpenAI API key |
| A Claude API key and your own Whisper server | Claude | your server |

- **Claude has no speech-to-text API.** If you use Claude, you also need an
  OpenAI API key or a speech-to-text server.
- **A ChatGPT sign-in cannot transcribe speech:** OpenAI does not allow its
  transcription API with ChatGPT plan tokens. You need an OpenAI API key or a
  speech-to-text server for that part.
- Claude works with an API key only (from the Claude Console). A claude.ai
  subscription cannot be used: Anthropic allows those sign-ins only in its own
  apps.

### API keys from your phone (no computer needed)

1. Connect the watch to the same Wi-Fi as your phone.
2. On the watch: **Settings → Set up from phone**. The watch shows an address
   such as `http://192.168.1.233:8080/`, a QR code of it, and a 6-digit PIN.
3. Open the address on the phone, enter the PIN and the keys (Claude API key,
   OpenAI API key, and if you have one, the address, key and model of your
   speech-to-text server). You can also choose the provider there.
4. Save. The watch stores the keys and stops the page at once.

The page stops after 5 minutes, after 5 wrong PINs, or when you leave it.
**It uses plain HTTP inside your local network:** someone who can read the
traffic of your network could see the keys. Use it only on a network you
trust, and use separate keys with a spending limit for the watch. A Wi-Fi with
client isolation (guest networks) can block the phone from reaching the watch.
The page is also served on the watch's Bluetooth tethering address
(192.168.0.1) for a device connected to the watch that way.

You can also type a key on the watch (**Settings → Enter a key on the watch**),
with the on-screen keyboard. It is slow; the phone page is easier.

The keys are stored in `/home/ceres/.config/asteroid-assistant/secrets.conf`,
readable only by the watch user (mode 0600). Ask refuses the file if its
permissions are more open. Keys are never shown, logged or included in the
image.

### Continue with ChatGPT (on the watch)

**Settings → ChatGPT account → Continue with ChatGPT** opens the sign-in page of
OpenAI on the watch. Sign in with email and password (the keyboard appears for the
fields; the + and − buttons zoom the page). After the sign-in,
Ask opens again and shows "You're using your ChatGPT plan".

- This uses OpenAI's [Sign in with ChatGPT](https://developers.openai.com/siwc/token-sharing-open-source/sign-in)
  for open-source apps: an authorization code flow with PKCE, a one-time
  callback listener on the watch's own `127.0.0.1`, an ID token check
  (signature, issuer, audience, nonce) and a check that ChatGPT plan usage was
  granted. The tokens are stored only on the watch, in
  `~/.config/asteroid-assistant/chatgpt.json` (mode 0600), and refreshed there.
- Requests use your ChatGPT plan and count towards its limits. See and manage
  the usage at <https://chatgpt.com/settings/usage>. Ask itself costs nothing.
- **Sign out** ends the session at OpenAI and deletes the tokens on the watch.
  **Forget account** also removes the watch's registration; you can disconnect
  the app in your ChatGPT settings as well.
- The sign-in page is an embedded browser (Qt WebEngine), in the separate
  package `asteroid-assistant-signin`. It is started only for the sign-in
  (about 160 MB while it is open) and all of its memory is released when it
  closes. It draws pages in software (`chatgpt/web_flags`, default
  `--disable-gpu --enable-low-end-device-mode --renderer-process-limit=1`) and
  runs without Chromium's sandbox when the kernel has no user namespaces. OpenAI's guide asks apps to use the
  system browser and warns that sign-in can be refused in embedded browsers;
  AsteroidOS has no other browser. "Sign in with Google" usually refuses
  embedded browsers: use email and password. If the page does not work for
  you, use the computer route below.

### Optional: from a computer over SSH

Nothing here is needed, but if you have SSH access to the watch:

- `tools/assistant-provision.sh [host]` asks for the keys on the computer and
  writes `secrets.conf` on the watch. The keys go through ssh's input only, not
  the command line.
- `tools/assistant-signin-chatgpt.sh [host] [port]` runs "Continue with
  ChatGPT" in the computer's browser: the watch starts the sign-in and its
  callback listener on its own `127.0.0.1:1455`, the script forwards that port
  with `ssh -L` and opens the sign-in address. The tokens are obtained and kept
  by the watch only. **This needs SSH access to the watch.**

## Settings

The settings page covers the provider, the speech language (automatic by
default), the confirm step (countdown, wait for Send, or send at once), and
deleting the history. Everything else is in
`~/.config/asteroid-assistant/assistant.conf`; see
[`assistant.conf.example`](assistant.conf.example). Notable keys:

| Key | Default | |
|---|---|---|
| `anthropic/model` | `claude-opus-5-5` | also `claude-sonnet-5-5`, `claude-haiku-5-5` |
| `anthropic/effort` | `low` | thinking effort; short answers come faster at `low` |
| `anthropic/fallbacks` | `default` | on a refusal, the API retries on Anthropic's fallback model |
| `openai/model` | `gpt-6.2-sol` | any Responses API model, for example `gpt-6-luna` |
| `chatgpt/model` | `gpt-6.2-sol` | used if your plan offers it, else the first model of your plan |
| `stt/base_url` | `https://api.openai.com/v1` | for your own server, e.g. `http://192.168.1.10:8000/v1` |
| `stt/model` | `gpt-transcribe` | `whisper-1` or what your server expects |
| `main/system_prompt_file` | empty | your own instructions instead of the built-in short-answer prompt |

## Privacy

What leaves the watch: the recorded question (trimmed, as FLAC) to the
speech-to-text service; the transcript, the earlier turns of the conversation,
the system prompt and a line with date, time and locale to the answer
provider. Nothing else: no location, sensor data, contacts or device IDs, and
no telemetry. The conversation history stays on the watch in
`~/.local/share/asteroid-assistant/history.db` (50 conversations or 30 days);
audio is not stored.

## Power

The CPU is kept awake only while recording, transcribing or receiving an
answer, at most 90 seconds per question. The screen stays on while you speak
and while an answer streams in front of you.

## Building

Ask is a Qt 6 / QML app for AsteroidOS. In a Yocto build add the recipe (see
`asteroid-assistant_git.bb` in the hoki build layer) and install
`asteroid-assistant` (the app and `asteroid-assistant-cli`) and, for the
on-watch ChatGPT sign-in, `asteroid-assistant-signin` (needs Qt WebEngine;
enable the recipe's `signin` PACKAGECONFIG).

CMake options: `BUILD_APP`, `BUILD_CLI`, `WITH_SIGNIN` (Qt WebEngine),
`BUILD_TESTS` (Qt Test suite, needs only Qt Core, Network, Sql and OpenSSL; it
runs on the build host).

### Command line

`asteroid-assistant-cli` uses the same code without the UI. Run it as the
watch user (`su ceres`, with `XDG_RUNTIME_DIR=/run/user/1000` for the
microphone):

```
asteroid-assistant-cli health                 # configuration, keys set or missing
asteroid-assistant-cli record 5 /tmp/q.flac   # record from the microphone
asteroid-assistant-cli stt /tmp/q.flac        # transcribe
asteroid-assistant-cli ask "Wie hoch ist der Feldberg?"
asteroid-assistant-cli voice 5                # record, transcribe, ask
asteroid-assistant-cli chatgpt-status
```

### Testing without accounts

`tools/mock-provider.py` (Python 3 with `cryptography`) imitates the Claude
Messages API, the OpenAI Responses API, a transcription endpoint and the Sign in
with ChatGPT server, checks every request against the rules the app must
follow, and can inject errors, refusals, slow and broken streams. Run it on a
computer, forward it to the watch with `ssh -R 18080:127.0.0.1:18080 <watch>`
and point the base URLs in `assistant.conf` at it, for example
`anthropic/base_url=http://127.0.0.1:18080/s/slow`. See the script's help.

## License

GPL-3.0-only. See [LICENSE](LICENSE).
