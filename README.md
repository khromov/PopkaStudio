# PopkaStudio

**Design watch screens for ESP32 boards in your browser — and see them on the real watch in one click.**

[Русская версия](README.ru.md) · [Video: how it started (YouTube)](https://www.youtube.com/watch?v=NHNoKUa2cDg) ·
[Support the project](#support-the-project)

![PopkaStudio](docs/screenshots/editor.png)

PopkaStudio is a visual editor for screen interfaces on ESP32 boards — a round 1.75″ watch, a 7″ ESP32-P4 display,
a square 4″ panel, a rectangular 2.06″ watch, a tiny 1.47″ ESP32-C6 screen and, from the community, the 3.5″
WT32-SC01 Plus, the GUITION square 4″ panel, the rectangular 1.8″ AMOLED, the small round 1.43″ AMOLED and the rectangular 1.83″ LCD. New in 3.0: **PopkaWatch for iPhone** —
the weather and the time for your watch from your phone. You put together a watch face, apps and screens from ready parts, link them like frames in Figma, and
press **Load** — the board gets firmware built from exactly what you made, running smoothly at 60 frames per second.

The preview is not a mock-up: it is **the board's own code**, compiled to WebAssembly. What you see in the editor is
what the watch shows, pixel for pixel — the same fonts, the same animations, the same touch.

## What it can do

- **Watch faces from layers** — sixteen clock styles (Hairline, LCD, Neon, Flip, Comet, Hands and more), a dot
  clock, date lines, curved text along the edge, weather, steps, battery, forecast, a starry sky with meteors, pixel
  art (meet **Popka**, the parrot). Move, resize, recolor everything; any number of copies.
- **Apps** — a gallery of cards (as on modern smartwatches) that comes up from below or in from the side, Weather with real data and several cities, Steps (the
  motion chip's own pedometer), Display brightness, Battery, a Music player, a voice Recorder, three self-playing
  snake games, and About and Power — live cards about the board itself (processor, memory, battery, temperature,
  sound, motion; voltages).
- **Pomodoro** (new in 2.6, by [YKatrechko](https://github.com/YKatrechko)) — a focus timer on every board: focus
  intervals and breaks, a long break after every four, Skip, Reset and Auto-start, three beeps when one ends, its own
  settings on the watch. On the round watch the time left runs along a ring at the edge; on a rectangle — along the
  screen's frame.
- **PopkaWatch for iPhone** (new in 3.0) — a companion app for the 2.06 and the round watches: the weather of your
  cities and the exact time go to the watch over Bluetooth, its battery and steps come back. See
  [The iPhone app](#the-iphone-app).
- **Quick settings you build yourself** (new in 3.0; the 2.06 and the round watches) — buttons and sliders anywhere
  inside the glass, what each does, its shape, icon and colors, a status line, pages, editing right on the watch.
- **Vacuum** (new in 3.0; the 2.06 and the round watches) — a robot-vacuum app, every part a layer.
- **Dot morph and Dot watch face** (new in 3.0) — one set of dots flows from the Agent's orb into a clock, the date,
  the weather or your own text.
- **Load and Live over Wi-Fi** (the 2.06 and the round 1.75C) — no cable once the watch has your Wi-Fi. The 1.75C
  listens while it is on USB power, any charger.
- **Agent** (new in 2.7) — a face for a voice assistant, on every board: a **dot face** (the dot snake's board of
  29 × 29 dots: happy, laughing, angry, sad, in love, confused, scared, done…) or a **dot orb** (340 dots on a ball:
  listening, thinking, searching, speaking, happy, angry, error, sleeping…), twelve moods each, or all of them in
  turn. A tap shows the next mood; the `agent` command over USB sets it, so an assistant of your own can drive it.
  Round on every board — a circle in the middle of a rectangle.
- **Weather widgets** (new in 2.2) — the temperature huge with the sky moving inside its digits, the next 12 hours
  as a curve, an old barometer, what to wear, a little weather buddy, pixel weather, the week ahead. The big clock
  makes room for them by itself; on the rectangular boards each has two layouts.
- **Radio** (round watch, 7″ board, 4″ square) — internet radio over Wi-Fi: tens of thousands of free stations from
  the [Radio Browser](https://www.radio-browser.info) catalog in folders (Top, genres, countries), favorites with a
  heart, the song that's playing. On the round watch — an equalizer of rays along the edge that dances to the real
  sound, and a screen made of layers you can move, recolor, resize or hide; on the 7″ board — one screen with two
  knobs like a real receiver, volume and tuning; on the 4″ square — a tall tuning window and big buttons.
- **Quick settings** — swipe down on the home screen: brightness, volume, Wi-Fi, Always On, lock, screen off — all
  real. One look on the round watch, four on the 7″ board, with app shortcuts and the player, a strip on the 4″ square.
- **Video** (7″ board) — clips from a microSD card, decoded in hardware, or straight from your computer over Wi-Fi with
  **Stream**. Add a clip with **+**: PopkaStudio converts it (needs [ffmpeg](https://ffmpeg.org)) and writes it to the
  card.
- **A map of screens** — every screen at once, links drawn as curves; tap a card or a layer to open a screen, with
  transitions.
- **Try** — use the watch right in the editor, the mouse as your finger.
- **Live** — with the board on USB, moves and colors change on the watch as you drag them, no Load needed.
- **It knows your board** — the dot next to the board's name: green — this project is on it, blue — PopkaStudio
  firmware from another project or an older version, yellow — someone else's firmware. **Check the board** reads it
  without writing anything; **Save its firmware** keeps a copy of someone else's firmware before your first Load.
- **System** — Always On display, what the side buttons do (screen off, lock), waking up by touch, raising your
  wrist or a button, Wi-Fi (exact time and fresh weather), Bluetooth: one tile, a menu with how each is set, the
  switches and settings in the right card.
- **Make your own** — a layer, a whole screen with a firmware of its own, a ready project: each in a folder of yours, with
  a guide an AI assistant can work by. It shows in the editor as you write it, updates never touch it, and you can send it to
  everybody from the browser: [DEVELOPMENT.md](DEVELOPMENT.md).
- **Only what you add gets in.** A layer you don't use isn't in the firmware at all — no code, no fonts, sensors off.
- **macOS, Linux and Windows** (Windows new in 2.8, by [wufwufmakc](https://github.com/wufwufmakc)) — the editor
  is a page in your browser; a small helper on your computer builds the firmware and writes it over USB.

![The Agent's dot face, twelve moods](docs/screenshots/agent-faces.png)

![The Agent's dot orb, twelve moods](docs/screenshots/agent-orbs.png)

![The map of screens](docs/screenshots/map.png)

## The boards

- [Waveshare ESP32-S3-Touch-AMOLED-1.75C](https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm): a round 1.75″
  AMOLED, 466 × 466, touch, a motion sensor, a speaker and microphones.
- [Waveshare ESP32-P4-WIFI6-Touch-LCD-7B](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-7b.htm) (new in 2.0): a 7″
  screen, 1024 × 600, touch, Wi-Fi 6 through its ESP32-C6, a speaker, microphones and a microSD card slot. Its
  screens are laid out for a wide display — a grid gallery, weather with a chart, a home screen with the date and the
  weather along the top — and its transitions are short and calm. Both chip revisions (v1.x and v3) are recognized by
  themselves. New in 2.2: hold it **tall** too (600 × 1024, USB at the bottom) — every screen has its own tall layout;
  wide or tall is picked when you create a project (Video is wide only for now).
- [Wireless-Tag WT32-SC01 Plus](https://www.seeedstudio.com/ESP32-Development-board-WT32-SC01-p-4735.html) (new in 2.2,
  **community board** by [dimonmontana](https://github.com/dimonmontana)): a 3.5″ screen, 320 × 480, touch, ESP32-S3.
  Tall or wide — picked when you create a project. Faces, Weather, the gallery, Settings, About, quick settings and the
  games, and the weather widgets when it's wide; no sound, radio or video yet.
- [Waveshare ESP32-S3-Touch-LCD-4B](https://www.waveshare.com/esp32-s3-touch-lcd-4b.htm) (new in 2.3): a square 4″
  screen, 480 × 480, touch, ESP32-S3, a battery connector, a speaker and microphones — it fits a wall box. Every
  screen is laid out for the square: the home screen and the gallery, Weather, Settings, About, quick settings, Battery
  and Power, Music, Recorder, Radio, the weather widgets; Bluetooth, the buttons and Always On too. **Early support:**
  it runs at 60 fps, but some things haven't been tried on the board yet (a real battery, the speaker by ear, Bluetooth
  from a phone), screens drop frames while the radio plays, and the motion sensor isn't used yet. No Video.
- [Waveshare ESP32-S3-Touch-AMOLED-1.75](https://www.waveshare.com/esp32-s3-touch-amoled-1.75.htm), also -B and -G
  (new in 2.5): the same round 1.75″ watch as the 1.75C, with its chips wired to other pins, plus a clock chip that
  keeps the time, 16 MB of flash, a microSD slot and, on the -G, GPS. Everything the 1.75C has works on it, and its
  Music player also plays MP3 and WAV files from the microSD card (the `/music` folder) — that part is by
  [YKatrechko](https://github.com/YKatrechko). The card must be FAT32: exFAT isn't read, and most cards over 32 GB come
  in exFAT, so format those to FAT32 first. **Early support:** a real battery, waking up by motion and the clock
  keeping the time while the board is off haven't been tried yet, and GPS isn't used yet. No Video.
- [Waveshare ESP32-S3-Touch-AMOLED-2.06](https://www.waveshare.com/esp32-s3-touch-amoled-2.06.htm) (new in 2.8): a
  rectangular 2.06″ AMOLED watch with a strap, 410 × 502, touch, the round 1.75C's chips (a motion sensor, a speaker
  and microphones), a clock chip and a microSD slot. Every screen is laid out for a rectangular watch: the home screen
  with the date and the weather along the top, the gallery of pills, Weather, Settings, About in tiles, Power, Battery,
  Steps, Music, Recorder, the radio's poster, the games, Pomodoro along the glass, the Agent and the weather widgets;
  Always On, the buttons, raising your wrist and Bluetooth too. New in 3.0: **held wide** too (502 × 410, turned left
  or right, every screen with its own wide layout and a Bento or Drum gallery), **PopkaWatch projects** (Vertical or
  Horizontal, a 180° button), **Load and Live over Wi-Fi**, quick settings you build yourself, the iPhone app, a palm
  over the screen sends it to Always On, it goes dark by itself when it lies still, and the glass's round corners are
  measured (R 114 px). **Early support:** the vibration motor isn't used yet. No Video.
- [GUITION ESP32-4848S040](https://www.guition.com/esp32-display-module/4-inch-esp32s3-display-module) (new in 2.9,
  **community board** by [megane999](https://github.com/megane999)): a square 4″ screen, 480 × 480, touch, ESP32-S3, 16 MB of
  flash and 8 MB of PSRAM — a wall panel. Every screen is laid out for the square, as on the 4B, and it runs the same
  way (~56 fps — what this panel's timing gives). There is no battery, no speaker, no microphones and no motion sensor
  here, so the studio doesn't offer Music, Recorder, Radio or the battery's screens; the weather widgets, the games,
  Pomodoro and the Agent are all there. Not tried on the board yet: Bluetooth, Always On over a long time and Live.
  **Its USB is a CH340 bridge, not the chip's own** — the board appears as `/dev/cu.usbserial-…` on a Mac
  (`/dev/cu.wchusbserial…` with WCH's own driver) and as a COM port on Windows.
- [Waveshare ESP32-S3-Touch-AMOLED-1.8](https://www.waveshare.com/esp32-s3-touch-amoled-1.8.htm) (**community
  board** by [khromov](https://github.com/khromov)): the V2 board — a CO5300 panel and a CST820 touch (the original
  SH8601 / FT3168 one isn't supported). A rectangular 1.8″ AMOLED, 368 × 448, touch, the 2.06's chips (a motion sensor,
  a clock chip, a speaker) and one microphone. It shows the 2.06's watch screens at its own size; the motion sensor's
  interrupt reaches only its I/O expander, so raising it is noticed by reading the sensor over I2C, as HaloWatch does.
  Its Music player also plays MP3 and WAV files from the microSD card's `/music` folder (FAT32). **Early support:** a
  real battery, charging and sleep haven't been tried yet. No Video.
- [Waveshare ESP32-C6-LCD-1.47](https://www.waveshare.com/esp32-c6-lcd-1.47.htm) (new in 3.0): the first ESP32-C6 — a
  tiny 1.47″ screen, 172 × 320, no touch, Wi-Fi 6 and Bluetooth 5 that work at the same time, an RGB LED and a microSD
  slot. **Early support:** the Big clock only, tall or wide; with Wi-Fi and Bluetooth both on it works as a bridge —
  what comes over Wi-Fi goes on over Bluetooth to another board. Tried in the preview and by building; not on the
  board yet.
- [Waveshare ESP32-S3-Touch-AMOLED-1.43C](https://www.waveshare.com/esp32-s3-touch-amoled-1.43c.htm) (**community
  board** by [khromov](https://github.com/khromov)): a small round 1.43″ AMOLED, 466 × 466 — the round 1.75C's screen
  under a smaller glass, so it shows the round watch's screens as they are — with touch, a speaker, two microphones
  and a battery connector; 8 MB of flash. It has no motion sensor (no Steps, no waking by a raise), no clock chip and
  no card slot, and its PWR button only switches the board on and off, so the studio doesn't offer the Steps layers,
  Raise or PWR for it (a few pieces that carry a step count or the motion — Four sides, a curved line's Steps, About's
  Motion — are still there, with no data). Its battery
  has an ETA6098 charger but no I2C power chip (the other battery boards here have an AXP2101): the percent is read
  off the battery's voltage — an estimate — and the board knows of USB only
  while the battery charges or a computer talks to it: on a charger with a full battery it behaves as on battery, and a
  cable put in while it sleeps wakes it only if the battery then starts to charge (near full it doesn't: wake the watch,
  then put the cable in). Its panel is written at 80 MHz, as on the other AMOLED boards here — above the 50 MHz of the
  panel chip's datasheet and the 40 MHz of Waveshare's examples; clean on the one board tried. The iPhone app isn't
  offered for it yet: next to a full project there was not enough memory left to start Bluetooth. If it
  was switched off with PWR, press PWR to start it; for a Load that can't reach it — hold BOOT and press PWR (its way
  into the loader, by Waveshare's page). **Early support:** tried on
  the board — the screen, touch, Music and the Recorder (the speaker, both microphones), the battery, Always On,
  sleep and waking by a touch and by BOOT; not tried yet — Wi-Fi, Bluetooth and the iPhone app, a long run on the
  battery. No Video.
- [Waveshare ESP32-S3-Touch-LCD-1.83](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.83) (**community board** by
  [khromov](https://github.com/khromov)): a rectangular 1.83″ screen, 240 × 284 — not an AMOLED but an IPS LCD (an
  ST7789P panel on plain SPI, with a backlight) and a CST816 touch — and otherwise the 1.8's chips: a power chip, a
  motion sensor, a clock chip, a speaker, two microphones and a microSD slot; 16 MB of flash. It shows the 2.06's
  watch screens at its own, smaller size — their places and the interface's fonts at 0.585 of the 2.06's. Its panel
  has no frame-sync line, so the frames keep step with a timer (a fast-moving edge can tear). The studio doesn't offer
  Quick settings for it yet (the panel's editor lays the buttons out at the 2.06's size), nor six of the weather
  widgets and the week arc (they don't fit 240 px). Its Always On is the dimmest face still readable (an LCD's
  backlight shows even at 0.1 %), and it keeps the board awake: the backlight has no light while the chip really
  sleeps, so on the battery Always On costs about as much as a dim awake screen. Its panel is written at 80 MHz
  (Waveshare's examples use 24); clean on the one board tried. **Early support:** tried in the studio and on the
  board — the screen and touch, the watch face, the gallery and every app, the speaker and the microphones, Wi-Fi and
  Bluetooth, Always On, the clock chip, the motion sensor and running on the battery; not tried yet — a microSD card
  and the iPhone app. No Video.

Choose the board when you create a project; each project is for one board.

Boards that other people add are listed here as **community boards**: their authors tested them, I haven't — often I
don't have that board ([CONTRIBUTING.md](CONTRIBUTING.md)).

![The board](studio/web/img/board-amoled175.webp)

![The 7″ board in PopkaStudio](docs/screenshots/p4.png)

![The 4″ square board in PopkaStudio](docs/screenshots/lcd4b.png)

![The eight boards in PopkaStudio's start window, the AMOLED 1.8 picked](docs/screenshots/amoled18.png)

## The iPhone app

**PopkaWatch for iPhone** (new in 3.0) gives your watch the weather of your cities and the exact time over Bluetooth,
and shows its battery and steps on the phone — no Wi-Fi on the watch needed. For the AMOLED 2.06 and the round
1.75C / 1.75 (on the round ones it hasn't been tried on a board yet).

It isn't in the App Store: you build it on your Mac with Xcode, free, with your own Apple ID.

1. Install PopkaStudio (below) and [Xcode](https://apps.apple.com/app/xcode/id497799835) 16 or newer. You need an
   iPhone with iOS 18 or newer.
2. Open `ios/PopkaWatch.xcodeproj` from your PopkaStudio folder in Xcode.
3. Pick the **PopkaWatch** target → **Signing & Capabilities** → **Team**: your Apple ID (Add an Account… if it's not
   there). The app's bundle id ends with your team by itself, so it's yours.
4. Plug in the iPhone, choose it at the top of Xcode and press **Run** (▶). The first time, on the iPhone: Settings →
   General → VPN & Device Management → trust your developer certificate, and turn on Developer Mode if it asks.
5. In PopkaStudio: open your watch's project → **System → App** on → **Load**. On the watch, open the **Phone** screen in
   the gallery and tap **Pair**; then open the app on the iPhone — it finds the watch.

With a free Apple ID the app works for 7 days; then press Run in Xcode again (your settings stay).

## Install — macOS and Linux

One command:

```bash
curl -fsSL https://raw.githubusercontent.com/PopaSpinka/PopkaStudio/main/install.sh | bash
```

Prefer to look first? `git clone https://github.com/PopaSpinka/PopkaStudio.git`, read `install.sh`, run
`./install.sh`.

It puts PopkaStudio into its folder (`~/PopkaStudio`): its own Python with numpy, Pillow and pyserial
([uv](https://docs.astral.sh/uv/)), [arduino-cli](https://arduino.github.io/arduino-cli/) and the fonts. The ESP32 core
4.0.0 and its tools go where arduino-cli keeps them — `~/Library/Arduino15` on a Mac, `~/.arduino15` on Linux — and
they are the big part: about 9 GB, 5–20 minutes the first time. On
Linux it asks for your password once, to let you use the USB port (then log out and back in).

Then:

```bash
popkastudio
```

It opens **http://localhost:8466**.

**Updates:** when a new version is out, a blue number appears on the heart at the top right — how many updates
since yours. Click it to see what's new in each one, then **Update**: PopkaStudio updates itself and restarts, and you
**Load** your project again. The heart's window shows your version too, and its **Check** button checks right away.
(Running `install.sh` again updates too.) Your projects and everything you made stay as they are; if you changed
PopkaStudio's own files, your changes come along. A version that doesn't suit you — **Back to …** in the same window, or
`popkastudio back` in the terminal.

## Install — Windows 10 and 11

New in 2.8, ported by **[wufwufmakc](https://github.com/wufwufmakc)**. In PowerShell (no administrator needed):

```powershell
powershell -ExecutionPolicy Bypass -c "irm https://raw.githubusercontent.com/PopaSpinka/PopkaStudio/main/install.ps1 | iex"
```

It needs [git](https://git-scm.com/download/win): if you don't have it, `winget install --id Git.Git -e`, then open a
new PowerShell window. Prefer to look first? `git clone https://github.com/PopaSpinka/PopkaStudio.git`, read
`install.ps1`, run `powershell -ExecutionPolicy Bypass -File .\install.ps1`.

It puts the same things as `install.sh` into `%USERPROFILE%\PopkaStudio` (the ESP32 core and tools go to
`%LOCALAPPDATA%\Arduino15`: about 7 GB, 5–20 minutes the first time), plus a **PopkaStudio** shortcut in the Start menu and the command `popkastudio`.

Then: **PopkaStudio** in the Start menu, or in a new terminal window:

```powershell
popkastudio
```

It opens **http://localhost:8466**. The small PopkaStudio window in the taskbar is its helper: close it to stop
PopkaStudio. The board needs no driver — it shows up as a COM port. Updates come as on a Mac: the number on the heart,
then **Update**. Video's **+** needs ffmpeg: `winget install ffmpeg`.

Windows support is new: if something doesn't work, open an [issue](https://github.com/PopaSpinka/PopkaStudio/issues)
with the log from the PopkaStudio window.

## First steps

1. Pick your board on the left of the start window, then **New** — a project. It starts as an empty black watch face: you add only what you need.
2. Add parts from the tiles at the top of the left card: **Home** (saved and built-in faces and all their parts),
   **App**. A tile with a green frame is already in your project. Next to them, **System** — Always On, the
   buttons, Wi-Fi and Bluetooth.
3. Connect the board with a USB-C cable and press **Load** (top right). The first Load builds everything and takes a
   minute or two; the next ones are faster.

Wi-Fi is off in a new project — the clock takes its time from your computer at each Load. Choose **From: Wi-Fi** for
a clock's time or pick a weather city, and the Wi-Fi window lists the networks your board sees.

Your projects are saved on your computer, in a folder of yours beside PopkaStudio (`PopkaStudio-mine/projects/`):
updating, deleting or reinstalling PopkaStudio doesn't touch them. The Wi-Fi password stays on your computer too
(`studio/secrets/`) and goes only into the firmware it builds.

To go back to the firmware that was on the board, use the copy from **Save its firmware** (`studio/backups/`,
with `restore.txt`), or see [Waveshare's examples](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C) for
the factory demo.

## Trouble?

- **No board in the list** — try another cable (some carry only power). Linux: did you log out and back in after
  installing? Ubuntu's ModemManager can grab the port: `sudo systemctl stop ModemManager`. Windows: a COM port opens in
  one program at a time — close the Arduino IDE or a serial monitor that has it.
- **Load can't reach the board** — PopkaStudio shows how: hold **BOOT**, plug the cable in again, then **Load
  again**.
- **Load failed** — the log is under the Load button; open an [issue](https://github.com/PopaSpinka/PopkaStudio/issues)
  with it.
- **The board hangs** — hold PWR for 8–10 seconds, then turn it on again.

## Privacy

No accounts, no telemetry. The editor talks only to [Open-Meteo](https://open-meteo.com) (the weather for the cities
you pick), [Zippopotam.us](https://zippopotam.us) (when you look up a US ZIP code) and GitHub — at most once an hour, for
the list of PopkaStudio's releases (the same request any browser makes; nothing about you is sent). The watch connects to
your Wi-Fi only for the time, the weather and the radio, and only if you turn Wi-Fi on. **Radio** asks the
[Radio Browser](https://www.radio-browser.info) catalog for its lists of stations, tells it when you start one of its
stations (an anonymous count of listens, as the catalog asks its apps to), and plays the stream straight from the
station's own server. **Stream** (the 7″ board's Video), while
it's on, lets your board download the clips of one folder from your computer over your local network — nothing else,
nothing written.

## Radio stations

![Radio in PopkaStudio](docs/screenshots/radio.png)

PopkaStudio stores, records and rebroadcasts no audio. **Radio** is a player: you pick stations from the
[Radio Browser](https://www.radio-browser.info) community directory or add your own, and the watch plays each stream
straight from the broadcaster's server, as any internet radio does. A new project starts with stations whose
broadcasters publish their links for other players: [Radio Paradise](https://radioparadise.com/listen/stream-links)
(four mixes), Radio Swiss Classic and Radio Swiss Jazz.

Station names, programs and music belong to the stations and their rights holders; PopkaStudio is not affiliated with
or endorsed by any of them. Each broadcaster's own terms apply to your listening, and some allow personal use only.
Broadcasters: to have your station taken out of the defaults (or put in), open an
[issue](https://github.com/PopaSpinka/PopkaStudio/issues) or write to **lastmail.sk@gmail.com**.

## Plans

I'm going to keep developing PopkaStudio — I love ESP32 boards and devices like them, and making beautiful
interfaces for them that run flawlessly at 60 fps and more.

- More boards, and the 4″ square tuned to the end: its battery, sound, Bluetooth and motion sensor.
- Your own GIF or video clip as a pixel-art layer, in seconds.
- More apps and widgets, more watch faces.
- Even smoother motion and longer battery life.

**Like PopkaStudio?** Subscribing to [the YouTube channel](https://www.youtube.com/@PopaSpinka?sub_confirmation=1) is
free and helps a lot — there's a button for it in the heart's window too.

**Board makers:** want your board in PopkaStudio and the Halo library, tuned for smooth 60+ fps? Write to
**lastmail.sk@gmail.com**.

**Want to help?** Send a layer or a screen of your own ([DEVELOPMENT.md](DEVELOPMENT.md)); pull requests are welcome, a new
board too — see [CONTRIBUTING.md](CONTRIBUTING.md).

## Support the project

PopkaStudio is free and open source. If you'd like to say thanks and help it grow — every new board in it starts with
buying that board — you can support it through [GitHub Sponsors](https://github.com/sponsors/PopaSpinka) (monthly or
once, any amount), on [Buy Me a Coffee](https://buymeacoffee.com/popaspinka) (by card, no account needed) or on
[Boosty](https://boosty.to/popaspinka). The **Sponsor** button at the top of this page on GitHub leads there too.

## License

[MIT](LICENSE): **free for everyone and for anything** — for yourself, for learning, for work, for selling devices
with firmware made in PopkaStudio. Keep the copyright notice and the license text with the code. It comes as is,
with no warranty. The watches you design are yours. Earlier versions (up to 2.1) were published under PolyForm
Noncommercial 1.0.0; they are under MIT now too.

Third-party parts keep their own licenses (see Credits). Two things the code's license doesn't cover:

- **Weather.** [Open-Meteo](https://open-meteo.com)'s free API is for noncommercial use only. A product you sell needs
  its own Open-Meteo plan, or another weather source.
- **Radio.** No rights to the stations' streams, names or logos, or to the [Radio Browser](https://www.radio-browser.info)
  directory's data, and no promise that any station may be played on a product you sell. A company that ships the
  radio chooses its own default stations, gets whatever permissions the broadcasters and the collecting societies of
  its markets require, and names its own product in the radio's User-Agent (`firmware/PopkaWatch/radio_net.h`).

## Credits

![About](docs/screenshots/about.png)

Made by **[PopaSpinka](https://github.com/PopaSpinka)** together with **Claude Opus 5.5** (Anthropic) — every screen,
every spring, every pixel. Thank you, Claude.

The WT32-SC01 Plus board — its Halo port, its passport and the screens laid out for its small display — is by
**[dimonmontana](https://github.com/dimonmontana)**, the first community board. The gallery that comes in from the
side started from his pull request too. Thank you!

The GUITION ESP32-4848S040 board — its Halo port and its passport — is by **[megane999](https://github.com/megane999)**,
who tried it on the board. Thank you!

The Waveshare ESP32-S3-Touch-AMOLED-1.8 (V2) board — its Halo port, its passport and the watch screens fitted to its
smaller display — is by **[khromov](https://github.com/khromov)**, who tried it on the board. Thank you! The round
ESP32-S3-Touch-AMOLED-1.43C — its place in the round watch's Halo port and its passport — is theirs as well, and so is
the ESP32-S3-Touch-LCD-1.83: its place in the watches' Halo port with a screen driver of its own, its passport and
the watch screens fitted to its small display.

Load over Wi-Fi on the round 1.75C was switched on and tried on the board by
**[caseyjkey](https://github.com/caseyjkey)**. Thank you!

The Music player's tracks from the microSD card on the AMOLED-1.75 are by **[YKatrechko](https://github.com/YKatrechko)**,
whose pull request also tried the screen, touch, sound, Recorder and Bluetooth on a 1.75 without the “C”. The
**Pomodoro** app is theirs too — its timer, its round screen and its settings. Thank you!

PopkaStudio on Windows — the installer, the launcher, COM ports and the update — is by
**[wufwufmakc](https://github.com/wufwufmakc)**. Thank you!

The GPS map's streets, buildings and parks (the centre of Manhattan, `firmware/PopkaWatch/gpsmap_data.h`) are map data
© [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, under the Open Database License (ODbL).

The code is written from scratch. The motion follows published open-source numbers, no firmware or app was
decompiled, and no code was taken from GPL projects:

| Source | License | What was used |
| --- | --- | --- |
| [androidx](https://github.com/androidx/androidx) — Compose for Wear OS | Apache 2.0 | spring stiffness and damping, durations and easing curves, how cards shrink at the edge, swipe back |
| [Horologist](https://github.com/google/horologist) | Apache 2.0 | the player: sizes, the progress ring, icon timing |
| [wear-os-samples](https://github.com/android/wear-os-samples) | Apache 2.0 | how a screen is put together from components |
| [PebbleOS](https://github.com/coredevices/PebbleOS) | Apache 2.0 | screen transitions on a microcontroller |
| [Material Components for Android](https://github.com/material-components/material-components-android) | Apache 2.0 | the 7″ board's transitions: the shared axis — its time, distance and easing |
| [Thinking Orbs](https://github.com/yogesharc/thinking-orbs) by [Yogesh](https://github.com/yogesharc) | MIT | the idea and look of the Agent's dot orb: a ball of dots tilted 20°, the far ones dimmer and smaller, a blink and a lighthouse beam among its moods (the code is our own) |

Third-party parts:

| What | Author | License |
| --- | --- | --- |
| Google Sans Flex font (downloaded by the installer; glyphs rendered into the firmware) | Google | [SIL OFL 1.1](https://openfontlicense.org) |
| Instrument Serif and JetBrains Mono fonts (the Serif and Terminal clocks; downloaded when first used, glyphs rendered into the firmware) | Instrument; JetBrains | [SIL OFL 1.1](https://openfontlicense.org) |
| Nunito font (Cyrillic letters in Radio; downloaded when first used, glyphs rendered into the firmware) | Vernon Adams, Jacques Le Bailly | [SIL OFL 1.1](https://openfontlicense.org) |
| Radio station catalog | [Radio Browser](https://www.radio-browser.info) community | free API, for free and non-free software |
| Helix MP3 decoder (Radio, and Music from a microSD card; part of the ESP32 Arduino core, not in this repository) | RealNetworks; [esp-libhelix-mp3](https://github.com/chmorgan/esp-libhelix-mp3) | RPSL 1.0 / RCSL |
| Font Awesome Free icons (downloaded by the installer; rendered into the firmware) | Fonticons, Inc. | [CC BY 4.0](https://fontawesome.com/license/free) |
| Weather data | [Open-Meteo.com](https://open-meteo.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| US ZIP code lookup | [Zippopotam.us](https://zippopotam.us) | free API |
| ES8311 codec register sequence (`lib/Halo/src/halo_audio.cpp`) | based on Espressif's es8311 driver | Apache 2.0 |
| Board pins and display start-up sequence | based on Waveshare's examples ([AMOLED-1.75C](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C), [AMOLED-1.75](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75), [AMOLED-1.43C](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.43C), [LCD-1.83](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.83), [LCD-4B](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-4B) and its [board support package](https://github.com/waveshareteam/Waveshare-ESP32-components)) | Apache 2.0 |
| GUITION ESP32-4848S040 pins and display start-up table (`lib/Halo/src/ports/s3_guition4848`) | based on [Arduino_GFX](https://github.com/moononournation/Arduino_GFX)'s ST7701 type-9 table and its ESP32-4848S040 example | BSD |
| [ArduinoJson](https://arduinojson.org) (`lib/ArduinoJson`) | Benoît Blanchon | MIT |
| [Emscripten](https://emscripten.org) runtime (`studio/web/build`) | Emscripten authors | MIT |
| [Electron](https://www.electronjs.org) (the optional Mac app) | OpenJS Foundation | MIT |
| Music — 20-second excerpts of [Musopen](https://musopen.org) recordings | see [firmware/music](firmware/music/README.md) | public domain, CC0 |
| The board photo | PopaSpinka | part of this repository |

PopkaStudio is an independent project, not affiliated with or endorsed by Google, Espressif, Waveshare or Wireless-Tag.
Wear OS and Android are trademarks of Google LLC; ESP32 is a trademark of Espressif Systems; Waveshare is a trademark of
Waveshare Electronics; Wireless-Tag is a trademark of its owner.
