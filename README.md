# LocalSend for Haiku

Native Haiku client for [LocalSend](https://localsend.org): share files and text
messages over your LAN with any device (Android, iOS, Windows, macOS, Linux)
running LocalSend — no internet, no accounts, no third-party servers.

![LocalSend on Haiku](screenshots/LocalSend_V1.0.png)

If LocalSend for Haiku saves you time, consider supporting development: [![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-atomozero-yellow?logo=buymeacoffee)](https://buymeacoffee.com/atomozero)

## Features

* Native Haiku GUI and CLI clients — no Flutter, no runtime, just the system kits
* Automatic LAN device discovery via multicast, with HTTP fallbacks so peers
  are found even when multicast does not get through: a scan of the local
  `/24` at startup, on network changes and on refresh, and any device that
  sends you something appears in the list (useful with Windows machines whose
  multicast leaves through a Hyper-V/WSL virtual adapter)
* Secure HTTPS transfers with self-signed TLS certificates; the certificate's
  SHA-256 is the device fingerprint
* Send files and text messages to any LocalSend-compatible device; text
  messages are shown, not saved as files, like in the official app
* Share files through a browser-downloadable link, with a **QR code** so a phone
  can grab them by pointing the camera
* **Shared board**: publish files once and every Haiku peer on the LAN sees them
  in real time and can download them (or auto-sync them from favorites and
  priority contacts)
* **Desktop replicant**: a drop zone on your desktop — drop files to publish them
  on the board, Shift+drop to send them straight to all online favorites
* **Send to circle**: one click sends files to every online favorite at once
* Drag & drop support and a Tracker context-menu entry ("Send with LocalSend")
* Favorites, transfer history, notifications, and PIN protection — enforced both
  when receiving and when sending to a PIN-protected peer
* The history window lists received files straight from their BFS attributes
  (a query across all volumes), so it is never out of sync with the disk;
  double-click an entry to open it (files saved on a volume without
  attributes or queries, e.g. a FAT USB stick, are not listed)
* Scriptable with `hey` (see [Scripting](#scripting))
* Board access control: expose it to everyone, to favorites only, or to a
  dedicated **priority-contacts** allow-list keyed by TLS fingerprint
* Integrity-checked transfers: received files are verified against the sender's
  `sha256` and discarded on mismatch
* Received files land in your **Downloads** folder with their MIME type, their
  original modification date and BFS attributes recording who sent them; the
  sender attribute is indexed, so a query (Tracker's Find "by formula", or
  the `query` command) finds every file a device sent you
* Files of any size stream straight between disk and network, never loaded
  whole into memory
* Follows network changes (new address, cable or Wi-Fi reconnected) and
  re-announces itself at once
* Parallel file uploads for improved performance, in both directions: the
  server handles connections concurrently, so a pending accept dialog does
  not block anyone else
* Localized via the Haiku Locale Kit (English, Italian, Japanese, Chinese,
  Spanish) — the UI follows your system language automatically
* No external dependencies beyond Haiku system libraries, OpenSSL and libqrencode

## Quick start

### GUI (recommended)

```
make
./LocalSend
```

The GUI window shows discovered devices on the LAN. Select a device and:
- Click **"Send file..."** to send files (or drag files onto the window)
- Click **"Send text..."** to send a text message
- Click **"Send to circle..."** to send files to every online favorite at once
- Click **"Share via link..."** to generate a browser link and its QR code
- Click **"Board"** to open the shared board window
- Click **★** to add/remove a device from favorites

Incoming transfers show an accept/reject dialog (favorites are auto-accepted)
and saved files go to your Downloads folder.

### The circle and the shared board

The **circle** is your set of favorite devices (★). Two ways to share with it:

- **Push**: "Send to circle..." (or Shift+drop on the desktop replicant) sends
  the files immediately to every favorite currently online. With "Auto-accept
  from favorites" enabled on their side, files arrive silently.
- **Board**: publish files on your board (drop them on the desktop replicant, or
  "Board" → "Add files..."). Every Haiku peer on the LAN is notified in under a
  second, sees the list in its own Board window, and downloads what it wants with
  a double click. Enable **"Auto-download from favorites and priority contacts"**
  (Settings → Board) to sync new board files automatically — already-downloaded
  files are remembered and never fetched twice.

The board is served on port 53318 with the standard LocalSend v2.2 download API,
so official LocalSend clients (and browsers, via the share link) can also browse
and download it.

### Who can see the board

**Settings → Security → "Board visible to:"** controls board access:

- **Everyone** (default) — anyone on the LAN can browse and download.
- **Favorites only** — restricted to your circle (★).
- **Priority contacts only** — restricted to a dedicated, hand-picked allow-list,
  separate from favorites. This is the tightest option: a favorite does *not* get
  board access automatically — you add each PC on purpose. Right-click a device in
  the list → **"Add to priority contacts"** (they show a purple dot), and manage
  the full list — including offline ones — via **"Manage priority contacts…"**.
  Identity is the device's TLS fingerprint, so it can't be spoofed by renaming.

Access is granted by the peer's fingerprint (Haiku peers send it) or by the IP of
a known online device in the chosen list; everyone else gets 403.

### Desktop replicant

Enable **"Show replicants"** in the Deskbar menu, open Settings → Integration, and
drag the drop-zone widget onto your desktop. The replicant shows a badge with the
number of files on your board and a green dot per online favorite; it survives
reboots and keeps working even when the app is closed (drops relaunch it
automatically). Right-click it for quick actions, remove it via its dragger menu.

### Tracker integration

```
make install-addon
```

Right-click any file in Tracker → Add-ons → **"Send with LocalSend"**.

### CLI

**Send files:**
```
./localsend-send <host> <file> [file...] [--pin PIN] [--port PORT] [--alias NAME]
```

**Receive files:**
```
./localsend-receive [--dir FOLDER] [--port PORT] [--alias NAME] [--pin PIN] [--auto]
```

## Settings

The settings window is organized into tabs:

- **General** — device alias and download folder
- **Network** — listening port
- **Receiving** — PIN, quick save, auto-accept from favorites
- **Board** — board visibility, auto-download, priority-contacts list
- **Integration** — Deskbar and desktop replicants

Settings, history, favorites, priority contacts and the board registry are
flattened `BMessage`s; files in the plain-text format of 1.5.3 and earlier are
read once and converted on the next save. They and the device's TLS identity (`tls_key.pem`,
readable only by you, and `tls_cert.pem`) are kept in
`~/config/settings/LocalSend`. The identity is created on first launch and
reused afterwards, so the device fingerprint stays the same across restarts.
Files written by older versions (`localsend_*` in the folder the app was
launched from, usually your home) are moved there automatically.

Received files carry these attributes, readable with `listattr` and
searchable with a query such as `query 'LocalSend:sender == "Pixel 8"'`:

- `LocalSend:sender` — the sender's device name (indexed)
- `LocalSend:fingerprint` — the sender's fingerprint
- `LocalSend:received` — when the file arrived

Files shared on the board follow renames and moves in Tracker; a file that is
deleted or moved to the Trash leaves the board. Board files keep their id while
they stay on the board, so a peer that is downloading one is not confused by
another file being added or removed.

## Scripting

LocalSend answers `hey` (suite `suite/vnd.LocalSend-app`):

```
hey LocalSend get Alias
hey LocalSend set Alias to "Office"
hey LocalSend count Device
hey LocalSend get Device 0                  # or: Device "Pixel 8"
hey LocalSend do Device "Pixel 8" with path=/boot/home/photo.png
hey LocalSend do Device 0 with text="hello"
hey LocalSend count Board
hey LocalSend do Board with path=/boot/home/report.pdf
```

A device is addressed by index, alias or fingerprint. `do Device` sends the
files in the `path` (or `refs`) fields, or the message in `text`.

## Install (package)

Prebuilt Haiku packages are provided as `localsend-<version>-1-x86_64.hpkg`.
Double-click to install with HaikuDepot, or:

```
pkgman install localsend-1.5.1-1-x86_64.hpkg
```

## Build

Requires Haiku with GCC, OpenSSL (`openssl_devel`), libqrencode
(`qrencode_devel`), and standard system libraries (`libbe`, `libnetwork`,
`libtracker`).

```
make                  # builds everything: GUI, CLI tools, add-on, replicants, catalogs
make install-addon    # installs the Tracker context-menu add-on
make install-catalogs # installs locale catalogs for testing (non-packaged)
make check            # runs all protocol-level unit tests
make test-receive     # receive-side protocol tests only
make test-board       # shared-board protocol tests only
make clean            # removes all build artifacts
```

### Translations

The UI uses the Haiku Locale Kit and follows your system language
(Preferences → Locale). Translatable strings are the `B_TRANSLATE(...)` calls in
the source; translations live in `locales/<lang>.catkeys`.

To add or update a language:

```
make catkeys              # regenerate locales/en.catkeys after string changes
# copy en.catkeys to locales/<lang>.catkeys and fill in the translations
make catalogs             # compile locales/*.catkeys into .catalog files
make install-catalogs     # install them for local testing
```

Keep the fingerprint on the first line of each `.catkeys` identical to
`en.catkeys` — it ties the translations to the exact set of source strings.

Note: the `LocalSendDesktop` replicant binary is registered in the MIME database
by `mimeset` during the build. If you move it, run `mimeset -f LocalSendDesktop`
on the new location so Tracker can restore the desktop replicant after a reboot.

## Protocol conformance

Implements the LocalSend **v2.2** protocol and interoperates with the official
clients. Discovery uses multicast (`224.0.0.167:53317`) with the HTTP `/register`
two-way fallback; transfers use HTTPS with a self-signed certificate whose SHA-256
is the device fingerprint. Peers stay visible over HTTP when multicast is missing,
and a steady announce timer keeps them from being pruned.

Endpoints served: `/info` (v1 and v2), `/register`, `/prepare-upload`, `/upload`,
`/cancel` (upload API) and `/prepare-download`, `/download` (download API, used by
the shared board and browsers). While the board is shared, the download API is
answered on the main port too, as the `download` flag in the announcement
promises, and also on the board's own port.

Every outgoing HTTPS connection presents the device certificate as a TLS client
certificate (mutual TLS). Recent official clients require it: without it they
refuse the handshake, and they ignore a `register` or reject a `prepare-upload`
whose claimed fingerprint is not the SHA-256 of that certificate. The CLI sender
uses the same identity as the GUI and `localsend-receive`.

The sender computes the `sha256` of every file before `prepare-upload`, so a
receiver can verify it. A text message travels in the `preview` field of a single
`text/*` file of at most 16 KiB: the receiver shows it and answers `204`, as in
the official app.

Security and robustness details:

* **PIN** protection is honored in both directions and on both APIs: the receiver
  answers `401` until the correct `?pin=` is supplied, and the sender prompts for
  the PIN and retries when a peer requires one.
* **Session/IP binding**: `upload` is accepted only from the same IP that ran
  `prepare-upload`; a valid token replayed from another address is rejected with
  `403`, as is a second upload of a file that is already arriving.
* **Board page**: file and device names are HTML-escaped, and downloads carry an
  RFC 6266 `Content-Disposition` (ASCII fallback plus `filename*` in UTF-8).
* **Integrity**: when the metadata carries an `sha256`, the received bytes are
  hashed and compared before anything touches disk; a mismatch is discarded and
  answered with `422` (protocol v2.2).
* **Status codes**: `prepare-upload` returns `200`/`204`/`400`/`401`/`403`/`409`/
  `429`, and `upload` returns `400` for missing parameters, `409` while another
  session is in progress, `403` for an invalid token and `422` on a checksum
  mismatch. A generous rate limit answers `429 Too Many Requests` to floods.

The download API is centered on the Haiku shared board: its session id is stable
(`board`), so a client that resends `?sessionId=` after a refresh resumes the same
session, and access is granted by contact identity or, as an alternative, by the
configured PIN.

Run the protocol-level unit tests with `make check`.

## License

MIT — see [LICENSE](LICENSE). Copyright © 2026 atomozero. Not affiliated with the
LocalSend project; interoperates with it via the published v2.2 protocol.

## Be careful
> **Developer's Note**: This software may contain traces of peanuts and LLM. It
> has been developed with passion for the Haiku platform.

## Support

If you find this project useful, you can buy me a coffee: [![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-atomozero-yellow?logo=buymeacoffee)](https://buymeacoffee.com/atomozero)
