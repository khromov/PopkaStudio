// state.js — the project being edited, the selection, undo and redo, saving.
//
// The project (the same JSON studio.py turns into the board's layers.h): screens — the first is the watch face (the
// home), the others open over it. A screen: {id, name, x, y (its place on the map), layers (bottom to top)}. A layer:
//   {id, type, name, hidden, dx, dy, tap, ...} — one of HaloWatch's parts (KINDS): the watch face's date, clock and
//   weather pill, the Weather screen's clock along the top edge, city, icon, temperature, high/low, hourly pill, dots.
//   Text — size (px), weight (wght), width (wdth), spacing (px), color (the high/low: color2 — the low; the clock
//   along the edge: radius); the pills — scale (1 — as on HaloWatch), spacing, color (the pill), color2 (the text); the
//   icon — scale; the dots — color (the current one), color2 (the others). dx, dy — moved from HaloWatch's place.
//   tap (a layer of the watch face) — {to: screen id, fx: "fade" | "zoom" | "slide"} or null: a tap opens that screen.
//   The gallery's parts (HaloWatch's title, cards, More button, scroll indicator) — HaloWatch's fonts and places (they
//   don't move: the list places them), text, subtitle (a card's line under its title), icon (a key of ICONS), color,
//   color2; a card's or the button's tap — {to, fx: "a16"}: the Android 16 transition (none — a screen with its title).
// main — the screen a swipe up on the face opens (HaloWatch's gallery), or null.
// functions — the watch's Functions (firmware/PopkaWatch/power.h): {aod: {on, idle (s), bright (the panel in Always On,
// of 255), tap, raise, btn (what wakes it), home (out of it on the watch face)}, boot: {on, act}, pwr: {on, act}}; act —
// 'off' (the screen off) or 'lock' (Always On, locked).
// Anything that changes the project goes through change(): it keeps the undo history and saves (to studio.py).
import { BOARD, TW, TH, ROUND, allowed, POPKAWATCH, CORNER } from './screen.js';
import { T } from './i18n.js';
import { pieceOf, fits as pieceFits, loadPieces, watchPieces, fitOf } from './pieces.js';

// HaloWatch's look of each kind (studio.py: DEFAULTS — the same numbers); group — where the Elements rail has it
export const KINDS = {
  date: { group: 'face', name: 'Date line', sub: 'Weekday, day, month', size: 41, weight: 700, width: 100, spacing: 0, color: '#C2C3CB' },
  clock: { group: 'face', name: 'Big clock', sub: 'Hours and minutes, 12 h', size: 148, weight: 580, width: 106, spacing: -1, color: '#F8F7F9' },
  weather: { group: 'face', name: 'Weather pill', sub: 'Pill: icon and temperature', scale: 1, spacing: 0, color: '#2D2F2F', color2: '#F8F7F9', pill: true },
  // Not on HaloWatch (PopkaStudio's): today's steps — the motion chip counts them; in the firmware only with this layer
  // Not on HaloWatch (projects/Orbit's): a starry background — twinkling stars, a meteor now and then; the bottom layer
  stars: { group: 'face', fixed: true, round: true, name: 'Stars', sub: 'A starry background: twinkling, meteors (Orbit\'s)', scale: 1, count: 90, twinkle: 1, meteors: 6, color: '#C8DCFF' },
  // Not on HaloWatch: pixel art drawn cell by cell (pixelart.h) — Popka, the parrot, and the notes it sings
  parrot: { group: 'face', name: 'Popka', sub: 'Pixel art: the parrot flaps its wings and sings', scale: 1, angle: 0, sparkles: 'around' },
  steps: { group: 'face', name: 'Steps pill', sub: 'Pill: a ring to the goal round a shoe, and today\'s steps', scale: 1, spacing: 0, color: '#2D2F2F', color2: '#F8F7F9', color3: '#FF8A80', goal: 10000, pill: true },
  arc: { group: 'weather', name: 'Top clock', sub: 'The time along the top edge', size: 24, weight: 620, width: 104, spacing: 1, radius: 219, color: '#C6C6C6' },
  city: { group: 'weather', name: 'City', sub: 'The page\'s city', size: 34, weight: 620, width: 104, spacing: 0, color: '#F9F9F9' },
  wxicon: { group: 'weather', name: 'Weather icon', sub: 'Left of the temperature', scale: 1 },
  wxtemp: { group: 'weather', name: 'Temperature', sub: 'Now, in big digits', size: 91, weight: 660, width: 100, spacing: 0, color: '#F9F9F9' },
  wxhilo: { group: 'weather', name: 'High / low', sub: 'Right of the temperature', size: 37, weight: 660, width: 100, spacing: 0, color: '#F9F9F9', color2: '#A2A2A2' },
  hourly: { group: 'weather', name: 'Hourly', sub: 'Pill: the next three hours', scale: 1, spacing: 0, color: '#2E3132', color2: '#F9F9F9' },
  // HaloWatch's Settings sections: each fills its screen, behind a gallery card (SECTIONS; App → Display / Battery)
  display: { group: 'section', fixed: true, round: true, name: 'Display', sub: 'HaloWatch\'s Display: the brightness slider' },
  battery: { group: 'section', fixed: true, round: true, name: 'Battery', sub: 'The level along the edge and how long it lasts' },
  music: { group: 'section', fixed: true, round: true, name: 'Music', sub: 'HaloWatch\'s Music: the player, real music from the flash' },
  recorder: { group: 'section', fixed: true, round: true, name: 'Recorder', sub: 'Record with the microphones, play it back, forget it' },
  // Pomodoro (pomodoro.h), every board's: the watch's starting settings — its own Settings change them on the watch
  // by: who sent it (a community app): the shelf's tile and the panel name them with a link (web/mockups/pomodoro-rect.html K1)
  pomodoro: { group: 'section', fixed: true, round: true, name: 'Pomodoro', sub: 'Focus intervals and breaks: a ring, Skip, Reset and its own settings',
    pm_focus: 25, pm_short: 5, pm_long: 15, pm_after: 4, pm_sound: true, pm_auto: false,
    by: { name: 'YKatrechko', url: 'https://github.com/YKatrechko' } },
  // Timer (timer.h; web/mockups/watch206-timer10.html layout 2, watch206-timer-aod.html Always On 3, 12 Dec 2026): the 2.06's
  timer: { group: 'section', fixed: true, name: 'Timer', sub: 'Saved timers as tiles, drums for a new one, the motor at the end, a line along the glass in Always On' },
  // Phone (phone.h; web/mockups/watch206-connect.html take E, 2 Dec 2026): pairing with the phone app — the boards with
  // System → App; its card comes to the gallery when App is turned on (panels.js)
  phone: { group: 'section', fixed: true, round: true, name: 'Phone', sub: 'Pair the watch with the PopkaWatch app, see whether the phone is linked, Unpair' },
  // Watch (wlink.h; web/mockups/square-watch-pair.html take 1, 9 Dec 2026): the room receiver finds the watch and keeps
  // it — the square 4B with System → Receiver; its card comes to the gallery when Receiver is turned on (panels.js)
  wlink: { group: 'section', fixed: true, name: 'Watch', sub: 'Find your PopkaWatch and connect: who is home and the vacuum come from it' },
  // Always On's settings on the watch (aodset.h; web/mockups/watch206-alwayson.html variant 4, 6 Dec 2026): the 2.06's;
  // its card comes to Gallery › Settings › Display when System → Always On is turned on (panels.js)
  // Theme's switch and schedule on the watch (themeset.h): its card comes to Gallery › Settings › Display with System → Theme
  themeset: { group: 'section', fixed: true, name: 'Theme', sub: 'Theme on the watch: one colour on or off, its schedule' },
  // Settings › Update (updset.h; web/mockups/watch206-update.html variant 4, 12 Dec 2026): the slider into Update mode —
  // a PopkaWatch on a board with the updater (passport "updater"); its card goes to Gallery › Settings
  updset: { group: 'section', fixed: true, name: 'Update', sub: 'Slide to update: the watch goes into Update mode, the studio loads it over Wi-Fi' },
  aodset: { group: 'section', fixed: true, name: 'Always On', sub: 'Always On\'s settings on the watch: After, Brightness, Dark if still, Wake up and the switches' },
  // Agent (talk.h; web/mockups/watch206-agentchat-below.html, question way 4, 6 Dec 2026): the 2.06's home — hold a
  // finger on the face, the question appears, the answer comes letter by letter (a demo: a random question and answer)
  // Since 7 Dec 2026 on a screen of its own (Agent: pages Question and Answer, still — talkPaged); the watch draws it over
  // the home all the same. Its sizes and margins, px; -1 — talk.h's own (talkDefault)
  talk: { group: 'talk', fixed: true, name: 'Agent', sub: 'Hold a finger on the watch face: ask the agent, the answer comes (a demo)',
    tk_qsize: 31, tk_asize: 26, tk_tsize: -1, tk_qside: -1, tk_left: -1, tk_right: -1, tk_top: -1, tk_bottom: -1, tk_edge: -1, tk_gap: -1 },
  // Vacuum (vacuum.h; web/mockups/watch206-vacuum2.html 6A and 9A, 30 Nov 2026): the 2.06's — wide, and upright since 2 Dec
  // (watch206-vacuum-tall.html layout 4; Pages only); the round boards' since 2 Dec (round-vacuum.html layout 3)
  vacuum: { group: 'section', fixed: true, name: 'Vacuum', sub: 'A robot vacuum: its status and a slider Mop · Dock · Vacuum', look: 'pages',
    color: '#FFB547', color2: '#7CC4FF', color3: '#6DD58C', order: 'mode,status,rooms' },  // (the modes' colors: Vacuum, Mop,
  // Dock; the pages' order, left to right — VACUUM_ORDERS)
  // A part of Vacuum's Pages (1 Dec 2026, the user's word: every element of the three pages his to move, size and color):
  // a layer of its own — dragged, sized by its corners (a text's font: its size × the scale), its colors; made with the
  // look, not on the shelf (VACUUM_PARTS below; vacuum.h VP_*)
  vpart: { group: 'section', name: 'Vacuum part', sub: 'A part of Vacuum’s screen', part: 'title', scale: 1,
    color: '#FFF8EE', color2: '#6B6E74', color3: '#D9C7A6' },
  // A part of the Agent's screens (21 Dec 2026, the user's word: every element of the Agent's screens his to move, size
  // and color): a layer of its own, made with the Agent (TALK_KPARTS below; talk.h TKP_*)
  kpart: { group: 'section', name: 'Agent part', sub: 'A part of the Agent’s screens', part: 'light', scale: 1,
    color: '#FFF8EE', color2: '#6ED7FF' },
  // A part of Timer's screens (12 Dec 2026, the user's word: every element of every Timer screen his to move, size,
  // stretch, round and color): a layer of its own, made with Timer (TIMER_PARTS below; timer.h TP_*)
  tpart: { group: 'section', name: 'Timer part', sub: 'A part of Timer’s screens', part: 'tiles', scale: 1, sw: 1, sh: 1, ri: -1, ro: -1,
    color: '#FFF8EE', color2: '#9A9A9F', color3: '#000000' },
  video: { group: 'section', fixed: true, round: true, name: 'Video', sub: 'Tiles of the clips on the microSD card and a player' },
  radio: { group: 'section', fixed: true, round: true, name: 'Radio', sub: 'Internet radio: a tuner of your stations and the Radio Browser catalog' },
  // The Radio's main screen, a layer a part (radio.h FL_RTIME …; web/mockups/radio7.html variant 8, 13 Nov 2026): over
  // the Radio's own layer (the stations, the swipes, the volume screen); only there, and nothing else goes on that
  // screen (RADIO_PARTS, allowedOn). A button opens the stations or the volume (what); the equalizer — sides
  rtime: { group: 'radio', name: 'Time', sub: 'The time at the top', size: 24, weight: 660, width: 100, spacing: 0, color: '#FFF8EE' },
  rname: { group: 'radio', name: 'Station', sub: 'The station\'s name, big — two lines; a long one smaller, in three', size: 55, weight: 620, width: 104, spacing: 0, span: 290, span2: 286, color: '#FFF8EE' },
  rsong: { group: 'radio', name: 'Song', sub: 'What plays now — a marquee', size: 22, weight: 620, width: 104, spacing: 0, span: 328, color: '#9E9E9E' },
  rbtn: { group: 'radio', name: 'Button', sub: 'A word with an icon over it: opens the stations or the volume', what: 'stations', text: 'STATIONS', icon: 'menu', size: 16, weight: 620, width: 104, spacing: 2, scale: 1.04, color: '#FFB98A' },
  rline: { group: 'radio', name: 'Line', sub: 'A thin line, as between the buttons', span: 37, color: '#3A3A40' },
  rrays: { group: 'radio', fixed: true, name: 'Equalizer', sub: 'Rays from the edges, to the sound', sides: 'both', scale: 1.21, color: '#FFB98A', color2: '#FF8A3D', color3: '#FFF1E4' },
  rplay: { group: 'radio', fixed: true, name: 'Play / Stop', sub: 'The button at the bottom edge', color: '#FF8A3D', color2: '#2A1200' },
  // The Radio's other screens, each its own (made with the Radio, linked from its buttons: RADIO_SCREENS)
  rbrowse: { group: 'section', fixed: true, round: true, name: 'Stations', sub: 'The catalog\'s folders: Favorites, Top, genres, countries' },
  rfolder: { group: 'section', fixed: true, round: true, name: 'Folder', sub: 'A folder\'s stations: a tap plays one, a heart keeps it' },
  rvolume: { group: 'section', fixed: true, round: true, name: 'Volume', sub: 'The volume: + and −, the level along the edge' },
  snkdots: { group: 'section', fixed: true, round: true, game: true, name: 'Dot Snake', sub: 'A self-playing snake on a matrix of dots' },
  snkspace: { group: 'section', fixed: true, round: true, game: true, name: 'Comet', sub: 'A self-playing comet snake in space: a black hole, asteroids' },
  snkiso: { group: 'section', fixed: true, round: true, game: true, name: 'Voxel Snake', sub: 'A self-playing snake of cubes on an isometric board' },
  // The Steps screen's parts (PopkaStudio's own, stepscreen.h): each on both pages — today and this week; one goal and
  // one accent in all of them and in the Steps pill (stepsSet)
  stnum: { group: 'steps', name: 'Number', sub: 'Today\'s steps; on the week page — the average a day', size: 64, weight: 660, width: 100, spacing: 0, color: '#FFF8EE', goal: 10000 },
  stcap: { group: 'steps', name: 'Caption', sub: '"of 10,000 today" and "a day this week"', size: 20, weight: 620, width: 104, spacing: 0, color: '#9E9E9E', goal: 10000 },
  stchart: { group: 'steps', name: 'Chart', sub: 'Today by the hour, the week by the day, the goal dashed', scale: 1, color: '#FF8A80', color2: '#4A4C52', color3: '#7A7A7A', goal: 10000 },
  // The face's widgets from the twenty mockups (widgets.h): in the Face folder as ready pieces (FACE_PRESETS)
  curve: { group: 'widget', name: 'Curved text', sub: 'A line along the edge: the date, the weather or the steps', what: 'shortdate', angle: 0, radius: 196, size: 19, weight: 650, width: 100, spacing: 3, color: '#9E9E9E' },
  stepring: { group: 'widget', name: 'Steps ring', sub: 'Today\'s steps to the goal along the edge', scale: 1, radius: 224, color: '#FF8A80', color2: '#2A2B2E', goal: 10000 },
  // As Steps ring, the battery's charge (the power chip's percent; widgets.h FL_BATRING)
  batring: { group: 'widget', name: 'Battery ring', sub: 'The battery\'s charge along the edge', scale: 1, radius: 224, color: '#6DD58C', color2: '#2A2B2E' },
  weekarc: { group: 'widget', name: 'Week', sub: 'The days along the edge, today in a circle', angle: 0, radius: 190, size: 18, weight: 650, width: 100, spacing: 0, color: '#9E9E9E', color2: '#5E5F64', color3: '#FF8A80' },
  infoline: { group: 'widget', name: 'Info line', sub: 'The weather and the steps in a line', format: 'words', size: 18, weight: 620, width: 100, spacing: 0, color: '#9E9E9E', color3: '#FF8A80' },
  forecast: { group: 'widget', name: 'Forecast', sub: 'The next five hours along the edge', angle: 0, scale: 0.5, radius: 168, size: 15, weight: 700, width: 100, spacing: 0, color: '#FFF8EE', color2: '#5E5F64' },
  dateframe: { group: 'widget', name: 'Date frame', sub: 'The weekday and the date with lines round the clock', gap: 160, size: 15, weight: 650, width: 100, spacing: 4, color: '#9E9E9E', color2: '#3A3B40' },
  dotclock: { group: 'widget', name: 'Dot clock', sub: 'The time in dots, as a station\'s board', scale: 1, color: '#FFF8EE', color2: '#1E1F23', color3: '#FF8A80' },
  // The weather widgets (wxwidgets.h; web/mockups/weather-widgets.html, the variants the user kept on 14 Nov 2026): the
  // round board's; size2 — their small words; scale — the icons' or the picture's size
  wxdigits: { group: 'widget', look: 'side', name: 'Weather digits', sub: 'The temperature huge, the sky moving inside its digits', size: 214, weight: 760, width: 100, spacing: -6, size2: 16, color: '#FFF8EE', color2: '#9E9E9E', lines: true },
  wxcurve: { group: 'widget', look: 'band', name: 'Temperature curve', sub: 'The next 12 hours as a line colored by the degrees', scale: 0.48, size: 18, weight: 660, width: 100, spacing: 0, size2: 13, color: '#FFF8EE', color2: '#9E9E9E' },
  wxbaro: { group: 'widget', look: 'side', name: 'Barometer', sub: 'An old barometer: the pressure now and in 3 hours', size: 13, weight: 620, width: 104, spacing: 0, size2: 19, color: '#FF8A80', color2: '#5E5F64', color3: '#C8A464' },
  wxwear: { group: 'widget', look: 'side', name: 'What to wear', sub: 'A jacket, sunglasses, an umbrella or a warm hat — by the weather', scale: 1, size: 24, weight: 620, width: 104, spacing: 1, size2: 17, color: '#9E9E9E' },
  wxbuddy: { group: 'widget', look: 'side', name: 'Weather buddy', sub: 'A little character dressed for the weather', scale: 1, size: 30, weight: 660, width: 100, spacing: 0, size2: 20, color: '#2D2F2F', color2: '#FFF8EE' },
  wxpixel: { group: 'widget', look: 'whole', name: 'Pixel weather', sub: 'The sky as in an old game, cell by cell', scale: 1, size: 14, weight: 620, width: 104, spacing: 3, color: '#9E9E9E', color3: '#FFF8EE', clock: true },
  wxweek: { group: 'widget', look: 'band', name: 'Week ahead', sub: 'The next five days: the sky, the low and the high', scale: 0.55, size: 16, weight: 660, width: 100, spacing: 0, size2: 14, color: '#FFF8EE', color2: '#9E9E9E', color3: '#FF8A80' },
  stfoot: { group: 'steps', name: 'Footer', sub: 'What is left to the goal, the days at the goal', size: 20, weight: 620, width: 104, spacing: 0, color: '#FF8A80', goal: 10000 },
  feels: { group: 'weather', name: 'Feels like', sub: 'What it feels like, under the hourly pill', size: 20, weight: 620, width: 104, spacing: 0, color: '#A2A2A2' },
  dots: { group: 'weather', name: 'Page dots', sub: 'A dot a city, the worm', color: '#FFFFFF', color2: '#FFFFFF' },
  // The gallery (HaloWatch.ino): fixed — the list places them, in HaloWatch's fonts; a new card — a plain one
  title: { group: 'gallery', fixed: true, name: 'Title', sub: 'The list\'s heading', text: 'Gallery', color: '#FFF8EE' },
  card: { group: 'gallery', fixed: true, name: 'Card', sub: 'Icon, title, a line under it; opens a screen', text: 'Card', subtitle: 'Description', icon: 'star', color: '#A8C7FA', color2: '#2E3034' },
  edge: { group: 'gallery', fixed: true, name: 'More button', sub: 'At the bottom edge, grows at the list\'s end', text: 'More', color: '#2E3034' },
  scroll: { group: 'gallery', fixed: true, name: 'Scroll indicator', sub: 'On the right while the list moves', color: '#C6C6C6', color2: '#333333' },
  // About (device.h; PopkaStudio's own — web/mockups/hardware.html, variant 2): a gallery card with a live value and a
  // small picture (what it shows — DEVS), a card's own screen; Power — variant 10's battery page
  devcard: { group: 'gallery', fixed: true, name: 'Live card', sub: 'A card with a live value and a small chart: the processor, the memory, the battery, …', what: 'cpu', text: 'Processor', icon: 'chip', color: '#A8C7FA', color2: '#1B1B1F' },
  device: { group: 'section', fixed: true, round: true, name: 'Device screen', sub: 'A live card\'s own screen: a big number, a chart, two arcs at the edge', what: 'cpu', color: '#A8C7FA' },
  charge: { group: 'section', fixed: true, round: true, name: 'Power', sub: 'The charge along the edge, the voltages of USB and the system, the power chip' },
  // The quick settings panel of the home (App → Shade): a rectangle's (shade_rect.h, web/mockups/rect-quick.html), the
  // round board's (shade_round.h: Wear OS 6, web/mockups/round-quick3.html variant 23) — pulled down on the home:
  // brightness, switches; its look (SHADE_LOOKS) and accent (round: Wear's Lavender theme, as in Google's own video)
  shade: { group: 'shade', fixed: true, name: 'Quick settings', sub: 'Pull down on the home: brightness, volume, switches', look: ROUND ? 'wear' : 'full',
    color: ROUND ? '#CE97FD' : '#A8C7FA' },
  // PopkaStudio's clocks of sixteen looks (sclock.h; web/mockups/clocks.html): the look (CLOCK_LOOKS), its size and colors
  sclock: { group: 'clock', name: 'Clock', sub: 'A clock in one of sixteen looks', look: 'hairline', scale: 1, color: '#FFF8EE', color2: '#FF8A80', color3: '#5E5F64' },
  // The voice agent's moods (agent.h; the pages "Лица голосового агента", "Эмоции агента", 25 Nov 2026): a dot face or a
  // dot orb, round on every board (a rectangle: a circle in the middle); a mood of its look (AGENT_MOODS) or all in turn;
  // on the board a tap shows the next mood, the command "agent <mood>" sets it
  agent: { group: 'agent', name: 'Agent', sub: 'A voice agent\'s moods: a dot face or a dot orb', look: 'face', mood: 'happy', scale: 1, color: '#FFA630' },
  // Dot morph (morph.h; the page "Живые точки 2.06", web/mockups/watch206-morph.html, 27 Nov 2026): one pool of dots
  // flowing between the orb, a clock, the date, the weather and a text; Send — the text out of the orb (over Live too)
  morph: { group: 'agent', name: 'Dot morph', sub: 'Dots that flow between the orb, a clock, the date, the weather and words',
    picture: 'orb', weather: 'rain', flight: 'wave', palette: 'solid', life: 60, speed: 100, density: 'normal', replay: 0, lang: 'ru',
    text: 'Привет, как дела?', scale: 1, color: '#FFF8EE', color2: '#8FB6FF' },
  // Dot flow (flow.h; Layers → Development; the stand "Точки под пальцем", web/mockups/watch206-flow.html, 27 Nov
  // 2026): the 2.06 wide's watch face and notifications out of one set of dots; the panel has the stand's buttons, Live
  // sends each of them; the swipes, taps and holds are the watch's own
  flow: { group: 'agent', name: 'Dot flow', sub: 'A watch face and notifications out of one set of dots that rebuilds itself',
    // (the defaults — the user's own Load, Project 3 rev 84: Big, fireflies, 112 %, word to word, 200 / 41 / 69 / 42)
    face: 'big', bg: 'flies', flight: 'swarm', pairing: 'elems', parts: false, refill: 0, scale: 1.12,
    speed: 200, ease_in: 41, ease_out: 69, dots: 42,
    // (its letters and dots — the stand "Пиксельные точки", 29 Nov 2026: vector — as before)
    pfont: 'vector', pdot: 'smooth', pfill: 84, pbig: 'grid',
    // (its weather screen — the stand "Погода из точек": which of ten, which sky; from the right edge on the watch)
    wview: 'big', wsky: 'rain',
    // (its panel — the stand "Шторка из точек": which of seven; the top edge opens the notifications or it)
    plook: 'ours', ptop: 'notes',
    // (its agent — the stand "Агент из точек" v3: its look, how its words come, its voice)
    avar: 'below', atext: 'fade', avoice: 'mic', aqsize: '100', aasize: '100' },
  // Dot flow's face of parts (28 Nov 2026, the user's word): the clock, the date, the weather, the battery… each a layer
  // of its own — dragged, sized by its corners; Dot flow builds it of its dots (flow.h FPT_*). Made with the face
  // (FLOW_FACE_PARTS), not on the shelf
  fpart: { group: 'agent', name: 'Dot flow part', sub: 'A part of Dot flow’s watch face', part: 'clock', scale: 1 },
  // Liquid and Focus (shift.h; Layers → Development; the stand "Перетекание", web/mockups/watch206-shift.html — the
  // variants 1 and 2 the user kept, 27 Nov 2026): Dot flow's screens, each element one piece that flows into the next;
  // a tile a look (FACE_PRESETS below)
  shift: { group: 'agent', name: 'Mercury', sub: 'A watch face and notifications whose elements flow into one another',
    look: 'liquid', tempo: 'normal', refill: 0, scale: 1, grain: 35 },  // (grain: Glow's — haze 0 … dust 100)
};
// Dot morph's choices (studio.py MORPH_* and morph.h — the same order)
export const MORPH_PICS = [['orb', 'Orb'], ['clock', 'Clock'], ['date', 'Date'], ['weather', 'Weather'], ['text', 'Text'], ['tour', 'Tour'], ['face', 'Face']];
export const MORPH_LANGS = [['ru', 'Русский'], ['en', 'English']];  // (Dot watch face's lines: words, not the studio's)
export const MORPH_WX = [['rain', 'Rain'], ['sun', 'Sun'], ['snow', 'Snow'], ['storm', 'Storm']];
export const MORPH_FLY = [['wave', 'Wave'], ['swarm', 'Swarm'], ['burst', 'Burst']];  // (the swirl went: the user kept the wave)
export const MORPH_PALS = [['solid', 'Solid'], ['mint', 'Mint'], ['lavender', 'Lavender'], ['sunset', 'Sunset'], ['ocean', 'Ocean'],
  ['rainbow', 'Rainbow'], ['meaning', 'Meaning'], ['gradient', 'Gradient']];
export const MORPH_DENS = [['sparse', 'Sparse'], ['normal', 'Normal'], ['dense', 'Dense']];
const mIndex = (list, v) => Math.max(0, list.findIndex(([k]) => k === v));
// Its numbers as layers.h has them (studio.py layer_numbers): the palette in p, life in the spacing, the speed in color3;
// p2 — the picture; p3 — the weather + 8 × the flight + 32 × the density + 128 × replays
export const morphNumbers = (l) => ({
  p: mIndex(MORPH_PALS, l.palette), sp: Math.round(l.life ?? 60), c3: Math.round(l.speed ?? 100), p2: mIndex(MORPH_PICS, l.picture),
  p3: mIndex(MORPH_WX, l.weather) + 8 * mIndex(MORPH_FLY, l.flight) + 32 * mIndex(MORPH_DENS, l.density) + 128 * ((l.replay ?? 0) % 64)
    + 8192 * mIndex(MORPH_LANGS, l.lang),
});
// Dot flow's choices (studio.py FLOW_* and flow.h — the same order)
export const FLOW_FACES = [['classic', 'Classic'], ['big', 'Big'], ['minimal', 'Minimal'], ['luma', 'Luma']];
export const FLOW_BGS = [['motes', 'Motes'], ['flies', 'Fireflies']];  // (the two kept, 28 Nov 2026)
export const FLOW_FLY = [['swarm', 'Swarm']];  // (the one kept: flow.h flies it always)
export const FLOW_PAIRS = [['elems', 'Word to word'], ['elemsShort', 'Word, short']];  // (the two kept, 28 Nov 2026)
// Its letters (flow.h fw_pixels, pixelfonts.h PX_FONTS — the same order after Vector): a pixel of the font — a dot; its
// dot (FD_*); a big pixel (≥ 8 px) — a grid of small dots or one big dot (the stand watch206-pixel.html, 29 Nov 2026)
export const FLOW_PFONTS = [['vector', 'Vector'], ['x5x8', 'X11 5×8'], ['x6x13', 'X11 6×13'], ['x7x13b', 'X11 7×13 Bold'],
  ['ps2p', 'Press Start 2P'], ['dotgothic', 'DotGothic16'], ['handjet', 'Handjet']];
export const FLOW_PDOTS = [['square', 'Square'], ['disc', 'Disc'], ['smooth', 'Smooth'], ['dense', 'Dense'], ['glow', 'Glow']];
export const FLOW_PBIG = [['grid', 'Grid'], ['one', 'One dot']];
// Its weather screen (flow.h WV_*, WS_* — the same order; the stand watch206-weather.html, 29 Nov 2026)
export const FLOW_WVIEWS = [['big', 'Big'], ['stack', 'Stack'], ['scene', 'Scene'], ['precip', 'Rain, 4 h'], ['curve', 'Temperature, 4 h'],
  ['hours', 'Hourly'], ['say', 'Phrase'], ['range', 'Day'], ['wind', 'Wind'], ['radar', 'Rain ribbon']];
export const FLOW_WSKIES = [['sun', 'Clear'], ['partly', 'Partly cloudy'], ['cloud', 'Cloudy'], ['rain', 'Rain'], ['storm', 'Storm'],
  ['snow', 'Snow'], ['wind', 'Windy'], ['fog', 'Fog'], ['hurricane', 'Hurricane'], ['hail', 'Hail']];
// Its panel (flow.h PL_* — the same order; the stand watch206-dotshade.html, 30 Nov 2026) and the edge that opens it
export const FLOW_PLOOKS = [['ours', 'Ours'], ['board', 'LED board'], ['terminal', 'Terminal'], ['vfd', 'VFD'], ['eq', 'Equalizer'],
  ['hybrid', 'Hybrid'], ['ind', 'Indicators']];
export const FLOW_PTOPS = [['notes', 'Notes'], ['panel', 'Panel']];
// Its agent (flow.h AV_*, AT_* — the same order; the stand watch206-agent.html v3, 30 Nov 2026)
export const FLOW_AVARS = [['below', 'Light from below'], ['above', 'Light from above'], ['side', 'Light from the left'], ['rim', 'Soft rim'],
  ['horizon', 'Horizon'], ['ribbon', 'Soft ribbon'], ['breath', 'Breathing face'], ['tide', 'Tide']];
export const FLOW_ATEXTS = [['fade', 'Fade'], ['rise', 'Rise'], ['cursor', 'Cursor'], ['condense', 'Condense']];
export const FLOW_AVOICES = [['mic', 'Microphones'], ['demo', 'Demo']];
// its words' sizes (flow.h FW_AGZ — the same order, 30 Nov 2026): the question's and the answer's each
export const FLOW_ASIZES = [['100', '1×'], ['125', '1.25×'], ['150', '1.5×'], ['175', '1.75×'], ['200', '2×'], ['250', '2.5×']];
// Its parts (studio.py FLOW_PARTS, flow.h FPT_* — the same order) and each face's own, in the order they are made
export const FLOW_PARTS = [['clock', 'Clock'], ['date', 'Date'], ['weather', 'Weather'], ['battery', 'Battery'], ['steps', 'Steps'],
  ['heart', 'Heart'], ['next', 'Next event'], ['run', 'On battery']];  // (run: how long since unplugged, 29 Nov 2026)
export const FLOW_FACE_PARTS = { classic: ['clock', 'date', 'weather', 'steps', 'heart', 'battery'], big: ['clock', 'date', 'weather', 'battery', 'run'],
  minimal: ['clock', 'next'], luma: [] };
export const FLOW_PARTS_V = 2;  // (a flow layer's parts: 1 — made, 2 — Big has On battery too)
export const fpartNumbers = (l) => ({ p2: mIndex(FLOW_PARTS, l.part) });
// A face's parts as new layers of screen s (where its face has them: dx, dy 0, size 1)
export function flowPartLayers(face, s) {
  const tmp = { id: '', layers: [...s.layers] };  // (each new one counted: its own id)
  return (FLOW_FACE_PARTS[face] || FLOW_FACE_PARTS.big).map((part) => {
    const l = newLayer('fpart', { part, name: FLOW_PARTS.find(([k]) => k === part)[1] }, tmp);
    return tmp.layers.push(l), l;
  });
}
// Dot flow l of screen s gets its face's parts (the ones it had go: another face — its own, at their places)
export function setFlowParts(s, l) {
  s.layers = s.layers.filter((q) => q.type !== 'fpart');
  s.layers.splice(s.layers.indexOf(l) + 1, 0, ...flowPartLayers(l.face, s));
  l.parts = FLOW_PARTS_V;
}
// Its numbers as layers.h has them (studio.py layer_numbers): p2 — the face + 16 × the background; p3 — the flight + 16 ×
// the pairing + 512 × the face of parts + 1024 × the notifications' count
export const flowNumbers = (l) => ({
  // (color: the letters + 8 × the dot + 64 × one big dot + 128 × the dot's size, %)
  c: mIndex(FLOW_PFONTS, l.pfont) + 8 * mIndex(FLOW_PDOTS, l.pdot ?? 'smooth') + 64 * (l.pbig === 'one' ? 1 : 0) + 128 * Math.round(l.pfill ?? 84),
  // (color2: the weather screen + 16 × the sky + 256 × the panel + 4096 × the top edge opens the panel)
  c2: mIndex(FLOW_WVIEWS, l.wview ?? 'big') + 16 * mIndex(FLOW_WSKIES, l.wsky ?? 'rain') + 256 * mIndex(FLOW_PLOOKS, l.plook ?? 'ours')
    + 4096 * mIndex(FLOW_PTOPS, l.ptop ?? 'notes') + 8192 * mIndex(FLOW_AVARS, l.avar ?? 'below') + 131072 * mIndex(FLOW_ATEXTS, l.atext ?? 'fade')
    + 524288 * mIndex(FLOW_AVOICES, l.avoice ?? 'mic')  // (+ 8192 × the agent's look + 131072 × its words + 524288 × the demo's voice)
    + 1048576 * mIndex(FLOW_ASIZES, l.aqsize ?? '100') + 8388608 * mIndex(FLOW_ASIZES, l.aasize ?? '100'),  // (+ its words' sizes)
  p: l.speed ?? 200, c3: (l.ease_in ?? 41) + 256 * (l.ease_out ?? 69) + 65536 * (l.dots ?? 42),  // (flow.h fw_motion)
  p2: mIndex(FLOW_FACES, l.face) + 16 * mIndex(FLOW_BGS, l.bg),
  p3: mIndex(FLOW_FLY, l.flight) + 16 * mIndex(FLOW_PAIRS, l.pairing) + 512 * (l.parts ? 1 : 0) + 1024 * ((l.refill ?? 0) % 16),
});
// Liquid and Focus: their choices (studio.py SHIFT_* and shift.h — the same order); the numbers as layers.h has them:
// p2 — the look + 4 × the tempo; p3 — "bring the notifications back" (a count)
export const SHIFT_LOOKS = [['liquid', 'Mercury'], ['focus', 'Focus'], ['glow', 'Glow'], ['land', 'Landing'], ['focus2', 'Focus 2.0']];  // (Mercury — "Ртуть":
// the Clock shelf has a Liquid; Glow and Landing — the stand "Focus + Dot flow": Focus's look, Dot flow's rebuild)
export const SHIFT_TEMPOS = [['calm', 'Calm'], ['normal', 'Normal'], ['fast', 'Fast']];
export const shiftNumbers = (l) => ({ p2: mIndex(SHIFT_LOOKS, l.look) + 8 * mIndex(SHIFT_TEMPOS, l.tempo),  // (5 looks: × 8)
  p3: (l.refill ?? 0) % 16 + 16 * (Math.round(l.grain ?? 35) + 1) });  // (+ 16 × (Glow's grain + 1): 0 — the board's default)
// Who is home (presence.h; Layers → Presence; web/mockups/square-presence.html 3, 4, 9 — the user's picks, 3 Dec 2026):
// two people (text, subtitle — their names; color, color2 — theirs), Bedroom / Kitchen / Living room / Away; its look —
// List, Rails or Table; the demo moves them by itself (no real source yet; on the board: the command "who")
KINDS.presence = { group: 'presence', name: 'Presence', sub: 'Who is home and in which room: two people, animated moves', look: 'list',
  text: 'Slava', subtitle: 'Nastya', color: '#7CC4FF', color2: '#FF9EC4', demo: true, scale: 1 };
// Watch face parts (wface.h; Layers → Watch faces; web/mockups/watch206-faces-wide10.html — the user's picks of 4 Dec
// 2026 from faces 1, 2, 3, 4 and 8): one kind, which part — "part" (studio.py WFACE_PARTS, wface.h WF_* — the same
// order). A part: its key, its name, the colors it has (ink, dim, accent), where its piece stands on the 2.06 held wide
KINDS.wface = { group: 'wface', name: 'Watch face part', sub: 'A piece of a watch face: weather, date, battery or a clock', part: 'wxrow',
  scale: 1, color: '#FFF8EE', color2: '#8D8A84', color3: '#FFB547' };
// (a part: key, name, its colors, dx, dy on the 2.06 held wide, its shelf — clock, date, weather, battery, decor,
// backgrounds — and the colors it starts with, if not the kind's)
const WF_INKS = (dim = '#262626') => ({ color: '#FFFFFF', color2: dim, color3: '#E3170A' });
export const WFACE_PARTS = [
  ['wxrow', 'Weather row', 'id', -70, 112, 'weather'], ['batpill', 'Battery pill', 'i', 110, 112, 'battery'],
  ['wxstack', 'Weather stack', 'id', 130, -70, 'weather'], ['datestack', 'Date stack', 'id', 130, 40, 'date'],
  ['pxclock', 'Pixel clock', 'i', 0, 0, 'clock'], ['pxdate', 'Pixel date', 'i', -118, -104, 'date'], ['pxbat', 'Pixel battery', 'ia', 98, -104, 'battery'],
  ['pxwx', 'Pixel weather', 'ia', 0, 106, 'weather'], ['dateline', 'Date line', 'id', 0, -128, 'date'],
  ['frame', 'Battery frame', 'da', 0, 0, 'battery', { color2: '#24231F' }], ['pct', 'Battery percent', 'a', 0, 112, 'battery'], ['wclock', 'Wide clock', 'i', 0, 0, 'clock'],
  // 1 cyberpunk
  ['cyclock', 'Cyber clock', 'id', 0, -2, 'clock', { color: '#19E6FF', color2: '#FF2D95' }],
  ['cydate', 'Cyber date', 'i', -97, -142, 'date', { color: '#19E6FF' }],
  ['cybat', 'Cyber battery', 'id', 129, -142, 'battery', { color: '#F7EF2A', color2: '#3A3810' }],
  ['cywx', 'Cyber weather', 'i', 101, 143, 'weather', { color: '#FF2D95' }],
  ['cydeco', 'Cyber status', 'id', -146, 143, 'decor', { color: '#19E6FF', color2: '#3D6F78' }],
  // 2 green terminal
  ['tmtabs', 'Terminal tabs', 'id', -83, -144, 'decor', { color: '#39FF7A', color2: '#1FAE52' }],
  ['tmclock', 'Terminal clock', 'i', 0, -47, 'clock', { color: '#39FF7A' }],
  ['tmdate', 'Terminal date', 'id', -77, 54, 'date', { color: '#39FF7A', color2: '#1FAE52' }],
  ['tmwx', 'Terminal weather', 'id', -77, 94, 'weather', { color: '#39FF7A', color2: '#1FAE52' }],
  ['tmpwr', 'Terminal battery', 'id', -77, 134, 'battery', { color: '#39FF7A', color2: '#1FAE52' }],
  // 3 dots and glyphs
  ['dtclock', 'Dot clock', 'i', 0, -16, 'clock', { color: '#FFFFFF' }], ['dtdate', 'Dot date', 'i', -111, -143, 'date', { color: '#FFFFFF' }],
  ['dtpct', 'Dot percent', 'i', 165, -143, 'battery', { color: '#FFFFFF' }],
  ['dtglyph', 'Glyph strips', 'ia', 0, 63, 'battery', { color: '#FFFFFF', color3: '#FF2A1F' }],
  ['dtwx', 'Dot weather', 'i', -129, 138, 'weather', { color: '#FFFFFF' }], ['dtword', 'Dot sky word', 'd', 158, 138, 'weather', { color2: '#8B8B8B' }],
  // 4 neon sign
  ['nnclock', 'Neon clock', 'i', 0, -6, 'clock', { color: '#FF4FA3' }], ['nndate', 'Neon date', 'i', 0, -98, 'date', { color: '#FFD84A' }],
  ['nnwx', 'Neon weather', 'i', -80, 93, 'weather', { color: '#35E0FF' }], ['nnbat', 'Neon battery', 'i', 67, 93, 'battery', { color: '#7CFF9B' }],
  // (24 Dec 2026: the pieces of the fourteen faces of dots, strips and glyphs the user picked from
  // web/mockups/watch206-faces-nothing.html — 2, 6, 8, 12, 15, 16, 19, 25, 28, 29, 38–41; wfglyph.h. The battery is
  // never a number in them)
  ['dottime', 'Time in dots', 'i', 0, 0, 'clock', WF_INKS()], ['talltime', 'Time in tall dots', 'i', 0, 0, 'clock', WF_INKS()],
  ['thintime', 'Thin time', 'i', 0, 0, 'clock', WF_INKS()], ['coil', 'Coil clock', 'ia', 0, 0, 'clock', WF_INKS()],
  ['arrows', 'Arrow field clock', 'i', 0, 0, 'clock', WF_INKS()], ['starclock', 'Constellation clock', 'i', 0, -47, 'clock', WF_INKS()],
  ['orbits', 'Planet clock', 'ia', 0, 0, 'clock', WF_INKS()], ['hands', 'Capsule hands', 'i', 0, 0, 'clock', WF_INKS()],
  ['tiletime', 'Time tile', 'id', -94, -98, 'clock', WF_INKS('#191919')],
  ['dotline', 'Date in dots', 'i', 0, -105, 'date', WF_INKS()], ['textdate', 'Date in words', 'i', 0, -105, 'date', WF_INKS('#8F8F8F')],
  ['rimweek', 'Week along the edge', 'da', 0, 0, 'date', WF_INKS('#2B2B2B')], ['discdate', 'Date disc', 'ia', -144, 98, 'date', WF_INKS()],
  ['month', 'Month in dots', 'ida', -111, 9, 'date', WF_INKS('#8F8F8F')],
  ['dotsky', 'Weather in dots', 'i', 0, 73, 'weather', WF_INKS()], ['linesky', 'Weather in strips', 'i', 0, 104, 'weather', WF_INKS('#8F8F8F')],
  ['tilesky', 'Sky tile', 'id', 148, -98, 'weather', WF_INKS('#191919')], ['discdeg', 'Degrees disc', 'i', 52, 98, 'weather', WF_INKS()],
  ['slashbat', 'Slanted battery strip', 'ida', 2, -3, 'battery', WF_INKS()], ['sqbat', 'Battery in squares', 'ia', 192, -8, 'battery', WF_INKS()],
  ['rimbat', 'Battery along the edge', 'id', 0, 0, 'battery', WF_INKS('#2B2B2B')], ['ringbat', 'Battery circle', 'id', 0, 0, 'battery', WF_INKS('#2B2B2B')],
  ['planetbat', 'Battery on the horizon', 'id', 0, 0, 'battery', WF_INKS('#2E2E2E')], ['starbat', 'Battery in stars', 'ia', 0, 99, 'battery', WF_INKS()],
  ['orbbat', 'Battery orbit', 'id', 0, 0, 'battery', WF_INKS()], ['rimdots', 'Battery in dots along the edge', 'i', 0, 0, 'battery', WF_INKS()],
  ['tilebat', 'Battery tile', 'id', 196, 98, 'battery', WF_INKS('#191919')],
  ['rimhours', 'Hours of the day along the edge', 'i', 0, 0, 'decor', WF_INKS()], ['hill', 'Day as a hill', 'ia', 0, 67, 'decor', WF_INKS()],
  ['dayrim', 'Day round the glass', 'ia', 0, 0, 'decor', WF_INKS()], ['seconds', 'Seconds dot', 'a', 0, 0, 'decor', WF_INKS()],
  ['ribbon', 'Hour scale', 'ia', 0, 61, 'decor', WF_INKS()], ['orbsun', 'Sun at the edge', 'i', 0, 0, 'decor', WF_INKS()],
  ['planet', 'Planet and sunrise', 'i', 0, 0, 'backgrounds', WF_INKS()], ['nightsky', 'Star sky', 'i', 0, 0, 'backgrounds', WF_INKS()]];
// What some of them let one choose — wfglyph.h reads it all from p3 and p (studio.py wface_numbers — the same): what of the
// piece is shown (wshow; the first — by itself), which end of its line stands still (walign), its dots (wdots), a black
// plate behind it (wplate), how long it is (wlen), the degrees against the picture (wdeg, %)
const WF_TIME = [['all', 'Time'], ['h', 'Hours'], ['m', 'Minutes']];
const WF_DATE = [['all', 'FRI 28 AUG'], ['daynum', 'FRI 28'], ['nummon', '28 AUG'], ['day', 'FRI'], ['num', '28'], ['mon', 'AUG']];
export const WFACE_SHOWS = { dottime: WF_TIME, talltime: WF_TIME, thintime: WF_TIME, arrows: [['room', 'Room for lines'], ['full', 'Whole glass']],
  planet: [['room', 'Room for a line'], ['full', 'Whole glass']],
  dotline: WF_DATE, textdate: [['long', 'Friday 28 August'], ...WF_DATE, ['stack', 'FRI over 28']],
  dotsky: [['all', 'Sky and degrees'], ['pic', 'Sky'], ['deg', 'Degrees']],
  linesky: [['all', 'Sky and degrees'], ['word', 'With its word'], ['pic', 'Sky'], ['deg', 'Degrees'], ['stack', 'Sky over degrees']] };
export const WFACE_CAN = { align: ['dottime', 'talltime', 'thintime', 'dotline', 'textdate', 'dotsky', 'linesky'],
  dots: ['dottime', 'talltime', 'dotline', 'dotsky', 'tiletime', 'tilesky', 'discdate', 'discdeg'],
  plate: ['dotline', 'textdate', 'dotsky', 'linesky'], len: ['dtglyph'], deg: ['dotsky'] };
export const wfaceCan = (l, what) => WFACE_CAN[what].includes(l.part) && (what !== 'deg' || !l.wshow);  // (the degrees against the picture — with both)
// The pieces of dots, strips and glyphs without a word in them: no Language of their own in the panel
const WF_WORDS = ['dotline', 'textdate', 'discdate', 'month'];
export const wfaceMute = (l) => l.part === 'dtglyph' || (WFACE_PARTS.findIndex(([k]) => k === l.part) >= WFACE_PARTS.findIndex(([k]) => k === 'dottime')
  && !WF_WORDS.includes(l.part) && !(l.part === 'linesky' && l.wshow === 'word'));
export const WFACE_ALIGN = [['left', 'Left'], ['middle', 'Middle'], ['right', 'Right']];
const WF_ENDS = ['middle', 'left', 'right'];  // (wfglyph.h GF_MID, GF_LEFT, GF_RIGHT)
// What the second colour is in some of them (in the others — Dim)
export const WFACE_DIMS = { frame: 'Track', slashbat: 'Track', rimbat: 'Track', ringbat: 'Track', planetbat: 'Track', orbbat: 'Track', rimweek: 'Track',
  tiletime: 'Tile', tilesky: 'Tile', tilebat: 'Tile' };
export function wfaceNumbers(l) {
  const show = Math.max(0, (WFACE_SHOWS[l.part] || []).findIndex(([k]) => k === l.wshow));
  return { p3: show + 16 * (wfaceCan(l, 'align') ? Math.max(0, WF_ENDS.indexOf(l.walign)) : 0) + 64 * +(wfaceCan(l, 'dots') && l.wdots === 'square')
      + 128 * +(wfaceCan(l, 'plate') && !!l.wplate), p: wfaceCan(l, 'len') ? l.wlen || 0 : wfaceCan(l, 'deg') ? l.wdeg || 0 : 0 };
}
// The parts with letters: their own font at their size (studio.py WFACE_FONTS); the sky's word — a second one
export const wfaceFonts = (l) => (l.part === 'linesky' && l.wshow === 'word' ? 2 : ['thintime', 'textdate', 'month', 'linesky', 'ribbon'].includes(l.part) ? 1 : 0);
// A part shown its own way — a piece too, beside the part itself: key, name, part, how
export const WFACE_MORE = [
  ['dothours', 'Hours in dots', 'dottime', { wshow: 'h' }], ['dotminutes', 'Minutes in dots', 'dottime', { wshow: 'm' }],
  ['sqhours', 'Hours in squares', 'dottime', { wshow: 'h', wdots: 'square' }], ['sqminutes', 'Minutes in squares', 'dottime', { wshow: 'm', wdots: 'square' }],
  ['thinhours', 'Thin hours', 'thintime', { wshow: 'h' }], ['thinminutes', 'Thin minutes', 'thintime', { wshow: 'm' }],
  ['dotday', 'Weekday in dots', 'dotline', { wshow: 'day' }], ['dotdaynum', 'Weekday and day in dots', 'dotline', { wshow: 'daynum' }],
  ['dotnummon', 'Day and month in dots', 'dotline', { wshow: 'nummon' }], ['dotnum', 'Day in dots', 'dotline', { wshow: 'num' }],
  ['dotmon', 'Month\'s name in dots', 'dotline', { wshow: 'mon' }], ['sqday', 'Weekday in squares', 'dotline', { wshow: 'day', wdots: 'square' }],
  ['sqnum', 'Day in squares', 'dotline', { wshow: 'num', wdots: 'square' }], ['sqmon', 'Month\'s name in squares', 'dotline', { wshow: 'mon', wdots: 'square' }],
  ['textshort', 'Short date in words', 'textdate', { wshow: 'all' }],
  ['textstack', 'Weekday over the day', 'textdate', { wshow: 'stack' }],
  ['dotpic', 'Sky in dots', 'dotsky', { wshow: 'pic' }], ['dotdeg', 'Degrees in dots', 'dotsky', { wshow: 'deg' }],
  ['sqpic', 'Sky in squares', 'dotsky', { wshow: 'pic', wdots: 'square' }], ['sqdeg', 'Degrees in squares', 'dotsky', { wshow: 'deg', wdots: 'square' }],
  ['skyword', 'Weather in strips with a word', 'linesky', { wshow: 'word' }], ['skystack', 'Weather in strips, stacked', 'linesky', { wshow: 'stack' }],
  ['stripshort', 'Short glyph strips', 'dtglyph', { wlen: 260, color3: '#E3170A' }]];
export const PRESENCE_LOOKS = [['list', 'List'], ['rails', 'Rails'], ['table', 'Table']];  // (studio.py PRESENCE_LOOKS — the same order)
// The agent's looks and moods (studio.py AGENT_MOODS, agent.h AG_NAMES — the same order); 'all' — all of them in turn
export const AGENT_LOOKS = [['face', 'Dot face'], ['orb', 'Dot orb']];
export const VACUUM_LOOKS = [['popka', 'Popka'], ['pages', 'Pages']];  // (studio.py VACUUM_LOOKS — the same order)
// Vacuum's parts (studio.py VACUUM_PARTS, vacuum.h VP_* — the same order): key, name, page (-1 — every page), whether it
// has words (its font: the size × the scale), its colors — [label, default] each; where it stands by default — the
// user's tuning saved as App's default (1 Dec 2026; vacuum.h VP_DEF — the same)
export const VACUUM_PAGES = ['Status', 'Mode', 'Rooms'];
// The pages' order, left to right (studio.py VACUUM_ORDERS, vacuum.h VC_ORDERS — the same): by default the mode left, the
// status in the middle (it opens there), the rooms right — the user's word, 1 Dec 2026; his to change, as the cities
export const VACUUM_ORDERS = ['mode,status,rooms', 'status,mode,rooms', 'status,rooms,mode', 'mode,rooms,status', 'rooms,status,mode', 'rooms,mode,status'];
const VAC_KEYS = ['status', 'mode', 'rooms'];
export const orderName = (o) => o.split(',').map((k) => VACUUM_PAGES[VAC_KEYS.indexOf(k)]).join(' · ');
// What stands in each place of screen s (0 the status, 1 the mode, 2 the rooms)
export function vacuumOrder(s) {
  const v = s?.layers.find((l) => l.type === 'vacuum');
  const o = VACUUM_ORDERS.includes(v?.order) ? v.order : VACUUM_ORDERS[0];
  return o.split(',').map((k) => VAC_KEYS.indexOf(k));
}
export const VACUUM_PARTS = [
  ['robot', 'Robot', 0, false, [['Body', '#1B1D21'], ['Brushes', '#6B6E74'], ['Crumbs', '#D9C7A6']]],
  ['title', 'Status', 0, true, [['Text', '#FFF8EE']]],
  ['sub', 'Status line', 0, true, [['Text', '#9A9A9F']]],
  ['stats', 'Area and time', 0, true, [['Text', '#C9CACF']]],
  ['slider', 'Slider', 0, false, [['Track', '#191B1E'], ['Marks', '#3A3D43']], { dy: 2 }],
  ['wmop', 'Mop word', 0, true, [['Text', '#7CC4FF']]],
  ['wdock', 'Dock word', 0, true, [['Text', '#C9CACF']]],
  ['wvac', 'Vacuum word', 0, true, [['Text', '#FFB547']]],
  ['dots', 'Page dots', -1, false, [['This page', '#FFF8EE'], ['Others', '#5E5F64']], { dy: -6 }],
  ['lsuct', 'Suction caption', 1, true, [['Text', '#9A9A9F']]],
  ['suct', 'Suction', 1, true, [['Buttons', '#26292D']]],
  ['lwater', 'Water caption', 1, true, [['Text', '#9A9A9F']]],
  ['water', 'Water', 1, true, [['Buttons', '#26292D']]],
  ['room0', 'Living room', 2, true, [['Tile', '#26292D']]],
  ['room1', 'Kitchen', 2, true, [['Tile', '#26292D']]],
  ['room2', 'Bedroom', 2, true, [['Tile', '#26292D']]],
  ['room3', 'Hall', 2, true, [['Tile', '#26292D']]],
  // a page's block: all of that page moved and sized together (on top of each part's own; vacuum.h VP_BLOCK0)
  ['block0', 'Status block', 0, false, [], { dy: -24.75 }],
  ['block1', 'Mode block', 1, false, []],
  ['block2', 'Rooms block', 2, false, []],
  // the status, its line, area and time together (on top of each one's own; vacuum.h VP_INFO)
  ['info', 'Info', 0, false, [], { dy: 15, scale: 1.08 }],
];
// A Vacuum part's size × its page's block's (its font is made at that: studio.py write_sketch)
export function vpartFontScale(l) {
  const s = screenOf(l.id), pg = vpartContent(l);
  if (!s || pg < 0 || /^block|^info$/.test(l.part)) return l.scale;
  const by = (part) => s.layers.find((q) => q.type === 'vpart' && q.part === part && !q.hidden)?.scale ?? 1;
  const info = ['title', 'sub', 'stats'].includes(l.part) ? by('info') : 1;
  return Math.round(l.scale * by(`block${pg}`) * info * 1000) / 1000;
}
export const vpartOf = (l) => VACUUM_PARTS.find(([k]) => k === l.part) || VACUUM_PARTS[1];
export const vpartContent = (l) => vpartOf(l)[2];  // (its page: 0 the status, 1 the mode, 2 the rooms; -1 — every one)
export const vpartPage = (l) => { const c = vpartContent(l); return c < 0 ? c : vacuumOrder(screenOf(l.id)).indexOf(c); };  // (its place)
// Vacuum l of screen s (look Pages) gets every part it lacks, after its last part (or right after it), each at its place
export function setVacuumParts(s, l) {
  const tmp = { id: '', layers: [...s.layers] }, add = [];
  for (const [part, name, , , cols, place] of VACUUM_PARTS) {
    if (s.layers.some((q) => q.type === 'vpart' && q.part === part)) continue;
    const at = { part, name, scale: 1, ...(BOARD.way === 'landscape' ? place || {} : {}) };  // (the user's tuning: the wide's; upright — the mockup's places)
    ['color', 'color2', 'color3'].forEach((key, i) => { if (cols[i]) at[key] = cols[i][1]; });
    const q = newLayer('vpart', at, tmp);
    tmp.layers.push(q), add.push(q);
  }
  // (the blocks right after Vacuum, under its parts: a click on a part takes the part, on the rest — the block)
  // (the info over its three lines — right after them: a click on any of them takes all three; one alone — the list)
  const blocks = add.filter((q) => /^block/.test(q.part)), info = add.filter((q) => q.part === 'info');
  const parts = add.filter((q) => !/^block/.test(q.part) && q.part !== 'info');
  const last = s.layers.reduce((at, q, i) => (q.type === 'vpart' ? i : at), s.layers.indexOf(l));
  s.layers.splice(last + 1, 0, ...parts);
  s.layers.splice(s.layers.indexOf(l) + 1, 0, ...blocks);
  if (info.length) {
    const after = s.layers.reduce((at, q, i) => (q.type === 'vpart' && ['title', 'sub', 'stats'].includes(q.part) ? i : at), -1);
    s.layers.splice(after >= 0 ? after + 1 : s.layers.length, 0, ...info);
  }
  return add.length;
}
// Timer's screens — the studio's pages (timer.h TV_*, the same order): each a still copy of the engine in Edit; Try's
// switch brings the watch there (the command "timer show N")
export const TIMER_PAGES = ['Timers', 'Edit', 'New timer', 'Running', 'Paused', 'Time’s up', 'Timer ended', 'Always On'];
// Timer's parts (studio.py TIMER_PARTS, timer.h TPT_* — the same order): key, name, the pages it is on, its shape (what
// the panel offers: text — its size; box, grid — width, height, corners; ring — its thickness; ticks — length and
// thickness; badge — its size), its colors — [label, default] each, a plate's corners — [inner, along the glass] px
// ('g' — the glass's, 14 px in)
export const TIMER_PARTS = [
  ['tiles', 'Tiles', [0, 1], 'grid', [['Tile', '#17171A']], [34, 74]],
  ['tnum', 'Tile number', [0, 1], 'text', [['Text', '#FFF8EE']]],
  ['tunit', 'Tile unit', [0, 1], 'text', [['Text', '#9A9A9F']]],
  ['add', 'New tile', [0, 1], 'grid', [['Outline', '#232327'], ['Plus', '#FF9F43'], ['Inside', '#000000']], [34, 74]],
  ['xbadge', 'Delete badge', [1], 'badge', [['Badge', '#FF5A4E'], ['Cross', '#000000']]],
  ['done', 'Done', [1], 'text', [['Text', '#FF9F43']]],
  ['ticks', 'Ticks', [2, 3, 4], 'ticks', [['Hour marks', '#77777C'], ['Minute marks', '#3A3A3F']]],
  ['ring', 'Ring', [2, 3, 4], 'ring', [['Ring', '#FF9F43'], ['Track', '#222225'], ['Paused', '#8A5A2A']]],
  ['nnum', 'Minutes', [2], 'text', [['Text', '#FFF8EE']]],
  ['ncap', 'Minutes caption', [2], 'text', [['Text', '#9A9A9F']]],
  ['start', 'Start button', [2], 'box', [['Button', '#FF9F43'], ['Label', '#000000']], [24, 'g']],
  ['cancel', 'Cancel button', [2], 'box', [['Button', '#232327'], ['Cross', '#FFF8EE']], [24, 'g']],
  ['rtime', 'Time left', [3, 4], 'text', [['Text', '#FFF8EE'], ['Paused', '#9A9A9F']]],
  ['rof', 'Length line', [3, 4], 'text', [['Text', '#9A9A9F']]],
  ['pause', 'Pause button', [3, 4], 'box', [['Button', '#FF9F43'], ['Icon', '#000000']], [24, 'g']],
  ['plus', '+1 button', [3, 4], 'box', [['Button', '#232327'], ['+1', '#FFF8EE'], ['MIN', '#9A9A9F']], [24, 'g']],
  ['stop', 'Stop button', [3, 4], 'box', [['Button', '#232327'], ['Icon', '#FFF8EE']], [24, 'g']],
  ['ripples', 'Ripples', [5], 'ring', [['Rings', '#FF9F43']]],
  ['ulabel', 'Time’s up label', [5], 'text', [['Text', '#FF9F43']]],
  ['ulen', 'Length', [5], 'text', [['Text', '#FFF8EE']]],
  ['uover', 'Overtime', [5], 'text', [['Text', '#FF9F43']]],
  ['uplus', '+1 min button', [5], 'box', [['Button', '#232327'], ['Label', '#FFF8EE']], [24, 'g']],
  ['ustop', 'Stop button', [5], 'box', [['Button', '#FF9F43'], ['Label', '#000000']], [24, 'g']],
  ['etitle', 'Title', [6], 'text', [['Text', '#FF9F43'], ['Icon', '#FF9F43']]],
  ['etime', 'End time', [6], 'text', [['Text', '#FFF8EE']]],
  ['elen', 'Length line', [6], 'text', [['Text', '#9A9A9F']]],
  ['erestart', 'Restart button', [6], 'box', [['Button', '#232327'], ['Label', '#FFF8EE']], [24, 'g']],
  ['eok', 'OK button', [6], 'box', [['Button', '#FF9F43'], ['Label', '#000000']], [24, 'g']],
  ['aclock', 'Time and date', [7], 'text', [['Time', '#FFF8EE'], ['Date', '#9A9A9F']]],
  ['amin', 'Minutes left', [7], 'text', [['Text', '#FF9F43'], ['Paused', '#9A9A9F']]],
  ['aends', 'Ends line', [7], 'text', [['Text', '#9A9A9F']]],
];
// Which have fonts (studio.py TIMER_PARTS: made at the part's size), which are sized with the tiles
const TIMER_FONTS = { tnum: 1, tunit: 1, add: 1, xbadge: 1, done: 1, nnum: 1, ncap: 1, start: 2, cancel: 1, rtime: 1, rof: 1, pause: 1,
  plus: 2, stop: 1, ulabel: 1, ulen: 1, uover: 1, uplus: 1, ustop: 2, etitle: 2, etime: 1, elen: 1, erestart: 1, eok: 1,
  aclock: 2, amin: 2, aends: 2 };
export const TIMER_TILE_PARTS = new Set(['tnum', 'tunit', 'add', 'xbadge']);
export const tpartOf = (l) => TIMER_PARTS.find(([k]) => k === l.part) || TIMER_PARTS[0];
export const tpartFonts = (l) => TIMER_FONTS[l.part] || 0;
export const timerGlass = () => Math.max(0, (CORNER || 54) - 14);  // (timer.h TM_GR: the glass's corners, 14 px in)
// A Timer part's corners as drawn: its own, or the mockup's (-1); [inner, along the glass]
export const tpartCorners = (l) => { const c = tpartOf(l)[5] || [0, 0]; return [l.ri >= 0 ? l.ri : c[0], l.ro >= 0 ? l.ro : c[1] === 'g' ? timerGlass() : c[1]]; };
// Its font's size: its own × the tiles' for theirs (studio.py write_sketch: fscale)
export function tpartFontScale(l) {
  const s = screenOf(l.id);
  const tiles = TIMER_TILE_PARTS.has(l.part) ? s?.layers.find((q) => q.type === 'tpart' && q.part === 'tiles')?.scale ?? 1 : 1;
  return Math.round((l.scale ?? 1) * tiles * 1000) / 1000;
}
// Its numbers to the engine (studio.py tpart_numbers; timer.h tm_parts_read): p2 — which + 256 hidden, p3 — width % +
// 1000 × height %, p — inner + 1 + 1000 × (outer + 1)
export function tpartNumbers(l) {
  const pct = (v) => Math.min(400, Math.max(20, Math.round((v ?? 1) * 100)));
  const rad = (v) => Math.min(300, Math.max(-1, Math.round(v ?? -1))) + 1;
  return { p2: Math.max(0, TIMER_PARTS.findIndex(([k]) => k === l.part)) + (l.hidden ? 256 : 0), p3: pct(l.sw) + 1000 * pct(l.sh),
    p: rad(l.ri) + 1000 * rad(l.ro) };
}
// The page a part shows on: the one open if it is there, else its first
export const tpartPage = (l, now) => { const pg = tpartOf(l)[2]; return pg.includes(now) ? now : pg[0]; };
// Timer l of screen s gets every part it lacks, right after it (in TIMER_PARTS' order), each at its place
export function setTimerParts(s, l) {
  const tmp = { id: '', layers: [...s.layers] }, add = [];
  for (const [part, name, , , cols] of TIMER_PARTS) {
    if (s.layers.some((q) => q.type === 'tpart' && q.part === part)) continue;
    const at = { part, name, scale: 1, sw: 1, sh: 1, ri: -1, ro: -1 };
    ['color', 'color2', 'color3'].forEach((key, i) => { at[key] = cols[i] ? cols[i][1] : '#000000'; });
    const q = newLayer('tpart', at, tmp);
    tmp.layers.push(q), add.push(q);
  }
  const last = s.layers.reduce((at, q, i) => (q.type === 'tpart' ? i : at), s.layers.indexOf(l));
  s.layers.splice(last + 1, 0, ...add);
  return add.length;
}
export const AGENT_MOODS = {
  face: [['idle', 'Idle'], ['happy', 'Happy'], ['laugh', 'Laughing'], ['angry', 'Angry'], ['sad', 'Sad'], ['surprised', 'Surprised'],
    ['love', 'In love'], ['confused', 'Confused'], ['wink', 'Winking'], ['bored', 'Bored'], ['scared', 'Scared'], ['done', 'Done']],
  orb: [['idle', 'Idle'], ['listen', 'Listening'], ['think', 'Thinking'], ['search', 'Searching'], ['speak', 'Speaking'], ['happy', 'Happy'],
    ['angry', 'Angry'], ['sad', 'Sad'], ['surprised', 'Surprised'], ['done', 'Done'], ['error', 'Error'], ['sleep', 'Sleeping']],
};
// The panel's looks (studio.py SHADE_LOOKS — the same names): a rectangle's — shade_rect.h SH_*, rect-quick.html's
// variants 1, 3, 7, 8; the round board's — one, Wear OS 6 (shade_round.h)
// (names of our own: no Google names in the editor — docs/publishing.md; the keys stay, projects keep their looks)
const ALL_SHADES = ROUND ? [['wear', 'Pills']] : [['full', 'Full sheet'], ['dual', 'Two cards'], ['corner', 'Corner card'], ['strip', 'Strip']];
// (a passport's "shades": the looks this board has — the square only the strip, square-screens.html 7C)
export const SHADE_LOOKS = ALL_SHADES.filter(([look]) => !BOARD.shades || BOARD.shades.includes(look));
// The clocks' looks (sclock.h SC_*; studio.py SC_LOOKS — the same order): the name, its three colors and what each is
// called (null — the look has no such color), how many fonts it has
export const CLOCK_LOOKS = [
  ['hairline', 'Hairline', ['#FFF8EE', '#FF8A80', '#5E5F64'], ['Digits', 'Dots', null], 1],
  ['tall', 'Tall', ['#FFF8EE', '#FF8A80', '#5E5F64'], ['Digits', 'Colon', null], 1],
  ['sport', 'Sport', ['#FFF8EE', '#FF8A80', '#3D2522'], ['Digits', 'Accent', 'Streaks'], 2],
  ['serif', 'Serif', ['#FFF8EE', '#FF8A80', '#9E9E9E'], ['Digits', 'Colon', 'a.m.'], 3],
  ['terminal', 'Terminal', ['#FFB547', '#7D5D33', '#5E5F64'], ['Text', 'Prompt', null], 4],
  ['lcd', 'LCD', ['#FF4D42', '#2A0F0D', '#5E5F64'], ['Lit', 'Dark', null], 1],
  ['neon', 'Neon', ['#FF3FC2', '#2EDCFF', '#5E5F64'], ['Hours', 'Minutes', null], 2],
  ['sunset', 'Sunset', ['#FFE7A0', '#FF8A80', '#B98CFF'], ['Top', 'Middle', 'Bottom'], 1],
  ['shadow', 'Long shadow', ['#FFF8EE', '#FF8A80', '#5C302B'], ['Digits', 'Colon', 'Shadow'], 2],
  ['liquid', 'Liquid', ['#D6E6FF', '#4F7FE0', '#1B2430'], ['Water', 'Deep water', 'Empty'], 1],
  ['flip', 'Flip', ['#FFF8EE', '#313434', '#5E5F64'], ['Digits', 'Cards', null], 1],
  ['comet', 'Comet', ['#FFF8EE', '#FF8A80', '#3A3B40'], ['Digits', 'Comet', 'Dots'], 1],
  ['stack', 'Stack', ['#FFF8EE', '#FF8A80', '#5E5F64'], ['Hours', 'Minutes', null], 1],
  ['poster', 'Poster', ['#FFF8EE', '#FF8A80', '#5E5F64'], ['Hours', 'Minutes', null], 1],
  ['hands', 'Hands', ['#FFF8EE', '#FF8A80', '#4A4B50'], ['Hands', 'Second hand', 'Dots'], 0],
  ['bezel', 'Bezel', ['#FFF8EE', '#FF8A80', '#9E9E9E'], ['Hour', 'Marker', 'Scale'], 3],
];
export const clockLook = (l) => CLOCK_LOOKS.find(([k]) => k === l.look) || CLOCK_LOOKS[0];
// What a live card or a device screen shows (device.h: DV_CPU …)
export const DEVS = [['cpu', 'Processor'], ['mem', 'Memory'], ['bat', 'Battery'], ['temp', 'Temperature'], ['snd', 'Sound'], ['mot', 'Motion']];
export const KIND_INDEX = { date: 0, clock: 1, weather: 2, arc: 3, city: 4, wxicon: 5, wxtemp: 6, wxhilo: 7, hourly: 8, dots: 9, title: 10, card: 11, edge: 12, scroll: 13, steps: 14, stars: 15, feels: 17, display: 18, battery: 19, stnum: 20, stcap: 21, stfoot: 22, stchart: 23, curve: 24, stepring: 25, weekarc: 26, infoline: 27, forecast: 28, dateframe: 29, dotclock: 30, music: 31, recorder: 32, snkdots: 33, snkspace: 34, snkiso: 35, batring: 36, parrot: 37, devcard: 38, device: 39, charge: 40, video: 41, shade: 42, sclock: 43, radio: 44,
  rtime: 45, rname: 46, rsong: 47, rbtn: 48, rline: 49, rrays: 50, rplay: 51, rbrowse: 52, rfolder: 53, rvolume: 54,
  wxdigits: 55, wxcurve: 56, wxbaro: 57, wxwear: 58, wxbuddy: 59, wxpixel: 60, wxweek: 61, pomodoro: 62, agent: 63, morph: 64, flow: 65, shift: 66, fpart: 67, vacuum: 68, vpart: 69, phone: 70, presence: 71, wface: 72, aodset: 73, talk: 74, wlink: 75, themeset: 76, timer: 77, tpart: 78, updset: 79 };
export const WXW = ['wxdigits', 'wxcurve', 'wxbaro', 'wxwear', 'wxbuddy', 'wxpixel', 'wxweek'];  // the weather widgets
// Their layouts on the 7-inch board (studio.py WXLOOKS — the same names, in the same order: wxwidgets.h p3;
// web/mockups/weather-widgets-rect.html 1A; 2A, 2B; 3A, 3B; 4A, 4B; 5A, 5B; 6A, 6B; 7A, 7B). A third element true — a
// board's own layout, offered only where its passport's "wxlooks" lists it (wxLooksOf): the digits under the clock — the
// WT32-SC01 Plus held wide's 1B (web/mockups/wt32-widgets.html), not drawn on the 7-inch board
export const WXLOOKS = {
  wxdigits: [['side', 'Beside the clock'], ['band', 'Under the clock', true]],
  wxcurve: [['band', 'Under the clock'], ['side', 'Beside the clock']],
  wxbaro: [['side', 'Dial'], ['band', 'Ruler']],
  wxwear: [['side', 'Beside the clock'], ['band', 'In a row']],
  wxbuddy: [['side', 'Beside the clock'], ['peek', 'Peeking']],
  wxpixel: [['whole', 'Whole screen'], ['band', 'Under the clock']],
  wxweek: [['band', 'Seven days'], ['side', 'Five days']],
};
// The layouts this board offers a widget: its passport's "wxlooks" ({widget: {layout: {name — what it is called here,
// the rest — its sizes over the looks}}}) — the ones it lists, by their names there (the 7-inch board held tall: under /
// over, across / upright); a widget it doesn't list (or a board without the key) — all but the boards' own
export const wxLooksOf = (type) => {
  const by = BOARD.wxlooks?.[type];
  return (WXLOOKS[type] || []).filter(([v, , own]) => (by ? v in by : !own)).map(([v, t]) => [v, by?.[v]?.name || t]);
};
const lookSizes = (type, look) => { const { name, ...sizes } = BOARD.wxlooks?.[type]?.[look] || {}; return sizes; };
// The GPS map (gpsmap.h; Layers → Maps, the round AMOLED boards — PopkaMaps, 14 Dec 2026): the district, a car on its routes,
// the HUD; its zoom (studio.py GPSMAP_ZOOMS — the same order: 0.6, 1.6, 3.6 px a metre) and the car's pace (× 1, × 3)
KIND_INDEX.gpsmap = 80;
KIND_INDEX.piece = 81;
KIND_INDEX.kpart = 82;  // (talk.h FL_KPART: a part of the Agent's screens)
// What people make (piece.h; js/pieces.js): one kind for all of them — `piece` says which folder of development/, `vals` —
// what its fields are set to
KINDS.piece = { group: 'piece', name: 'Piece', sub: 'Made in the folder development', scale: 1 };
KINDS.gpsmap = { group: 'gpsmap', name: 'GPS map', sub: 'The district\'s map: a car drives its routes, turns, speed, home on the rim', zoom: 'near', pace: 'normal', look: 'road',
  th_road: 'standard', th_tilt: 'standard', th_wide: 'standard' };
// The pixel art layers (pixelart.h): what is around the picture, its trail
export const PIXEL_ART = ['parrot'];
export const CURVES = [['weekday', 'Weekday'], ['shortdate', 'Day and date'], ['daymonth', 'Date'], ['weather', 'Weather'], ['steps', 'Steps'], ['datesteps', 'Date and steps'], ['battery', 'Battery']];
export const INFOS = [['words', 'Words'], ['short', 'Short'], ['icons', 'Icons']];
// The Face folder's ready pieces from the twenty face mockups: each — layers with their looks (a kind and what differs)
const BLUE = '#A8C7FA', CORAL = '#FF8A80', GREEN = '#6DD58C';
export const FACE_PRESETS = {
  pDateArc: { name: 'Curved date', icon: 'curve', parts: [['curve', { name: 'Curved date', what: 'shortdate' }]] },
  pStepsRing: { name: 'Steps ring', icon: 'stepring', parts: [['stepring', {}], ['curve', { name: 'Curved steps', what: 'steps', angle: 180, color: CORAL }]] },
  pBatRing: { name: 'Battery ring', icon: 'batring', parts: [['batring', {}], ['curve', { name: 'Curved battery', what: 'battery', angle: 180, color: GREEN }]] },
  pWeekday: { name: 'Curved weekday', icon: 'curve', parts: [['curve', { name: 'Curved weekday', what: 'weekday', radius: 200, size: 20, spacing: 4 }]] },
  pDayMonth: { name: 'Curved day & month', icon: 'curve', parts: [['curve', { name: 'Curved day & month', what: 'daymonth', angle: 180, radius: 200, size: 20, spacing: 4 }]] },
  pWxArc: { name: 'Curved weather', icon: 'curve', parts: [['curve', { name: 'Curved weather', what: 'weather', angle: -90, radius: 200, size: 20, color: BLUE }]] },
  pStepsArc: { name: 'Curved steps', icon: 'curve', parts: [['curve', { name: 'Curved steps', what: 'steps', angle: 90, radius: 200, size: 20, color: CORAL }]] },
  pBatArc: { name: 'Curved battery', icon: 'curve', parts: [['curve', { name: 'Curved battery', what: 'battery', angle: 90, radius: 200, size: 20, color: GREEN }]] },
  pDateSteps: { name: 'Curved date & steps', icon: 'curve', parts: [['curve', { name: 'Curved date & steps', what: 'datesteps', angle: 180, radius: 200, size: 18, spacing: 2 }]] },
  pWeek: { name: 'Curved week', icon: 'weekarc', parts: [['weekarc', { name: 'Curved week' }]] },
  pInfoWords: { name: 'Weather & steps', icon: 'infoline', parts: [['infoline', { name: 'Weather & steps' }]] },
  pForecast: { name: 'Hourly forecast', icon: 'forecast', parts: [['forecast', { name: 'Hourly forecast' }]] },
  pDateFrame: { name: 'Date frame', icon: 'dateframe', parts: [['dateframe', {}]] },
  pInfoShort: { name: 'Weather & steps, short', icon: 'infoline', parts: [['infoline', { name: 'Weather & steps, short', format: 'short', color: CORAL }]] },
  pDotClock: { name: 'Dot clock', icon: 'dotclock', parts: [['dotclock', {}]] },
  pInfoIcons: { name: 'Weather & steps, icons', icon: 'infoline', parts: [['infoline', { name: 'Weather & steps, icons', format: 'icons', size: 20, weight: 700, color: '#FFF8EE', dy: -32 }]] },
};
// The agent: a piece a look (Layers → Agent)
FACE_PRESETS.pAgentFace = { name: 'Dot face', icon: 'agent', parts: [['agent', { name: 'Dot face', look: 'face', mood: 'happy' }]] };
FACE_PRESETS.pAgentOrb = { name: 'Dot orb', icon: 'agent', parts: [['agent', { name: 'Dot orb', look: 'orb', mood: 'think' }]] };
// Who is home: a piece a look (Layers → Presence)
FACE_PRESETS.pPresList = { name: 'Presence list', icon: 'presence', parts: [['presence', { name: 'Presence list', look: 'list' }]] };
FACE_PRESETS.pPresRails = { name: 'Presence rails', icon: 'presence', parts: [['presence', { name: 'Presence rails', look: 'rails' }]] };
FACE_PRESETS.pPresTable = { name: 'Presence table', icon: 'presence', parts: [['presence', { name: 'Presence table', look: 'table' }]] };
// Watch face parts: a piece a part (in Layers' shelves by what it shows: panels.js), and whole faces of them (Layers →
// Presets): a click adds every part as a layer of its own — each can be moved, sized and colored
const wfPart = (key, over = {}) => {
  const [, called, of, how] = WFACE_MORE.find(([k]) => k === key) || [key, '', key, {}];
  const [part, name, , dx, dy, , own] = WFACE_PARTS.find(([k]) => k === of);
  return ['wface', { name: called || name, part, dx, dy, ...(own || {}), ...how, ...over }];
};
for (const [key, name] of [...WFACE_PARTS, ...WFACE_MORE]) FACE_PRESETS['pWf' + key] = { name, icon: 'wface', parts: [wfPart(key)] };
// (its first part — or the one its row names last — is in no other face: by it the tile knows it is on the watch, panels.js presetSig)
export const WFACE_FACES = [
  ['pFaceSlash', 'Slash', ['slashbat', ['dothours', { dx: -129, dy: -65, scale: 1.417 }], ['dotminutes', { dx: 129, dy: 65, scale: 1.417 }],
    ['dotsky', { dx: 227, dy: -95, walign: 'right', wdeg: 125 }], ['dotday', { dx: -213, dy: 63, scale: 1.028, walign: 'left' }],
    ['dotnummon', { dx: -213, dy: 97, scale: 1.028, walign: 'left', color: '#8F8F8F' }]]],
  ['pFaceSquares', 'Six squares', ['sqbat', ['sqhours', { dx: -81, dy: -83, scale: 1.833 }], ['sqminutes', { dx: -81, dy: 86, scale: 1.833 }],
    ['sqpic', { dx: 106, dy: -117, scale: 1.25 }], ['sqdeg', { dx: 106, dy: -53, scale: 1.1 }], ['sqday', { dx: 106, dy: 53, scale: 1.222 }],
    ['sqnum', { dx: 106, dy: 97, scale: 1.222 }], ['sqmon', { dx: 106, dy: 141, scale: 1.222, color: '#8F8F8F' }]]],
  ['pFaceEdge', 'Three strips on the edge', ['rimhours', 'rimbat', 'rimweek', 'thintime', 'textdate', ['skyword', { scale: 1.06 }]]],
  ['pFaceCoil', 'Coil', [['coil', { dx: -69 }], ['ringbat', { dx: -69 }], ['dottime', { dx: 123, scale: 0.367, walign: 'left' }],
    ['dotsky', { dx: 121, dy: -81, scale: 0.875, walign: 'left' }], ['dotday', { dx: 123, dy: 65, scale: 0.944, walign: 'left' }],
    ['dotnummon', { dx: 123, dy: 95, scale: 0.944, walign: 'left', color: '#8F8F8F' }]]],
  ['pFaceHill', 'Hill', ['hill', ['dottime', { dx: -207, dy: -113, scale: 0.767, walign: 'left' }], ['dotsky', { dx: 212, dy: -132, scale: 1.05, walign: 'right' }],
    ['dotline', { dx: 209, dy: -81, scale: 0.833, walign: 'right', color: '#8F8F8F' }], ['stripshort', { dy: 161, scale: 0.917, wlen: 284 }]]],
  ['pFaceDay', 'Day round the glass', ['dayrim', ['talltime', { dy: -13 }], 'dotline', ['dotsky', { scale: 0.9, wdeg: 106 }],
    ['stripshort', { dy: 121, scale: 0.917, wlen: 229 }]]],
  ['pFacePlanet', 'Sunrise over a planet', ['planetbat', 'planet', ['thintime', { dy: 69, scale: 0.784 }],
    ['textshort', { dx: 14, dy: 151, scale: 0.96, walign: 'right' }], ['linesky', { dx: 38, dy: 151, scale: 0.963, walign: 'left' }]]],
  ['pFaceArrows', 'Field of arrows', ['arrows', ['dotline', { dx: -177, dy: -128, scale: 0.944, walign: 'left' }],
    ['dotsky', { dx: 179, dy: -128, scale: 0.85, walign: 'right' }], ['stripshort', { dy: 139, scale: 1.083, wlen: 327 }]]],
  ['pFaceStars', 'Constellations', ['nightsky', 'starclock', 'starbat', ['dotline', { dx: -155, dy: 153, scale: 0.889, walign: 'left' }],
    ['dotsky', { dx: 159, dy: 153, scale: 0.8, walign: 'right' }]], 1],
  ['pFaceOrbits', 'Orbits', ['orbits', 'orbsun', 'orbbat', ['dotdaynum', { dx: 141, dy: -143, scale: 0.944 }], ['dotsky', { dx: 141, dy: 142, scale: 0.85 }]]],
  ['pFaceHands', 'Capsule hands', ['rimdots', 'seconds', ['textstack', { dx: -137, dy: 0 }], ['skystack', { dx: 139, dy: 0, scale: 0.926 }], 'hands']],
  ['pFaceTiles', 'Widgets', ['tiletime', 'tilesky', 'discdate', 'discdeg', 'tilebat']],
  ['pFaceScale', 'Scale', ['ribbon', ['thinhours', { dx: -22, dy: -45, scale: 1.162, walign: 'right' }], ['thinminutes', { dx: 22, dy: -45, scale: 1.162, walign: 'left' }],
    ['textshort', { dx: 12, dy: -147, walign: 'right' }], ['linesky', { dx: 42, dy: -147, walign: 'left' }], ['stripshort', { dy: 151, scale: 1, wlen: 220 }]]],
  ['pFaceMonth', 'Month in dots', ['month', ['dottime', { dx: 126, dy: -67, scale: 0.683 }], ['dotdaynum', { dx: 126, dy: -125 }],
    ['dotsky', { dx: 126, dy: 17, scale: 1.05, wdeg: 119 }], ['stripshort', { dx: 126, dy: 89, wlen: 198 }]]],
  ['pFaceCyber', 'Cyberpunk', ['cyclock', 'cydate', 'cybat', 'cywx', 'cydeco']],
  ['pFaceTerminal', 'Terminal', ['tmtabs', 'tmclock', 'tmdate', 'tmwx', 'tmpwr']],
  // (6 Dec 2026: the places, sizes and colors the user fitted on the 2.06 — PopkaWatch's face "Test")
  ['pFaceDots', 'Dots and glyphs', [['dtclock', { dy: -28, scale: 1.17 }], ['dtdate', { dx: -114, dy: -145, scale: 1.12 }],
    ['dtpct', { dx: 174, dy: -143, scale: 1.19 }], ['dtglyph', { dy: 80, scale: 1.14, color3: '#A80800' }],
    ['dtwx', { dx: -137, dy: 141 }], ['dtword', { dx: 160, dy: 146, scale: 1.06, color: '#FFF8EE', color2: '#E3E3E3' }]]],
  ['pFaceNeon', 'Neon sign', ['nnclock', 'nndate', 'nnwx', 'nnbat']],
  ['pFacePixels', 'Pixels', ['pxclock', 'pxdate', 'pxbat', 'pxwx']],
  ['pFaceOutline', 'Outline', ['frame', 'wclock', ['dateline', { dy: -96 }], ['wxrow', { dx: 0, dy: 76 }], ['pct', { dy: 122 }]]]];
for (const [key, name, parts, by = 0] of WFACE_FACES) {
  FACE_PRESETS[key] = { name, icon: 'wface', by, parts: parts.map((q) => (Array.isArray(q) ? wfPart(q[0], q[1]) : wfPart(q))) };
}
FACE_PRESETS.pAgentMorph = { name: 'Dot morph', icon: 'morph', parts: [['morph', {}]] };
// Dot watch face (morph.h MO_FACE; web/mockups/watch206-face.html): the clock, the date, the weather and the orb by
// swipes, the orb's smart-home lines; colors by meaning
FACE_PRESETS.pAgentMorphFace = { name: 'Dot watch face', icon: 'morph', parts: [['morph', { name: 'Dot watch face', picture: 'face', palette: 'meaning' }]] };
// Liquid and Focus (shift.h; Layers → Development): a tile a look
FACE_PRESETS.pShiftLiquid = { name: 'Mercury', icon: 'liquid', parts: [['shift', { name: 'Mercury', look: 'liquid' }]] };
FACE_PRESETS.pShiftFocus = { name: 'Focus', icon: 'focus', parts: [['shift', { name: 'Focus', look: 'focus' }]] };
// (28 Nov 2026, the stand "Focus + Dot flow": the user kept two ways to try on the board)
FACE_PRESETS.pShiftGlow = { name: 'Glow', icon: 'glow', parts: [['shift', { name: 'Glow', look: 'glow' }]] };
FACE_PRESETS.pShiftLand = { name: 'Landing', icon: 'land', parts: [['shift', { name: 'Landing', look: 'land' }]] };
// Dot flow with its face's parts (Big): the clock, the date, the weather, the battery — each its own layer
FACE_PRESETS.pLuma = { name: 'Luma', icon: 'flow', parts: [['flow', { name: 'Luma', face: 'luma', parts: FLOW_PARTS_V,
  scale: 1, speed: 165, ease_in: 30, ease_out: 74, dots: 45, pairing: 'elemsShort', avar: 'tide' }]] };
FACE_PRESETS.pFlow = { name: 'Dot flow', icon: 'flow', parts: [['flow', { parts: FLOW_PARTS_V }], ...FLOW_FACE_PARTS.big.map((part) => ['fpart', { part, name: FLOW_PARTS.find(([k]) => k === part)[1] }])] };
// Pixel flow (29 Nov 2026, the stand "Пиксельные точки"): Dot flow of pixel letters — the user's own Minimal, motes, 178 /
// 76 / 79, at its size 100 % (each dot on a pixel's middle: a size between whole pixels would blur them)
FACE_PRESETS.pFlowPixel = { name: 'Pixel flow', icon: 'flow', parts: [['flow', { name: 'Pixel flow', parts: FLOW_PARTS_V, face: 'minimal', bg: 'motes',
  scale: 1, speed: 178, ease_in: 76, ease_out: 79, pfont: 'x7x13b', pdot: 'dense', pfill: 84, pbig: 'grid' }],
  ...FLOW_FACE_PARTS.minimal.map((part) => ['fpart', { part, name: FLOW_PARTS.find(([k]) => k === part)[1] }])] };
// Weather flow (29 Nov 2026, the stand "Погода из точек"): Pixel flow with its weather screen — from the right edge
FACE_PRESETS.pFlowWeather = { name: 'Weather flow', icon: 'weather', parts: [['flow', { name: 'Weather flow', parts: FLOW_PARTS_V, face: 'minimal', bg: 'motes',
  scale: 1, speed: 178, ease_in: 76, ease_out: 79, pfont: 'x7x13b', pdot: 'dense', pfill: 84, pbig: 'grid', wview: 'big', wsky: 'rain' }],
  ...FLOW_FACE_PARTS.minimal.map((part) => ['fpart', { part, name: FLOW_PARTS.find(([k]) => k === part)[1] }])] };
// Panel flow (30 Nov 2026, the stand "Шторка из точек"): Weather flow with its quick settings — down from the top edge
// (the notifications — from the left edge)
FACE_PRESETS.pFlowPanel = { name: 'Panel flow', icon: 'shade', parts: [['flow', { name: 'Panel flow', parts: FLOW_PARTS_V, face: 'minimal', bg: 'motes',
  scale: 1, speed: 178, ease_in: 76, ease_out: 79, pfont: 'x7x13b', pdot: 'dense', pfill: 84, pbig: 'grid', wview: 'big', wsky: 'rain',
  plook: 'ours', ptop: 'panel' }],
  ...FLOW_FACE_PARTS.minimal.map((part) => ['fpart', { part, name: FLOW_PARTS.find(([k]) => k === part)[1] }])] };
// Agent flow (30 Nov 2026, the stand "Агент из точек" v3): Panel flow with its agent — a finger held on the face
FACE_PRESETS.pFlowAgent = { name: 'Agent flow', icon: 'agent', parts: [['flow', { name: 'Agent flow', parts: FLOW_PARTS_V, face: 'minimal', bg: 'motes',
  scale: 1, speed: 178, ease_in: 76, ease_out: 79, pfont: 'x7x13b', pdot: 'dense', pfill: 84, pbig: 'grid', wview: 'big', wsky: 'rain',
  plook: 'ours', ptop: 'panel', avar: 'below', atext: 'fade', avoice: 'mic', aqsize: '100', aasize: '100' }],
  ...FLOW_FACE_PARTS.minimal.map((part) => ['fpart', { part, name: FLOW_PARTS.find(([k]) => k === part)[1] }])] };
// (28 Nov 2026: Focus as it is, its rebuild Dot flow's — letter by letter, no particles; Focus stays the reference)
FACE_PRESETS.pShiftFocus2 = { name: 'Focus 2.0', icon: 'focus2', parts: [['shift', { name: 'Focus 2.0', look: 'focus2' }]] };
// The clocks of sixteen looks: a piece each (Layers → Clock)
for (const [look, name, [color, color2, color3]] of CLOCK_LOOKS)
  FACE_PRESETS['pc' + look[0].toUpperCase() + look.slice(1)] = { name, icon: 'clock', parts: [['sclock', { name, look, color, color2, color3 }]] };
// A rectangle draws curved lines straight (D1): the same pieces, called what they are there
if (!ROUND) {
  KINDS.curve.name = 'Text line';
  for (const p of Object.values(FACE_PRESETS)) {
    if (p.icon !== 'curve') continue;
    p.name = p.name.replace('Curved d', 'D').replace('Curved w', 'W') + ' line';
    p.parts[0][1].name = p.name;
  }
  CURVES.push(['city', 'City']);
  // (the board counts no steps: the info line is the weather's)
  FACE_PRESETS.pInfoWords.name = 'Weather in words', FACE_PRESETS.pInfoWords.parts[0][1].name = 'Weather in words';
  FACE_PRESETS.pInfoShort.name = 'Weather, short', FACE_PRESETS.pInfoShort.parts[0][1].name = 'Weather, short';
  FACE_PRESETS.pInfoIcons.name = 'Weather with icons', FACE_PRESETS.pInfoIcons.parts[0][1].name = 'Weather with icons';
  delete FACE_PRESETS.pInfoIcons.parts[0][1].dy, delete FACE_PRESETS.pInfoIcons.parts[0][1].weight;
  delete FACE_PRESETS.pInfoIcons.parts[0][1].color;
  KINDS.infoline.sub = 'The weather in a line';
}
// A whole face from the mockups: "Four sides" — the clock in the middle, the weekday, the date, the weather and the
// steps along the four sides (mockup 2)
// (a rectangle's sizes: the 7-inch board's; a small one's (its passport's "compact") — by its own clock)
// (the 7-inch board held tall: 1C of web/mockups/rect-tall.html — the clock 156 px in the very middle, the words as wide)
const FS = BOARD.compact ? { clock: Math.round((BOARD.looks?.clock?.size || 100) * 0.9), text: 17, gap: 3 }
  : BOARD.h > BOARD.w ? { clock: 156, text: 34, gap: 6, dy: 72 } : { clock: 205, text: 34, gap: 6 };
export const FOUR_SIDES = ROUND ? [
  ['clock', { size: 116, weight: 560, width: 96, dy: 13 }],
  ['curve', { name: 'Curved weekday', what: 'weekday', radius: 200, size: 20, spacing: 4 }],
  ['curve', { name: 'Curved day & month', what: 'daymonth', angle: 180, radius: 200, size: 20, spacing: 4 }],
  ['curve', { name: 'Curved weather', what: 'weather', angle: -90, radius: 200, size: 20, color: BLUE }],
  ['curve', { name: 'Curved steps', what: 'steps', angle: 90, radius: 200, size: 20, color: CORAL }],
] : [  // (variant Q1: straight at the top and the bottom, turned along the sides; the city where the watch has the steps)
  ['clock', { own: true, size: FS.clock, ...(FS.dy && { dy: FS.dy }) }],
  ['curve', { own: true, name: 'Weekday line', what: 'weekday', angle: 0, size: FS.text, spacing: FS.gap, color: '#C9CACF' }],
  ['curve', { own: true, name: 'Date line', what: 'daymonth', angle: 180, size: FS.text, spacing: FS.gap, color: '#C9CACF' }],
  ['curve', { own: true, name: 'Weather line', what: 'weather', angle: -100, size: FS.text, spacing: FS.gap, color: BLUE }],
  ['curve', { own: true, name: 'City line', what: 'city', angle: 100, size: FS.text, spacing: FS.gap, color: CORAL }],
];
// The GPS map's parts (gpsmap.h GMP_*, studio.py GPSMAP_PARTS — the same order; 21 Dec 2026, the user: "each layer of the map
// mine to set, in every look"): each element a layer of its own, made with the map; hidden or deleted (its layer stays, "gone" in that
// look — the map's panel has it back). What a part's
// layer holds is for the look on show ("look"), the other looks' are in its "looks"; a colour '' and v -1 — the look's own.
// The board gets them as one string of the map's layer (mapPartsText; studio.py map_parts)
KIND_INDEX.mpart = 83;
KIND_INDEX.mappick = 84;
KINDS.mappick = { group: 'gpsmap', fixed: true, name: 'Map picker', sub: 'On the board: the map\'s interface or its theme, a carousel', pick: 'theme' };
KINDS.mpart = { group: 'gpsmap', name: 'Map part', sub: 'A part of the GPS map', part: 'map', look: 'road', scale: 1, color: '', color2: '', v: -1 };
export const MAP_LOOKS = ['road', 'tilt', 'wide'];  // (gpsmap.h LK_*; the six others went on 22 Dec 2026, the user's word)
export const MAP_ZOOMS = [['far', 'Far'], ['near', 'Near'], ['closest', 'Closest']];
// The map's themes (gpsmap.h THEME, studio.py GPSMAP_THEMES — the same order; 22 Dec 2026, web/mockups/navthemes.html):
// each look has its own (the map's th_road, th_tilt, th_wide). Here — the colours a part has in it until its own is set
const themeInk = (t) => {
  const [ink, dim, street, near, out, route, glow, home, house, car, carout, arrow, arrowout, accent, sign, panel, line, ground] = t.split(' ').map((c) => '#' + c);
  return { ink, dim, street, near, out, route, glow, home, house, car, carout, arrow, arrowout, accent, sign, panel, line, ground };
};
export const MAP_THEMES = [
  ['standard', 'Standard', themeInk('FFFFFF A9B1BD CFD6E0 7DB8FF 0B0D11 4A9BFF 1C5FB8 FFB020 291400 FFFFFF 262626 FFFFFF 0B2A52 4A9BFF FFFFFF 101216 3A404C 1B1E25')],
  ['day', 'Standard Day', themeInk('17191D 4D5560 1F4F9C 1A5FD0 FFFFFF 1A73E8 0B4FB0 F29900 FFFFFF 1A73E8 FFFFFF FFFFFF 0B3F91 1A73E8 FFFFFF F6F7F9 C3C8D0 E9EBEE')],
  ['neon', 'Neon Blue', themeInk('EAF6FF 7FA6D6 62C2FF A6FF3D 03101F A6FF3D 96FF3C FFB020 291400 FFFFFF 262626 FFFFFF 03101F 62C2FF 021226 010611 36709A 01040C')],
  ['roadster', 'Roadster', themeInk('FF4636 C0392C FF3B2E FFE2DA 0C0101 FFE2DA FF3A28 FFE2DA 1A0000 FFFFFF 200000 FFFFFF 5A0A06 FF3B2E FF4636 0B0101 C8261C 040000')],
  ['fallout', 'Fallout', themeInk('6BFFAE 3FE088 4DFF9A D6FFE6 001006 7DFFB0 1AFF80 1AFF80 00180A D6FFE6 003315 D6FFE6 00401B 1AFF80 00180A 010A05 1A8A44 010C06')],
  ['cyber', 'Cyberpunk', themeInk('00F0FF FF5A70 FCEE0A FCEE0A 07060D FCEE0A FCEE0A 00F0FF 04222A FCEE0A 1A1700 FFFFFF A01030 FCEE0A 07060D 07060D 0F6F7D 07060D')],
  ['gtanight', 'GTA 6 Night', { ...themeInk('FFFFFF C9C8D4 FFFFFF FF8FCB 0C0C12 F277BB FFE3F2 F277BB 1A0610 FFFFFF 0A0A0C FFFFFF 8E2F66 F277BB 1A0610 17171D 454651 454651'), north: true }],
  ['gtaday', 'GTA 6 Day', { ...themeInk('FFFFFF FFFFFF FFFFFF FF9AD0 15151A F05FAE FFFFFF F05FAE 22000F FFFFFF 0A0A0C FFFFFF 99296A F05FAE 22000F 33343C 8C919D B4B2AD'), north: true }],
];
const MAP_TILT_STANDARD = themeInk('FFFFFF 8E8E93 8E8E93 FFFFFF 000000 2F8FFF 2F8FFF FFB020 1A0D00 FFFFFF 000000 FFFFFF 000000 2F8FFF FFFFFF 000000 2C2C30 0D0D10');  // (Tilt's own graphite: THEME_TILT)
export const mapTheme = (map) => map[`th_${map.look}`] || 'standard';
function mapInk(l) {  // (a part's: the theme its map has in the look on show)
  const map = state.project?.screens.find((s) => s.layers.includes(l))?.layers.find((q) => q.type === 'gpsmap');
  const th = map ? map[`th_${l.look}`] || 'standard' : 'standard';
  const c = (MAP_THEMES.find(([k]) => k === th) || MAP_THEMES[0])[2];
  if (l.look !== 'tilt') return c;
  return th === 'standard' ? MAP_TILT_STANDARD : th === 'day' ? { ...c, ink: '#FFFFFF', dim: '#A9B1BD', carout: '#0B3F91' } : c;
}
// A look's theme: the colours set by hand for the one before it go (they are that theme's; Undo has them back)
export function setMapTheme(map, theme) {
  map[`th_${map.look}`] = theme;
  const s = state.project.screens.find((q) => q.layers.includes(map));
  for (const l of s?.layers || []) if (l.type === 'mpart' && l.look === map.look) l.color = l.color2 = '';
}
const NEARING = (c) => [['Color', c.ink], ['Close to the turn', c.near]];  // (Road: from 80 m)
// key, name, its looks (none — every one), what it has there: size (its slider's name; none — no size), max (%), drag,
// cols — its colours [label, the look's own], v — one more number [label, the look's own, from, to, unit]
export const MAP_PARTS = [
  ['map', 'Map', null, () => ({ drag: true })],
  ['car', 'Arrow', null, (k, c) => ({ size: 'Size', drag: true, cols: [['Color', c.car], ['Outline', c.carout]] })],
  ['route', 'Route', null, (k, c) => ({ size: 'Width', cols: [['Color', c.route], ['Glow', c.glow]], v: ['Glow', 100, 0, 200, '%'] })],
  ['end', 'Finish', null, (k, c) => ({ size: 'Size', cols: [['Color', c.route], ['Middle', k === 'road' ? c.route : c.ground]] })],
  ['home', 'Home mark', ['wide', 'road'], (k, c) => ({ size: 'Size', v: k === 'road' && c.north ? null : ['Edge', k !== 'road' ? 24 : ROUND ? 30 : 44, 0, 120, 'px'],  // (GTA: on the circle N rolls on)
    cols: [['Color', c.home], ['House', c.house]] })],
  ['panel', 'Panel', ['wide', 'tilt'], (k, c) => ({ drag: true, cols: k === 'tilt' ? [] : [['Color', c.panel], ['Line', c.line]],
    v: k === 'tilt' ? (ROUND ? ['Height', 244, 225, 312, 'px'] : ['Height', 196, 170, 420, 'px']) : ROUND ? ['Width', 196, 0, 400, 'px'] : ['Width', 336, 0, 640, 'px'] })],
  ['homeicon', 'Home icon', ['wide'], (k, c) => ({ size: 'Size', drag: true, cols: [['Color', c.home]] })],
  ['homedist', 'Way home', ['wide', 'road'], (k, c) => ({ size: 'Size', drag: true, cols: [['Color', c.home]] })],
  ['speed', 'Speed', ['wide', 'road'], (k, c) => ({ size: 'Size', max: k === 'wide' ? 220 : 300, drag: true, cols: [['Color', c.ink]] })],
  ['kmh', 'km/h', ['wide', 'road'], (k, c) => ({ size: 'Size', drag: true, cols: [['Color', c.dim]] })],
  ['turn', 'Turn arrow', ['wide', 'tilt', 'road'], (k, c) => ({ size: 'Size', drag: true, cols: k === 'road' ? NEARING(c) : [['Color', k === 'tilt' ? c.ink : c.route]] })],
  ['dist', 'Way to the turn', ['wide', 'tilt', 'road'], (k, c) => ({ size: 'Size', drag: true, cols: k === 'road' ? NEARING(c) : [['Color', c.ink], ...(k === 'tilt' ? [['Unit', c.ink]] : [])] })],
  ['street', 'Street', ['wide', 'tilt', 'road'], (k, c) => ({ size: 'Size', drag: true, cols: [...(k === 'tilt' || k === 'road' ? [null] : [['Plate', c.accent]]), ['Text', k === 'tilt' ? c.dim : k === 'road' ? c.street : c.sign]],
    v: ['Longest', (ROUND ? { wide: 210, tilt: 268, road: 296 } : { wide: 520, tilt: 620, road: 520 })[k], 60, ROUND ? 440 : 900, 'px'] })],
  // (the look Road's own: the white arrow on the road and the metres beside it, the dark outline round all the letters, "No GPS" / "New route")
  ['road', 'Arrow on the road', ['road'], (k, c) => ({ size: 'Size', cols: [['Color', c.arrow], ['Outline', c.arrowout]], v: ['Length', 60, 20, 160, 'px'] })],
  ['neardist', 'Metres by the arrow', ['road'], (k, c) => ({ size: 'Size', max: 250, drag: true, cols: NEARING(c) })],
  ['outline', 'Outline', ['road'], (k, c) => ({ cols: [['Color', c.out]], v: ['Thickness', 4, 1, 10, 'px'] })],
  ['note', 'Message', ['road'], (k, c) => ({ size: 'Size', drag: true, cols: [['Color', c.home], ['Plate', c.panel]] })],
];
const MAP_OWN = { dx: 0, dy: 0, scale: 1, color: '', color2: '', v: -1, hidden: false, gone: false };  // (gone: deleted from this look — the map's panel gives it back)
// How a new map stands (22 Dec 2026: the user's own arrangement in the studio, "leave it so by default") — over what
// gpsmap.h draws with nothing said; Reset brings a part back to it
const MAP_DEF = !ROUND ? { road: { car: { scale: 1.5 }, route: { scale: 1.5 } }, tilt: { car: { scale: 1.3 }, route: { scale: 1.4 } }, wide: { car: { scale: 1.4 }, route: { scale: 1.4 } } } : {  // (the 7-inch, 24 Dec 2026: as gpsmap.h has it)
  road: {
    map: { dx: 45, dy: 16 },
    car: { scale: 1.6 },
    route: { scale: 2.13, v: 0 },
    homedist: { hidden: true },
    speed: { dx: -159, dy: -208, scale: 1.43 },
    kmh: { dx: -188, dy: -192, scale: 1.33 },
    turn: { dx: -9, dy: -27, scale: 1.92 },
    dist: { dx: -9, dy: -44, scale: 0.82 },
    street: { dx: -140, dy: 359, scale: 1.28, v: 282 },
    neardist: { scale: 0.92 },
    home: { v: 10 },
  },
  tilt: {
    map: { dy: -106 },
    car: { scale: 0.98 },
    route: { scale: 1.61, v: 51 },
    panel: { dx: 15, dy: -90, v: 225 },
    turn: { dx: 37, dy: 41 },
    dist: { dx: 14, dy: 35 },
    street: { dy: 40 },
  },
};
const mapDef = (part, look) => ({ ...MAP_OWN, ...MAP_DEF[look]?.[part] });
// (a part's other looks as a new map has them: only what differs from gpsmap.h's own)
const mapDefLooks = (part, but) => Object.fromEntries(MAP_LOOKS.filter((k) => k !== but && MAP_DEF[k]?.[part]).map((k) => [k, mapDef(part, k)]));
export const mapPartOf = (l) => MAP_PARTS.find(([k]) => k === l.part) || MAP_PARTS[0];
export const mapPartHas = (l, look = l.look) => { const on = mapPartOf(l)[2]; return !on || on.includes(look); };  // (in this look it is)
export const mapPartSet = (l) => mapPartOf(l)[3](l.look, mapInk(l));
export const mapPartsGone = (s) => s.layers.filter((l) => l.type === 'mpart' && l.gone && mapPartHas(l));  // (deleted from the look on show)
export const mapPartReset = (l) => Object.assign(l, mapDef(l.part, l.look), { hidden: l.hidden, gone: l.gone });
// What the mouse and the arrow keys do not move: a kind that stands where it does; the map itself (its part Map moves it),
// the route and the marks on it (they are where they are on the map)
export const stuck = (l) => !!KINDS[l.type].fixed || l.type === 'gpsmap' || (l.type === 'mpart' && !mapPartSet(l).drag);
// The parts to their map's look: what they held is kept for the look it was for
function mapPartsLook(s, look) {
  let n = 0;
  for (const l of s.layers) {
    if (l.type !== 'mpart' || l.look === look) continue;
    const was = Object.fromEntries(Object.keys(MAP_OWN).map((k) => [k, l[k] ?? MAP_OWN[k]]));
    l.looks ??= {};
    if (Object.keys(MAP_OWN).some((k) => was[k] !== MAP_OWN[k])) l.looks[l.look] = was;
    else delete l.looks[l.look];
    Object.assign(l, MAP_OWN, l.looks[look]), l.look = look, n++;
    delete l.looks[look];
  }
  return n;
}
// What went on 22 Dec 2026 (the user's word), out of the projects that had it: six looks (such a map is a Road now, its parts
// as a new one's), their cards in the gallery (the first of them is Road's) and the shade's button Racers
// Before the themes (22 Dec 2026, later that day): a gallery with a card a look and the shade's button Roadster — now the two
// carousels (mappick.h); the colours a new map had by default — the theme's own now
const MAP_CARDS = { look: { name: 'Interface', text: 'Interface', subtitle: 'how it looks', icon: 'menu', color: '#62C2FF' },
  theme: { name: 'Theme', text: 'Theme', subtitle: 'its colours', icon: 'drop', color: '#62C2FF' } };
export const hasMapPicks = (p) => p.screens.some((s) => s.layers.some((l) => l.type === 'mappick'));
// Both pickers: their screens, their cards in gallery g at place `at` (a project full of screens — nothing)
export function addMapPicks(p, g, at = g?.layers.length) {
  if (!ROUND) {  // (the 7-inch: one screen with both, mappick_rect.h — the swipe up on the home, or a card of the gallery it has)
    if (p.screens.length + 1 > MAX_SCREENS) return 0;
    const h = p.screens[0], ids = new Set(p.screens.map((s) => s.id));
    let id = 'mappick';
    for (let k = 2; ids.has(id); k++) id = `mappick${k}`;
    const s = { id, name: 'Map look', x: h.x, y: h.y + TH + GAP, layers: [] };
    while (p.screens.some((q) => Math.abs(q.x - s.x) < TW && Math.abs(q.y - s.y) < TH)) s.x += TW + GAP;
    s.layers.push(newLayer('mappick', { pick: 'both' }, s)), p.screens.push(s);
    if (g) g.layers.splice(at, 0, Object.assign(newLayer('card', null, g), MAP_CARDS.look, { tap: { to: id, fx: 'a16' } }));
    else p.main = id;
    return 1;
  }
  if (p.screens.length + 2 > MAX_SCREENS) return 0;
  const cards = [];
  for (const [i, pick] of ['look', 'theme'].entries()) {
    const d = MAP_CARDS[pick], ids = new Set(p.screens.map((s) => s.id));
    let id = `map${pick}`;
    for (let k = 2; ids.has(id); k++) id = `map${pick}${k}`;
    const s = { id, name: d.name, x: g.x + (i + 1) * (TW + GAP), y: g.y, layers: [] };
    while (p.screens.some((q) => Math.abs(q.x - s.x) < TW && Math.abs(q.y - s.y) < TH)) s.y -= TH + GAP;
    s.layers.push(newLayer('mappick', { pick }, s)), p.screens.push(s);
    const card = newLayer('card', null, { ...g, layers: [...g.layers, ...cards] });
    cards.push(Object.assign(card, d, { tap: { to: id, fx: 'a16' } }));
  }
  g.layers.splice(at, 0, ...cards);
  return 1;
}
export function mapGone(p) {
  let n = 0;
  for (const s of p.screens) {
    for (const l of s.layers) {
      if (l.type === 'gpsmap' && !MAP_LOOKS.includes(l.look)) l.look = 'road', n++;
      if (l.type === 'mpart') {
        const old = Object.keys(l.looks || {}).filter((k) => !MAP_LOOKS.includes(k));
        for (const k of old) delete l.looks[k], n++;
        if (!MAP_LOOKS.includes(l.look)) {
          const looks = { ...mapDefLooks(l.part), ...l.looks };
          Object.assign(l, MAP_OWN, looks.road), l.look = 'road', delete looks.road, l.looks = looks, n++;
        }
      }
      if (l.type === 'shade' && l.items?.some((q) => q.tap === 'racers')) {
        for (const q of l.items.filter((v) => v.tap === 'racers')) {  // (its row closes up around the middle it had)
          const row = l.items.filter((v) => v.y === q.y && v.h === q.h), mid = (r) => (Math.min(...r.map((v) => v.x)) + Math.max(...r.map((v) => v.x + v.w))) / 2;
          const rest = row.filter((v) => v !== q), by = rest.length ? Math.round(mid(row) - mid(rest)) : 0;
          if (rest.length === 1) rest[0].x += by;
        }
        l.items = l.items.filter((q) => q.tap !== 'racers'), n++;
      }
    }
  }
  const g = p.screens.find((s) => s.layers.some((l) => l.maplook));
  let before = !!g;
  for (const s of p.screens)
    for (const l of s.layers) {
      if (l.type === 'gpsmap' && !MAP_ZOOMS.some(([z]) => z === l.zoom)) l.zoom = 'near', n++;  // (five zooms till 23 Dec 2026)
      if (l.type === 'gpsmap' && !('th_road' in l)) l.th_road = l.th_wide = 'neon', l.th_tilt = 'standard', before = true, n++;
      const q = l.type === 'shade' && l.items?.find((v) => v.tap === 'mapth');
      if (q) {  // (its row closes up around the middle it had)
        const row = l.items.filter((v) => v !== q && v.y === q.y && v.h === q.h);
        l.items = l.items.filter((v) => v !== q), before = true, n++;
        if (row.length === 1) row[0].x = Math.round((Math.min(q.x, row[0].x) + Math.max(q.x + q.w, row[0].x + row[0].w)) / 2 - row[0].w / 2);
        if (!row.length) for (const v of l.items) if (v.y > q.y) v.y -= q.h + 10;  // (alone in its row: those below come up)
      }
    }
  if (before)
    for (const l of p.screens.flatMap((s) => s.layers)) {
      const q = l.type !== 'mpart' ? null : l.look === 'road' ? l : l.looks?.road, was = { car: '#262626', end: '#A6FF3D', home: '#291400' }[l.part];
      if (q && was && q.color2 === was) q.color2 = '', n++;
    }
  if (g) {
    const at = g.layers.findIndex((l) => l.maplook), title = g.layers.find((l) => l.type === 'title');
    g.layers = g.layers.filter((l) => !l.maplook), n++;
    if (title?.text === 'Map look') title.text = 'Map';
    if (g.name === 'Map look') g.name = 'Map';
    if (!hasMapPicks(p)) addMapPicks(p, g, at);
  }
  return n;
}
// Every map has its parts (right after it, in MAP_PARTS' order), at its look; no map — no parts. How many screens changed
export function mapParts(p) {
  let n = mapGone(p);
  for (const s of p.screens) {
    const map = s.layers.find((l) => l.type === 'gpsmap'), mine = s.layers.filter((l) => l.type === 'mpart');
    if (!map) {
      if (mine.length) s.layers = s.layers.filter((l) => l.type !== 'mpart'), n++;
      continue;
    }
    // (a part there is no more — Road's street band, second turn, dark bands and shades, Cells' dividers and clock, 22 Dec 2026)
    const old = mine.filter((q) => !MAP_PARTS.some(([part]) => part === q.part));
    if (old.length) s.layers = s.layers.filter((q) => !old.includes(q)), n++;
    const tmp = { id: '', layers: [...s.layers] }, add = [];
    for (const [part, name] of MAP_PARTS) {
      if (mine.some((q) => q.part === part)) continue;
      const q = newLayer('mpart', { part, name, ...mapDef(part, map.look), look: map.look, looks: mapDefLooks(part, map.look) }, tmp);
      tmp.layers.push(q), add.push(q);
    }
    if (add.length && s.layers.length + add.length <= 32) {  // (studio.py MAX_LAYERS: a full screen — the map as it is)
      const last = s.layers.reduce((at, q, i) => (q.type === 'mpart' ? i : at), s.layers.indexOf(map));
      s.layers.splice(last + 1, 0, ...add), n++;
      // (what lies behind the others stands behind them in the list too: a click takes the letters)
      const put = (part, by, after) => {
        const q = add.find((v) => v.part === part);
        if (!q || !s.layers.some((v) => v.type === 'mpart' && v.part === by)) return;
        s.layers.splice(s.layers.indexOf(q), 1);
        s.layers.splice(s.layers.findIndex((v) => v.type === 'mpart' && v.part === by) + after, 0, q);
      };
      put('outline', 'map', 1), put('road', 'car', 0);
    }
    n += mapPartsLook(s, map.look) ? 1 : 0;
  }
  return n;
}
// What the parts of screen s say, for the map's own layer (gpsmap.h set_parts; studio.py map_parts writes the same for the
// board): only what differs from the look. font(part, look, scale, n) — the number of its letters' font at that size
const MAP_FONTS = { homedist: 1, speed: 1, kmh: 1, dist: 1, street: 1, neardist: 1, note: 1 };
export function mapPartsText(s, font) {
  let t = '';
  const col = (c) => (c ? parseInt(c.slice(1), 16) : -1);
  for (const l of s.layers.filter((q) => q.type === 'mpart'))
    MAP_LOOKS.forEach((look, li) => {
      const q = look === l.look ? l : l.looks?.[look];
      if (!q || !mapPartHas(l, look) || Object.keys(MAP_OWN).every((k) => (q[k] ?? MAP_OWN[k]) === MAP_OWN[k])) return;
      const k = q.scale ?? 1, two = (l.part === 'dist' && look !== 'wide') || l.part === 'neardist' || (l.part === 'street' && look === 'road');
      const f = (n) => (MAP_FONTS[l.part] && Math.abs(k - 1) >= 0.005 && (!n || two) ? font(l.part, look, k, n) : -1);
      t += [MAP_PARTS.findIndex(([p]) => p === l.part), li, Math.round(q.dx), Math.round(q.dy), Math.round(k * 100), col(q.color), col(q.color2), Math.round(q.v ?? -1), q.hidden || q.gone ? 0 : 1, f(0), f(1)].join() + ';';
    });
  return t;
}
export const LOOK = ['size', 'weight', 'width', 'scale', 'spacing', 'radius', 'color', 'color2', 'color3', 'goal', 'count', 'twinkle', 'meteors', 'angle', 'sparkles', 'rainbow', 'pill', 'what', 'format', 'gap', 'look', 'span', 'span2', 'sides', 'size2', 'lines', 'clock',
  'pm_focus', 'pm_short', 'pm_long', 'pm_after', 'pm_sound', 'pm_auto',
  'picture', 'weather', 'flight', 'palette', 'life', 'speed', 'density', 'replay', 'lang',  // (Dot morph's)
  'face', 'bg', 'pairing', 'parts', 'refill', 'ease_in', 'ease_out', 'dots', 'part', 'pfont', 'pdot', 'pfill', 'pbig', 'wview', 'wsky', 'plook', 'ptop', 'avar', 'atext', 'avoice', 'aqsize', 'aasize',
  'tempo',  // (Liquid and Focus')
  'pick', 'zoom', 'pace', 'th_road', 'th_tilt', 'th_wide',  // (the GPS map's)
  'sw', 'sh', 'ri', 'ro',  // (Timer's parts: their stretch and corners)
  'tk_qsize', 'tk_asize', 'tk_tsize', 'tk_qside', 'tk_left', 'tk_right', 'tk_top', 'tk_bottom', 'tk_edge', 'tk_gap'];  // (the Agent's)  // (Dot flow's; speed — Dot morph's too)  // what a layer copies from its kind (Pomodoro's settings too)
export const TEXTS = ['text', 'subtitle', 'icon'];  // and its text (a new layer only: "HaloWatch look" keeps it)
// The gallery: a screen with any of these is a list, in the order of its layers (gallery.h); a tap on these opens
export const LISTED = new Set(['title', 'card', 'devcard']);
export const TAPS = new Set(['card', 'edge', 'devcard']);
// The cards' icons: Font Awesome (studio.py: ICONS — the same list); the first five — HaloWatch's cards'
export const ICONS = {
  chevron: 0xF054, bell: 0xF0F3, music: 0xF001, sun: 0xF185, gear: 0xF013, heart: 0xF004, moon: 0xF186, gauge: 0xF624,
  clock: 0xF017, calendar: 0xF073, envelope: 0xF0E0, phone: 0xF095, wifi: 0xF1EB, location: 0xF3C5, user: 0xF007,
  house: 0xF015, search: 0xF002, play: 0xF04B, radio: 0xF8D7, chart: 0xF201, pulse: 0xF21E, battery: 0xF240, bolt: 0xF0E7,
  volume: 0xF028, contrast: 0xF042, gamepad: 0xF11B, camera: 0xF030, coffee: 0xF0F4, run: 0xF70C, snow: 0xF2DC,
  drop: 0xF043, cloud: 0xF0C2, fire: 0xF06D, star: 0xF005, bulb: 0xF0EB, car: 0xF1B9, plane: 0xF072, stopwatch: 0xF2F2,
  image: 0xF03E, chat: 0xF086, wrench: 0xF0AD, lock: 0xF023, menu: 0xF0C9, tv: 0xF26C, mic: 0xF130,
  chip: 0xF2DB, memory: 0xF538, thermo: 0xF2C9, download: 0xF019, palette: 0xF53F,
};
// The Android 16 transition (lib/Halo: halo_nav_open) — a card's link
export const A16 = { name: 'Push', sub: 'as on HaloWatch: the screen comes in from the right growing from 0.8, the gallery shrinks to 0.85, moves left and dims' };
// Paged: on a screen with any of these the screen pages sideways through its cities (one a page), as HaloWatch's Weather
export const PAGED = new Set(['city', 'wxicon', 'wxtemp', 'wxhilo', 'hourly', 'feels']);
// HaloWatch's watch face: its parts bottom to top, as studio.py's default project has them
export const FACE_SCREEN = ['date', 'clock', 'weather'];
// HaloWatch's Weather screen: its parts bottom to top, as weather.h draws them
export const WEATHER_SCREEN = ['arc', 'city', 'wxicon', 'wxtemp', 'wxhilo', 'hourly', 'feels', 'dots'].filter((t) => allowed('layers', t));
// A new gallery: the title, one card, the button at the bottom edge and the clock along the top edge (bottom to top,
// as HaloWatch's menu_draw draws them); more cards — the apps' (App: each adds its card)
export const GALLERY_SCREEN = ROUND ? ['title', 'card', 'edge', 'arc'] : ['title', 'card', 'scroll', 'arc'];
// lib/Halo's transitions for a screen opened over the face (halo_nav_face_open); HaloWatch's pill — Fade
export const FX = {
  fade: { name: 'Fade', index: 1, sub: 'as on HaloWatch: the face fades out, the screen grows from 0.92 and fades in' },
  zoom: { name: 'Zoom', index: 0, sub: 'the screen grows out of the element' },
  slide: { name: 'Slide', index: 2, sub: 'everything moves up: the screen comes from below' },
};
// The Functions, as power.h has them by default (studio.py: FUNCTIONS — the same)
export const FUNCTIONS = {
  // (a new project: Always On and the buttons off — switched on when wanted; the burn-in shift on with Always On)
  aod: { name: 'Always On', on: false, idle: 15, bright: 24, tap: true, raise: true, btn: true, home: false, shift: true, palm: true, still: 5, dock: false, dockcolor: '#FF453A', dockbright: 60 },  // + how it wakes, on the face or not; a palm over the screen
  boot: { name: 'BOOT button', on: false, act: 'off' },
  pwr: { name: 'PWR button', on: false, act: 'lock' },
  wifi: { name: 'Wi-Fi', on: false },      // the time from the internet; the network — kept by studio.py, not here (wifi.js)
  bt: { name: 'Bluetooth', on: false },    // the watch shows itself over Bluetooth (bt.h)
  // The passport's "wxble". "client" — a watch (the 2.06): System → App, the PopkaWatch app on the iPhone brings the
  // weather, its cities and the time over Bluetooth and takes the battery and the steps (wxble.h); every > 0 — visits
  // by time too (the firmware's own 15 min worn / 1 h dark), 0 — only when woken. "station" — the C6: System → Weather
  wx: { name: 'Weather', on: false, every: 15, beacon: 0 },  // beacon — Presence (the passport's "beacon": the 2.06)
  // A room's receiver (the passport's "receiver": the 4B; receiver.h): hears the watch's beacon — who is home
  rx: { name: 'Receiver', on: false, room: 'living' },
  // Theme (theme.h; the passport's functions list: the 2.06): the whole interface in one colour at its brightness (%);
  // a schedule — from / to in minutes of the day, the days a bit each (bit 0 — Sunday)
  theme: { name: 'Theme', on: false, color: '#FF453A', bright: 100, sched: false, from: 1080, to: 360, days: 127 },
  // Language (lang.h, 14 Dec 2026): the words on the board's screen — on: Russian, off: English; a layer's own
  // Language (its "words": 'en' / 'ru') wins for its words
  lang: { name: 'Language', on: false },
};
// The words' language as the firmware takes it (lang.h; studio.py lang_bits — the same): a bit a kind of layer — its
// words in Russian (any of its layers in Russian: its own Language, else the project's), bit 127 — the project's own
// (the words of no layer); the parts' words are their app's. -> 32 hex digits
export const WORDS_OWNER = { tpart: 'timer', vpart: 'vacuum', fpart: 'flow', kpart: 'talk', mpart: 'gpsmap' };
// Kinds that spoke Russian before Language came (Liquid / Focus): Russian unless their layer says EN
export const RU_FIRST = new Set(['shift']);
export function langBits(project) {
  const ru = !!project.functions?.lang?.on, bits = new Uint8Array(16), set = (k) => { bits[k >> 3] |= 1 << (k & 7); };
  const seen = new Map();
  for (const s of project.screens || []) for (const l of s.layers || []) {
    const kind = WORDS_OWNER[l.type] || l.type, own = l.words === 'ru' || (l.words !== 'en' && (ru || RU_FIRST.has(kind)));
    if (KIND_INDEX[kind] !== undefined) seen.set(kind, (seen.get(kind) || false) || own);
  }
  for (const [kind, k] of Object.entries(KIND_INDEX)) if (seen.has(kind) ? seen.get(kind) : ru) set(k);
  if (ru) set(127);
  return [...bits].map((b) => b.toString(16).padStart(2, '0')).join('');
}
// The time (studio.py: ZONES, TIME): the zone the board keeps (iana — for the page's copies of the board) and 12 or
// 24 hours. From Wi-Fi (the Wi-Fi function on) or from the computer (over USB after Flash)
export const ZONES = [
  ['Auto', 'AUTO'], ['New York', 'America/New_York'], ['Chicago', 'America/Chicago'], ['Denver', 'America/Denver'],
  ['Los Angeles', 'America/Los_Angeles'], ['London', 'Europe/London'], ['Paris', 'Europe/Paris'],
  ['Berlin', 'Europe/Berlin'], ['Warsaw', 'Europe/Warsaw'], ['Kyiv', 'Europe/Kyiv'],
  ['Moscow', 'Europe/Moscow'], ['Istanbul', 'Europe/Istanbul'], ['Dubai', 'Asia/Dubai'],
  ['Almaty', 'Asia/Almaty'], ['Bangkok', 'Asia/Bangkok'], ['Singapore', 'Asia/Singapore'],
  ['Tokyo', 'Asia/Tokyo'], ['Sydney', 'Australia/Sydney'], ['UTC', 'UTC'],
];
export const TIME = { zone: 'Auto', h24: false };
// The project's swipes (project.swipe; idea and first code — dimonmontana, PR #4), on every board: 'up' (none — as before)
// — the gallery by a swipe up on the home screen, back down from the top edge; 'side' — by a swipe to the left anywhere
// on it, back to the right from the left edge (as every screen's back), and a screen opened by a tap on the home screen
// closes that way too (lib/Halo's halo_nav_side). The firmware gets it from layers.h (MAIN_SIDE): a Load, not Live
export const SWIPES = [['up', 'Up'], ['side', 'Left']];
// A gallery screen's look on the rectangular watch (studio.py GAL_LOOKS — the same names, in the same order: its cards'
// p3; none — 4, the way's own; gallery_wide.h): offered where the board's way's passport says "gallooks" — true: these,
// Bento the default; a list: those, the first the default ("list" — the pills held tall)
export const GAL_LOOKS = [['bento', 'Bento'], ['drum', 'Drum'], ['letters', 'Drum Letters'], ['clock', 'Drum Clock']];
export const GAL_LOOK_NAMES = { list: 'List', ...Object.fromEntries(GAL_LOOKS) };
export const galLooks = (gl) => (Array.isArray(gl) ? gl.filter((k) => GAL_LOOK_NAMES[k]).map((k) => [k, GAL_LOOK_NAMES[k]]) : GAL_LOOKS);
export const galLook = (s) => { const i = GAL_LOOKS.findIndex(([k]) => k === s?.look); return i < 0 ? GAL_LOOKS.length : i; };
// The Weather screen's look on the watch held wide (studio.py WX_SCREEN_LOOKS — the same order: its paged layers' p3;
// wxscreen_rect.h RW_LOOKS): the screen's "wlook" (none — the pill). A picture each in the panel (panels.js lookList)
export const WX_LOOKS = [['pill', 'Pill', 'Hours in a pill at the right'], ['curve', 'Curve', 'The next eight hours as a line'], ['row', 'Row', 'Five hours along the bottom']];
export const wxLook = (s) => Math.max(0, WX_LOOKS.findIndex(([k]) => k === s?.wlook));
export const swipeOf = () => (state.project?.swipe === 'side' ? 'side' : 'up');
export const swipeSide = () => (swipeOf() === 'side' ? 1 : 0);
export const swipeWords = () => (swipeOf() === 'side' ? 'a swipe to the left' : 'a swipe up');
export function setSwipe(v) {
  change((p) => { p.swipe = v === 'side' ? 'side' : 'up'; }, { structure: true });
}
export const timeOf = () => ({ ...TIME, ...(state.project.time || {}) });
export function setTime(values) {
  change((p) => { p.time = { ...timeOf(), ...values }; }, { structure: true });
}
// How far the picked zone is ahead of this computer's, s (the page's copies show the board's wall clock). Worked out once
// a minute for a zone (every copy asks on every change of the project: Intl is slow)
const shifts = new Map(), zoneFormats = new Map();
export function zoneShift(name) {
  const minute = Math.floor(Date.now() / 60000), hit = shifts.get(name);
  if (hit && hit[0] === minute) return hit[1];
  const v = zoneShiftNow(name);
  shifts.set(name, [minute, v]);
  return v;
}
function zoneShiftNow(name) {
  const entry = ZONES.find(([n]) => n === name) || ZONES[0];
  if (!entry || entry[0] === 'Auto' || entry[1] === 'AUTO') return 0;
  const iana = entry[1], now = new Date();
  try {
    if (!zoneFormats.has(iana)) zoneFormats.set(iana, new Intl.DateTimeFormat('en-US', {
      timeZone: iana, hourCycle: 'h23', year: 'numeric', month: 'numeric', day: 'numeric', hour: 'numeric', minute: 'numeric',
    }));
    const parts = zoneFormats.get(iana).formatToParts(now);
    const g = (k) => +parts.find((q) => q.type === k).value;
    const zone = (Date.UTC(g('year'), g('month') - 1, g('day'), g('hour'), g('minute')) - Math.floor(now / 60000) * 60000) / 1000;
    return Math.round((zone + now.getTimezoneOffset() * 60) / 60) * 60;
  } catch (e) {
    return 0;
  }
}
// A function's settings: the project's, the missing ones from FUNCTIONS
// (Always On's brightness: the board's own Normal, if its passport has one — "aod_bright")
export const fnOf = (id) => ({ ...FUNCTIONS[id], ...(id === 'aod' && BOARD.aod_bright ? { bright: BOARD.aod_bright } : {}),
  ...(state.project.functions?.[id] || {}) });
// Wi-Fi and Bluetooth: one at a time — the board's internal memory has room for one of them next to the panel's
// buffers (Bluetooth keeps ~71 KB, Wi-Fi needs ~65 KB to start; 103 KB free): one on — the other off
const ALONE = { wifi: 'bt', bt: 'wifi' };
export function setFn(id, values, opts) {
  change((p) => {
    p.functions ??= {}, p.functions[id] = { ...p.functions[id], ...values };
    // (one at a time — but a board whose radio takes both: its passport's "coex", the C6 — Wi-Fi in, Bluetooth out)
    if (values.on && ALONE[id] && !BOARD.coex) p.functions[ALONE[id]] = { ...p.functions[ALONE[id]], on: false };
  }, opts);
}

export const GAP = 260;   // between screens on the map
export let PAGES = 1;                 // the pages of a screen with the Weather screen's parts: one a city (emit keeps it)
export const PAGE_STEP = TW + GAP;  // on the map its pages stand in a row, as far apart as screens
export const STEP_PAGES = ['Today', 'This week'];  // the Steps screen's pages (stepscreen.h)
export const MAX_SCREENS = 24;        // a project's screens, the watch faces of the deck apart (screensLeft)
export const MAX_FACES = 24;          // … and these (studio.py, engine/studio_api.h: room for both, 48)
export const screensLeft = () => MAX_SCREENS - screens().filter((s) => !s.wf).length;
// A screen that pages sideways: the Weather screen (a city a page) or the Steps screen (today, the week)
export const weatherPaged = (s) => !!s && s.layers.some((l) => PAGED.has(l.type));
export const STEPS_PARTS = new Set(['stnum', 'stcap', 'stfoot', 'stchart']);  // the Steps screen's (stepscreen.h)
export const STEPS_SCREEN = ['stchart', 'stnum', 'stcap', 'stfoot', 'dots', 'arc'];  // a new one, bottom to top
export const stepsPaged = (s) => !!s && s.layers.some((l) => STEPS_PARTS.has(l.type));
export const vacuumPaged = (s) => !!s && s.layers.some((l) => l.type === 'vacuum' && l.look === 'pages' && !l.hidden);  // (vacuum.h: its own pager)
// The Agent's screen (talk.h): three pages, each a still moment of the talk — the question heard, the agent thinking,
// the answer given (talk.h tk_pose)
export const TALK_PAGES = ['Question', 'Thinking', 'Answer'];
// Its parts (talk.h TKP_*, studio.py TALK_KPARTS — the same order): key, name, its pages, what it is (glow — sized;
// text — its size is the Agent's font: the Agent layer's field), its colors
export const TALK_KPARTS = [
  ['light', 'Light', [0, 1, 2], 'glow', [['Color', '#5AD2FF']]],
  ['question', 'Question', [0], 'text', [['Text', '#FFF8EE']]],
  ['topq', 'Question at the top', [1, 2], 'text', [['Text', '#9B9EA7']]],
  ['spot', 'Thinking spot', [1], 'glow', [['Color', '#6ED7FF']]],
  ['answer', 'Answer', [2], 'text', [['Text', '#FFF8EE'], ['New letter', '#6ED7FF']]],
];
export const kpartOf = (l) => TALK_KPARTS.find(([k]) => k === l.part) || TALK_KPARTS[0];
export const kpartPage = (l, now) => { const pg = kpartOf(l)[2]; return pg.includes(now) ? now : pg[0]; };
export const kpartNumber = (l) => Math.max(0, TALK_KPARTS.findIndex(([k]) => k === l.part)) + (l.hidden ? 256 : 0);
export const kpartColors = (part) => { const cols = (TALK_KPARTS.find(([k]) => k === part) || TALK_KPARTS[0])[4]; return { color: cols[0][1], color2: cols[1] ? cols[1][1] : '#000000' }; };
// The Agent's screen s gets every part it lacks, after the Agent's layer (in TALK_KPARTS' order), each at its place
export function setTalkParts(s) {
  const tmp = { id: '', layers: [...s.layers] }, add = [];
  for (const [part, name] of TALK_KPARTS) {
    if (s.layers.some((q) => q.type === 'kpart' && q.part === part)) continue;
    const q = newLayer('kpart', { part, name, scale: 1, ...kpartColors(part) }, tmp);
    tmp.layers.push(q), add.push(q);
  }
  const last = s.layers.reduce((at, q, i) => (q.type === 'kpart' || q.type === 'talk' ? i : at), -1);
  s.layers.splice(last + 1, 0, ...add);
  return add.length;
}
export const talkPaged = (s) => !!s && s.layers.some((l) => l.type === 'talk');
export const timerPaged = (s) => !!s && s.layers.some((l) => l.type === 'timer' && !l.hidden);  // (timer.h: its screens, TIMER_PAGES)
export const paged = (s) => weatherPaged(s) || stepsPaged(s) || vacuumPaged(s) || talkPaged(s) || timerPaged(s);
export const pagesOf = (s) => (weatherPaged(s) ? PAGES : stepsPaged(s) ? STEP_PAGES.length : vacuumPaged(s) ? VACUUM_PAGES.length : talkPaged(s) ? TALK_PAGES.length : timerPaged(s) ? TIMER_PAGES.length : 1);
export const pageName = (s, k) => (weatherPaged(s) ? citiesOf()[k]?.name : stepsPaged(s) ? STEP_PAGES[k] : vacuumPaged(s) ? VACUUM_PAGES[vacuumOrder(s)[k]] : talkPaged(s) ? TALK_PAGES[k] : timerPaged(s) ? TIMER_PAGES[k] : '') || `Page ${k + 1}`;
// talk.h's own margins and top size at this screen's size (TK_K, TK_KH: the 2.06 wide's mockup, 502 × 410, in proportion)
export function talkDefault(key) {
  // (a round screen: the text follows the glass — talk.h TK_FIT; the user's numbers of 21 Dec 2026, round-agent-fit.html layout 8)
  if (ROUND) return { tk_tsize: 18, tk_top: 23, tk_bottom: 85, tk_edge: 10, tk_gap: 30, tk_qside: 0, tk_left: 0, tk_right: 0 }[key];
  const K = TW / 502, KH = TH / 410, left = TW / 2 - 195 * K;
  return { tk_tsize: 20, tk_qside: (TW - 400 * K) / 2, tk_left: left, tk_right: TW - left - 392 * K, tk_top: 30 * KH, tk_bottom: 88 * KH }[key];
}
export const talkValue = (l, key) => (l[key] ?? -1) >= 0 ? l[key] : Math.round(talkDefault(key));
// Its numbers to the engine (studio.py layer_numbers "talk"; talk.h TkCfg)
export const talkNumbers = (l) => {
  const v = (key) => l[key] ?? -1;
  return { dx: v('tk_top'), dy: v('tk_bottom'), k: v('tk_tsize'), p: v('tk_qside'), p2: v('tk_left'), p3: v('tk_right'), c: v('tk_edge') + 1, c2: v('tk_gap') + 1, c3: 0, sp: 0 };
};
// A screen of its own for the Agent, beside the home (its layer: the one given, or a new one)
export function newTalkScreen(layer = null, p = state.project) {
  const home = p.screens[0], [x, y] = freeSpot(home, p.screens);
  const s = { id: nextId('agent'), name: 'Agent', x, y, layers: [] };
  s.layers.push(layer || newLayer('talk', ROUND ? { tk_qsize: 29, tk_asize: 24 } : null, s));
  setTalkParts(s);
  return s;
}
export const span = (s) => (paged(s) ? TW + (pagesOf(s) - 1) * PAGE_STEP : TW);  // how wide a screen is on the map

// sel: {type: 'layer' | 'screen' | 'link' | 'main' | 'fn', id} — a layer, a screen, a link (by its layer), the swipe up
// to the gallery, a function (its key in FUNCTIONS); screen — the screen the Layers panel and the Elements work on
// page — the active screen's page picked (a screen with the Weather screen's parts: its city; Edit and Try show it)
// A copy of a ready project from the YouTube tab ("from": "youtube/<id>", studio.py youtube_use): what is in it can be
// moved, changed and removed, nothing new added — the build checked on the real board (start.js: ytPage)
export const fromYoutube = () => /^youtube\//.test(state.project?.from || '');
// What such a copy can add (12 Dec 2026, the user's word): only what the ready project itself has — its layers, screens
// and functions (panels.js: fits, sysRows), so a viewer can bring back what they removed, never something new. The ready
// project as it is in studio/youtube/<id>/ (studio.py /api/youtube/project), read with the copy; null — not a copy
export const yt = { kit: null };
async function fetchKit(p) {
  yt.kit = null;
  if (!/^youtube\//.test(p.from || '')) return;
  try {
    const r = await fetch(`/api/youtube/project?p=${encodeURIComponent(p.from.slice(8))}`, { cache: 'no-store' });
    if (!r.ok) return;
    const k = await r.json();
    setApart(k), dropPlaceholders(k), splitSteps(k), headFirst(k), radioParts(k), flowParts(k), vacuumParts(k), timerParts(k), talkScreen(k), talkParts(k), mapParts(k), deckRules(k);
    yt.kit = k;
  } catch (e) { /* no kit: the palette stays as it was without one (nothing offered) */ }
}
export const state = { pid: 'main', project: null, rev: 0, sel: null, screen: 'face', page: 0, mode: 'edit', view: { x: 0, y: 0, z: 1 } };

const listeners = new Set();
export function on(fn) {
  listeners.add(fn);
}
// what: 'project' (something changed), 'structure' (screens or layers added, removed, reordered, renamed), 'select',
// 'screen' (another active screen), 'mode', 'view'
export function emit(what) {
  if (state.project) PAGES = citiesOf().length;
  if (state.pid && (what === 'screen' || what === 'select')) {
    try {
      localStorage.setItem('popka.ui.' + state.pid, JSON.stringify({ screen: state.screen, page: state.page, sel: state.sel }));
    } catch (e) { /* no storage */ }
  }
  for (const fn of listeners) {  // (one that fails doesn't take the others with it)
    try { fn(what); } catch (e) { console.error(e); }
  }
}

// ---------- The weather: the cities — the Weather screen's pages, one each (the first is the face's pill too) — and
// °C or °F (studio.py: clean_weather, CITY, WX_MAX). The numbers: Open-Meteo through studio.py, the same the board asks
// for itself over Wi-Fi ----------
export const WX_MAX = 6;
export const CITY = { name: 'New York', where: 'New York, United States', lat: 40.71427, lon: -74.00597 };
export const citiesOf = () => (state.project?.weather?.cities?.length ? state.project.weather.cities : [CITY]);
export const unitsOf = () => (state.project?.weather?.units === 'F' ? 'F' : 'C');
export function setWeather(fn) {
  change((p) => {
    const w = { cities: citiesOf().map((c) => ({ ...c })), units: unitsOf() };
    fn(w);
    p.weather = w;
  }, { structure: true });
  if (state.page > citiesOf().length - 1) state.page = citiesOf().length - 1, emit('select');
}
// City `from` to place `to` (the order of the pages): the page on show follows its city
export function moveCity(from, to) {
  const n = citiesOf().length;
  to = Math.max(0, Math.min(n - 1, to));
  if (from === to || from < 0 || from >= n) return;
  const page = state.page;
  setWeather((w) => { const [c] = w.cities.splice(from, 1); w.cities.splice(to, 0, c); });
  const np = page === from ? to : from < page && to >= page ? page - 1 : from > page && to <= page ? page + 1 : page;
  if (np === state.page) return;
  state.page = np;
  if (state.sel?.type === 'screen' && state.sel.page !== undefined) state.sel = { ...state.sel, page: np };
  emit('select');
}
// What the cities' weather is (studio.py /api/weather — cached there for 10 minutes): asked again when the cities or the
// units change, and every 10 minutes; emit('weather') when it comes
export const weather = { key: '', data: null, at: 0 };
const weatherKey = () => JSON.stringify([unitsOf(), citiesOf().map((c) => [c.lat, c.lon])]);
export async function refreshWeather(force = false) {
  const key = weatherKey();
  if (!force && key === weather.key && Date.now() - weather.at < 600000) return;
  weather.key = key, weather.at = Date.now();
  try {
    const r = await fetch('/api/weather', { method: 'POST', body: JSON.stringify({ cities: citiesOf(), units: unitsOf() }) });
    const d = await r.json();
    if (key === weather.key) weather.data = r.ok ? d.data : null, emit('weather');
  } catch (e) {
    weather.at = 0;  // (no studio.py or no internet: again with the next change)
  }
}
// The numbers for city k, if they are the current cities' ({} — not yet)
export const weatherOf = (k) => (weather.key === weatherKey() && weather.data?.[k]) || {};

export const screens = () => state.project.screens;
export const home = () => screens()[0];
export const screenById = (id) => screens().find((s) => s.id === id) || null;
export const activeScreen = () => screenById(state.screen) || home();
export const layers = () => activeScreen().layers;
export const screenOf = (layerId) => screens().find((s) => s.layers.some((l) => l.id === layerId)) || null;
export const layerById = (id) => {
  for (const s of screens()) for (const l of s.layers) if (l.id === id) return l;
  return null;
};
export const selected = () => (state.sel && state.sel.type === 'layer' ? layerById(state.sel.id) : null);
// The gallery: the screen a swipe up on the face opens (null — none)
export const mainScreen = () => {
  const s = screenById(state.project.main);
  return s && s !== home() ? s : null;
};

// A layer that can open a screen: on the watch face (any of its layers: halo_nav_face_open — on a face of the deck too: it
// is the home when it is on) or a card or the button of the gallery on any screen (halo_nav_open)
export const canLink = (l, s = screenOf(l.id)) => s === home() || s.wf ? !KINDS[l.type].fixed && l.type !== 'mpart' : TAPS.has(l.type) || RADIO_LINKED.has(l.type);
// Which screens it can open: not the face (nor one of the deck), not the gallery, not its own
export const targetsFor = (l) => {
  const s = screenOf(l.id);
  return screens().filter((q) => q !== home() && !q.wf && q !== mainScreen() && q !== s);
};
// Links: visible layers that open a screen — {layer, from, to, fx}; fx 'a16' — from the gallery's card or button
export function links() {
  const out = [];
  for (const s of screens()) {
    for (const l of s.layers) {
      const to = l.tap && screenById(l.tap.to);
      if (!to || l.hidden || !canLink(l, s) || !targetsFor(l).includes(to)) continue;
      out.push({ layer: l, from: s, to, fx: s === home() || s.wf ? l.tap.fx : 'a16' });
    }
  }
  return out;
}
// How the board gets to screen t from the face: [] — it is the face; steps — {main: true} (a swipe up: the gallery)
// or {from, layer} (a tap on that layer of that screen: over the face, or onto the gallery's stack — up to 4 deep, as
// lib/Halo's); null — nothing opens it. A screen a face's layer opens — over the face, the shortest way. A face of the
// deck — the way to the deck, then it there
export function wayTo(t) {
  if (t === home()) return [];
  if (t.wf) {
    const deck = deckScreen(), way = deck && wayTo(deck);
    return way && [...way, { from: deck, face: t }];
  }
  const all = links(), face = all.find((k) => k.from === home() && k.to === t);
  if (face) return [{ from: home(), layer: face.layer }];
  const m = mainScreen();
  if (!m) return null;
  let paths = [[m, [{ main: true }]]];
  for (let depth = 0; depth <= 4 && paths.length; depth++) {
    const next = [];
    for (const [s, steps] of paths) {
      if (s === t) return steps;
      for (const k of all) {
        if (k.from !== s || steps.some((q) => q.to === k.to) || k.to === m) continue;
        next.push([k.to, [...steps, { from: s, layer: k.layer, to: k.to }]]);
      }
    }
    paths = next;
  }
  return null;
}

// Screens one can get to: what a link opens, and the gallery
export const linkedScreens = () => [...new Set([...links().map((k) => k.to), ...(mainScreen() ? [mainScreen()] : [])])];

// A screen's list: its shown titles and cards, top to bottom (the order of its layers: gallery.h)
export const listed = (s) => s.layers.filter((l) => LISTED.has(l.type) && !l.hidden);

// The gallery's head: its first title stands above all its cards (HaloWatch's list — the title, then the cards):
// nothing goes above it. The lowest place of the list (0 — the top) item l — or a new one of this type — may take:
// the head itself — 0 (it stays there), a card or another title — under the head
export function listMin(s, l, type = l?.type || 'card') {
  const items = listed(s), others = items.filter((q) => q !== l);
  const head = others.findIndex((q) => q.type === 'title');
  if (type === 'title' && (head < 0 || (l && items.indexOf(l) >= 0 && items.indexOf(l) < items.indexOf(others[head])))) return 0;
  return head + 1;
}
// Place `to` of the list made one the item may take (the head: only the top)
export function listPlace(s, l, to, type = l?.type || 'card') {
  const others = listed(s).filter((q) => q !== l), min = listMin(s, l, type);
  return type === 'title' && min === 0 ? 0 : Math.max(min, Math.min(others.length, to));
}
// After l moved among s's layers (the Layers card's rows, where the list's order is the layers' order): the head kept —
// l a card (or another title) gone above it: right under it; l the head gone under a card: back to the top of the list
export function keepHead(s, l) {
  if (!LISTED.has(l.type)) return;
  const items = listed(s), head = items.find((q) => q.type === 'title');
  if (!head || items[0] === head) return;
  if (l === head) s.layers.splice(s.layers.indexOf(l), 1), s.layers.splice(s.layers.indexOf(items[0]), 0, l);
  else s.layers.splice(s.layers.indexOf(l), 1), s.layers.splice(s.layers.indexOf(head) + 1, 0, l);
}
// A gallery made before this (or by an old page) with a card above its title: the title back to the top
function headFirst(p) {
  let n = 0;
  for (const s of p.screens) {
    const items = s.layers.filter((l) => LISTED.has(l.type) && !l.hidden), head = items.find((q) => q.type === 'title');
    if (!head || items[0] === head) continue;
    s.layers.splice(s.layers.indexOf(head), 1), s.layers.splice(s.layers.indexOf(items[0]), 0, head), n++;
  }
  return n;
}

// Put layer l at place `to` of screen s's list (0 — the top): right before the item there now, or after the last
// one; at — where it lands in the layers when l is not in them yet (a new card): the same rule. Never above the head
function listSpot(s, l, to, type = l?.type || 'card') {
  const others = listed(s).filter((q) => q !== l);
  to = listPlace(s, l, to, type);
  if (to < others.length) return s.layers.indexOf(others[to]);
  return others.length ? s.layers.indexOf(others[others.length - 1]) + 1 : s.layers.length;
}
// Move a title or a card to place `to` of its list
export function moveInList(id, to) {
  const s = screenOf(id), l = layerById(id);
  if (!s || !l) return;
  to = listPlace(s, l, to);
  if (listed(s).indexOf(l) === to) return;
  change(() => {
    s.layers.splice(s.layers.indexOf(l), 1);
    s.layers.splice(listSpot(s, l, to), 0, l);
  }, { structure: true });
}
// Where a new title or card goes into the layers to stand at place `to` of the list
export const listIndex = (s, to, type = 'card') => listSpot(s, null, to, type);

function nextId(prefix, extra = null) {  // extra — a screen not in the project yet
  const all = extra ? [...screens(), extra] : screens();
  const used = new Set([...all.map((s) => s.id), ...all.flatMap((s) => s.layers.map((l) => l.id))]);
  let n = 1;
  while (used.has(prefix + n)) n++;
  return prefix + n;
}

export function newLayer(type, at, screen = activeScreen()) {
  const d = KINDS[type];
  if (type === 'piece') {  // (a piece of development/: its own name, its size as on the screen it was drawn for)
    const id = at?.piece || '', p = pieceOf(id), n = screen.layers.filter((l) => l.piece === id).length;
    return { id: nextId(type, screen), type, piece: id, name: (p?.name || id || d.name) + (n ? ` ${n + 1}` : ''), hidden: false, dx: 0, dy: 0, tap: null, scale: p ? fitOf(p) : 1, vals: {}, ...structuredClone(at) };
  }
  const same = screen.layers.filter((l) => l.type === type).length;
  const layer = { id: nextId(type, screen), type, name: same ? `${d.name} ${same + 1}` : d.name, hidden: false, dx: 0, dy: 0, tap: null };
  for (const k of [...LOOK, ...TEXTS]) if (k in d) layer[k] = d[k];
  if (type === 'card') layer.text = layer.name;  // "Card", "Card 2", ... (its name follows its title)
  if (STEP_FAMILY.has(type)) {  // (the goal and the accent the other Steps layers have)
    const q = state.project?.screens.flatMap((s) => s.layers).find((o) => STEP_FAMILY.has(o.type));
    if (q) layer.goal = q.goal;
    const acc = q && q[STEP_ACCENT[q.type]];
    if (acc && STEP_ACCENT[type]) layer[STEP_ACCENT[type]] = acc;
  }
  if (at?.own) {  // (a piece made for this very screen: its own sizes win)
    const { own, ...mine } = at;
    return Object.assign(layer, BOARD.looks?.[type], mine);
  }
  if (at) Object.assign(layer, at);
  // (this screen's sizes win over a piece's watch-sized ones; a clock look's own colors stay — the board's color2 is
  // the plain clock's, and over Flip's cards, LCD's dark segments, Neon's minutes it made them all cream)
  const own = BOARD.looks?.[type];
  if (type === 'sclock' && at?.look && own) {
    const { color, color2, color3, ...sizes } = own;
    Object.assign(layer, sizes);
  } else Object.assign(layer, own);
  Object.assign(layer, lookSizes(type, layer.look));  // (a weather widget's own sizes in its layout: wxlooks)
  if (!at || !('dx' in at)) Object.assign(layer, BOARD.places?.[type]);  // (where it stands when not dropped somewhere)
  return layer;
}
// Some widgets take room the big clock has (a rectangle: its passport's `moves`, as on the mockups): adding one moves the
// clock of that screen — if it is still where it stands by default. Returns what to do inside the change, one undo step
// (a passport's move may be by the widget's layout: {"side": {…}, "band": {…}} — the weather widgets on the 7-inch board)
const moveOf = (type, look) => {
  const m = BOARD.moves?.[type];
  return m && Object.values(m).some((v) => v && typeof v === 'object') ? m[look] : m;
};
export function roomFor(type, s, look = KINDS[type]?.look) {
  const m = moveOf(type, look), c = m && s.layers.find((l) => l.type === 'clock');
  return c && !c.dx && !c.dy && !c.hidden && c.size === (BOARD.looks?.clock?.size ?? KINDS.clock.size) ? () => Object.assign(c, m) : () => {};
}
// A widget's layout changed (l.look already the new one): the clock goes where the new layout has it — if it stands
// where the old one put it (or where it stands by default). Returns what to do inside the change
export function relayClock(l, s, from) {
  const c = s.layers.find((q) => q.type === 'clock');
  if (!c || !BOARD.moves?.[l.type]) return () => {};
  const base = { dx: 0, dy: 0, size: BOARD.looks?.clock?.size ?? KINDS.clock.size, hidden: false };
  const was = { ...base, ...(moveOf(l.type, from) || {}) }, now = { ...base, ...(moveOf(l.type, l.look) || {}) };
  const at = (m) => ['dx', 'dy', 'size', 'hidden'].every((k) => (c[k] ?? base[k]) === m[k]);
  return at(was) || at(base) ? () => Object.assign(c, now) : () => {};
}
// … and the widget's own sizes (the passport's "wxlooks": a layout's over its looks — the WT32 wide's digits are smaller
// under the clock than beside it): each still as the old layout had it takes the new layout's
export function relaySizes(l, from) {
  const by = BOARD.wxlooks?.[l.type];
  if (!by) return () => {};
  const old = lookSizes(l.type, from), neu = lookSizes(l.type, l.look);
  const was = { ...BOARD.looks?.[l.type], ...old }, now = { ...BOARD.looks?.[l.type], ...neu };
  const keys = [...new Set([...Object.keys(old), ...Object.keys(neu)])].filter((k) => k in now);
  return () => { for (const k of keys) if (l[k] === was[k]) l[k] = now[k]; };
}

// A new screen to the right of the others on the map: empty, HaloWatch's watch face or Weather screen (all their
// parts at their places) or a new gallery (GALLERY_SCREEN) — under the face, as it comes from below it on the board
export function newScreen(kind = 'empty', { card = true } = {}) {
  const right = Math.max(...screens().map((s) => s.x + TW));
  const n = screens().length;
  const named = { face: 'Watch face', foursides: 'Four sides', weather: 'Weather', gallery: 'Gallery' }[kind];
  const name = named ? (screens().some((s) => s.name === named) ? `${named} ${n}` : named) : `Screen ${n}`;
  const s = { id: nextId(named ? kind : 'screen'), name, x: right + GAP, y: home().y, layers: [] };
  if (kind === 'gallery') {
    const below = Math.max(...screens().filter((q) => Math.abs(q.x - home().x) < TW).map((q) => q.y + TH));
    s.x = home().x, s.y = below + GAP;
  }
  const parts = ({ face: FACE_SCREEN, weather: WEATHER_SCREEN, gallery: GALLERY_SCREEN }[kind] || []).filter((t) => card || t !== 'card');
  for (const type of parts) s.layers.push(newLayer(type, null, s));
  if (kind === 'foursides') for (const [type, look] of FOUR_SIDES) s.layers.push(newLayer(type, look, s));
  return s;
}

// A gallery under a card or the button (Go to → + New gallery): a new gallery's parts (GALLERY_SCREEN: the title, a
// card, More, the top clock) with the card's title on top; on the map next to the screen it is opened from
export function newList(from) {
  const text = (from.text || from.name || '').trim() || 'Gallery';
  let name = text;
  for (let k = 2; screens().some((s) => s.name === name); k++) name = `${text} ${k}`;
  const [x, y] = freeSpot(screenOf(from.id) || home(), screens());
  const s = { id: nextId('screen'), name, x, y, layers: [] };
  for (const type of GALLERY_SCREEN) s.layers.push(newLayer(type, null, s));
  s.layers.find((l) => l.type === 'title').text = text;
  return s;
}

// ---------- Steps: one goal and one accent — the Steps pill (its ring), the Steps screen's chart and footer ----------
export const STEP_FAMILY = new Set(['steps', 'stnum', 'stcap', 'stfoot', 'stchart', 'stepring']);
export const STEP_ACCENT = { steps: 'color3', stchart: 'color', stfoot: 'color', stepring: 'color' };
export function stepsSet(prop) {  // prop: 'goal' | 'accent' → a setter (v, key) for the props' fields
  return (v, key) => change((p) => {
    for (const s of p.screens) for (const q of s.layers) {
      if (prop === 'goal' && STEP_FAMILY.has(q.type)) q.goal = v;
      if (prop === 'accent' && STEP_ACCENT[q.type]) q[STEP_ACCENT[q.type]] = v;
    }
  }, { key: 'steps-' + prop });
}
// The Steps screen as one layer (a day of 4 Nov 2026) → its parts, in its place (the goal kept)
function splitSteps(p) {
  let n = 0;
  for (const s of p.screens) {
    const i = s.layers.findIndex((l) => l.type === 'stepscreen');
    if (i < 0) continue;
    const goal = s.layers[i].goal || 10000, parts = STEPS_SCREEN.filter((t) => t !== 'arc' || !s.layers.some((l) => l.type === 'arc'));
    s.layers.splice(i, 1, ...parts.map((t) => Object.assign(newLayer(t, null, s), { goal })));
    n++;
  }
  return n;
}

// ---------- The gallery: what goes into a list goes into a gallery ----------
// A gallery: a screen with a list (titles, cards) or the button at its bottom edge, or the one a swipe up opens
export const isGallery = (s) => !!s && (s.id === state.project.main || s.layers.some((l) => LISTED.has(l.type) || l.type === 'edge'));
// The gallery for what is added: the screen being edited if it is one, else the swipe up's, else any (null — none)
export const galleryFor = (s) => (isGallery(s) ? s : isGallery(mainScreen()) ? mainScreen() : screens().find(isGallery) || null);
// ---------- Watch faces saved from the project (Watch faces → Add): their layers as they were (project.faces) ----------
export const savedFaces = () => state.project.faces || [];
export function saveFace(name) {
  const s = home(), id = 'sf' + Date.now().toString(36);
  change((p) => {
    p.faces = p.faces || [];
    p.faces.push(JSON.parse(JSON.stringify({ id, name, layers: s.layers, apart: s.apart })));  // (no apart — no key)
    s.face = 'saved:' + id;  // (this very screen is that face: picking it again brings this one back, no copy)
  }, { structure: true });
  return id;
}
export function removeFace(id) {
  change((p) => {
    p.faces = (p.faces || []).filter((f) => f.id !== id);
    for (const s of p.screens) if (s.face === 'saved:' + id) delete s.face;
  }, { structure: true });
}
// A saved face's layers for screen s: fresh ids, links kept only where their screen is still there
export function faceLayers(f, s) {
  const out = [];
  for (const l of JSON.parse(JSON.stringify(f.layers))) {
    l.id = nextId(l.type, { ...s, layers: [...s.layers, ...out] });
    if (l.tap && !screenById(l.tap.to)) l.tap = null;
    out.push(l);
  }
  return out;
}

// ---------- A whole ready face (WFACE_FACES) takes the place of the one before (24 Dec 2026, the user's word) ----------
// What a watch face is made of; the quick settings, the Agent, a gallery's cards, an app's parts are not its: they stay
const FACE_GROUPS = new Set(['face', 'widget', 'clock', 'wface', 'agent', 'presence', 'piece']);
export const ofFace = (l) => l.type === 'arc' || FACE_GROUPS.has(KINDS[l.type]?.group);
// Where it goes: the open screen when there is nothing but a face on it (a new screen, a second face), else the home
export const faceScreen = () => { const s = activeScreen(); return !isGallery(s) && s.layers.every(ofFace) ? s : home(); };
// What a layer of a face tells — what the old face's weather opened (Go to), the new one's weather opens
const TELLS = [['clock', /clock/], ['weather', /^wx|weather|forecast/], ['battery', /bat/], ['date', /date|week|day/]];
const tellsOf = (l) => (l.type === 'wface' ? WFACE_PARTS.find(([k]) => k === l.part)?.[5] : TELLS.find(([, re]) => re.test(`${l.type} ${l.what ?? ''}`))?.[0]);
const takeTaps = (ls, old) => {
  for (const o of old) {
    const l = o.tap && screenById(o.tap.to) && ls.find((q) => !q.tap && tellsOf(q) === tellsOf(o));
    if (l) l.tap = { ...o.tap };
  }
};
// Puts the preset's layers (key) on screen s in place of its face's: one undo step. Its layers; null — it stands there as it is
export function putFace(s, key) {
  const old = s.layers.filter(ofFace), tmp = { id: '', layers: [...s.layers] };  // (new ids: not the ones of the layers that go)
  const ls = FACE_PRESETS[key].parts.map(([kind, look]) => { const l = newLayer(kind, look, tmp); return tmp.layers.push(l), l; });
  takeTaps(ls, old);
  const plain = (a) => JSON.stringify(a.map(({ id, ...l }) => l));
  if (plain(old) === plain(ls)) return null;
  change(() => {
    s.layers = [...s.layers.filter((l) => !ofFace(l)), ...ls], delete s.face;  // (no saved face's any more)
    if (s.wf) s.wf = key, s.name = faceName(key);  // (one of the deck's: Watch faces, below)
  }, { structure: true });
  return ls;
}

// ---------- Watch faces (App → Watch faces; the 2.06 held wide; facepick.h, 24 Dec 2026) ----------
// The faces picked there are changed on the watch itself: a deck of small cards behind a card of the gallery
// (web/mockups/watch206-picker.html, look 3). Each is a screen of its own — its layers are set as the home's are —, marked
// `wf`: which ready face it was; the deck — a screen with the one layer "facepick". The home's own face is always there,
// the first one. The first face picked brings the deck and its card, the last one gone takes them away (deckRules)
KIND_INDEX.facepick = 85;
KINDS.facepick = { group: 'section', fixed: true, name: 'Watch faces', sub: 'The faces picked in App → Watch faces: a deck of small cards on the watch, a tap puts one on', subtitle: '' };
const DECK_CARD = { name: 'Watch faces', text: 'Watch faces', subtitle: 'swipe to change', icon: 'palette', color: '#FF9FC6' };
// Their names on the glass, where the studio's are too long for it
const FACE_SHORT = { pFaceEdge: 'Edge strips', pFaceDay: 'Day ring', pFacePlanet: 'Sunrise', pFaceArrows: 'Arrows', pFaceHands: 'Capsules',
  pFaceMonth: 'Month', pFaceDots: 'Dots', pFaceNeon: 'Neon' };
const faceName = (key) => FACE_SHORT[key] || FACE_PRESETS[key]?.name || '';
export const isDeck = (s) => !!s?.layers.some((l) => l.type === 'facepick');
export const deckScreen = (p = state.project) => p.screens.find(isDeck) || null;
export const deckFaces = (p = state.project) => p.screens.filter((s) => s.wf);
// Which ready face the home has ('' — none of them): by the part no other one has
export const homeFace = (p = state.project) => WFACE_FACES.map(([k]) => k).find((k) => {
  const { by, parts } = FACE_PRESETS[k];
  return p.screens[0].layers.some((l) => l.type === 'wface' && !l.hidden && l.part === parts[by || 0][1].part);
}) || '';
const without = (p, gone) => {  // (these screens out of the project, the cards that open them, the links to them)
  p.screens = p.screens.filter((s) => !gone.includes(s));
  const to = (l) => l.tap && gone.some((s) => s.id === l.tap.to);
  for (const s of p.screens) {
    s.layers = s.layers.filter((l) => !(l.type === 'card' && to(l)));
    for (const l of s.layers) if (to(l)) l.tap = null;
  }
  if (gone.some((s) => s.id === p.main)) p.main = null;
};
// What always holds: no deck without its faces, no faces without the deck; the home's own face by its name there. After
// every change of the structure and when a project opens → how much of it had to be put right
function deckRules(p) {
  let n = 0;
  const h = p.screens[0];
  if (h.wf) delete h.wf, n++;
  if (isDeck(h)) h.layers = h.layers.filter((l) => l.type !== 'facepick'), n++;  // (a screen of its own: the home never goes with it)
  const deck = deckScreen(p);
  const faces = deckFaces(p), gone = deck && !faces.length ? [deck] : deck ? [] : faces;
  if (gone.length) without(p, gone), n++;
  const l = deck?.layers.find((q) => q.type === 'facepick'), name = faceName(homeFace(p));
  if (l && l.subtitle !== name) l.subtitle = name, n++;
  return n;
}
// A ready face into the deck — or out of it, when it is there; g — the gallery the deck's card goes to. One undo step →
// {face, card}: its screen, the card if it is new; {gone: true}; null — no room
export function pickFace(key, g) {
  const there = deckFaces().find((s) => s.wf === key);
  if (there) return change((p) => without(p, [there]), { structure: true }), { gone: true };
  let deck = deckScreen(), card = null, face = null;
  if (deckFaces().length >= MAX_FACES || (!deck && screensLeft() <= 0)) return null;
  change((p) => {
    if (!deck) {
      const [x, y] = freeSpot(g || home(), p.screens);
      deck = { id: nextId('screen'), name: DECK_CARD.text, x, y, layers: [] };
      for (let k = 2; p.screens.some((q) => q.name === deck.name); k++) deck.name = `${DECK_CARD.text} ${k}`;
      deck.layers.push(newLayer('facepick', null, deck)), p.screens.push(deck);
    }
    if (g && !p.screens.some((s) => s.layers.some((l) => l.type === 'card' && l.tap?.to === deck.id))) {
      card = Object.assign(newLayer('card', null, g), DECK_CARD, { tap: { to: deck.id, fx: 'a16' } });
      g.layers.splice(listIndex(g, listed(g).length), 0, card);
    }
    const [x, y] = faceSpot(p);
    // (its id is its preset's: taken out and put back it is the same one to the watch, which keeps its pick by it)
    const id = 'wf' + key.replace(/^pFace/, '');
    face = { id: screenById(id) ? nextId(id) : id, name: faceName(key), x, y, layers: [], wf: key };
    for (const [kind, look] of FACE_PRESETS[key].parts) face.layers.push(newLayer(kind, look, face));
    takeTaps(face.layers, home().layers.filter(ofFace));
    p.screens.push(face);
  }, { structure: true });
  return { face, card };
}
// A face of the deck becomes the home's own, the home's goes into the deck in its place
export function faceToHome(s) {
  const h = home(), own = h.layers.filter(ofFace), key = homeFace(), name = faceName(key) || `${h.name} face`;
  change((p) => {
    h.layers = [...h.layers.filter((l) => !ofFace(l)), ...s.layers], delete h.face;
    if (own.length) s.layers = own, s.wf = key || 'own', s.name = name;
    else p.screens = p.screens.filter((q) => q !== s);
  }, { structure: true });
}
// The deck's order: face s to the place of `ref` (before it, or after)
export function moveFace(s, ref, after) {
  if (s === ref) return;
  change((p) => {
    p.screens.splice(p.screens.indexOf(s), 1);
    p.screens.splice(p.screens.indexOf(ref) + (after ? 1 : 0), 0, s);
  }, { structure: true });
}

// HaloWatch's Settings sections (settings.h): a card in the gallery, as HaloWatch's Settings rows, and its screen
export const SECTIONS = {
  // (Display's card is Brightness, in Gallery › General › Display; Battery's — in Gallery › General: SECTION_PATH)
  display: { text: 'Brightness', subtitle: 'screen level', icon: 'tv', color: '#A8C7FA', tile: 'Display' },
  battery: { text: 'Battery', subtitle: 'level and time left', icon: 'bolt', color: '#A4F9B5' },
  music: { text: 'Music', subtitle: 'piano classics', icon: 'music', color: '#F6B5EA' },
  recorder: { text: 'Recorder', subtitle: 'record and play back', icon: 'mic', color: '#F28B82' },
  pomodoro: { text: 'Pomodoro', subtitle: 'focus timer', icon: 'stopwatch', color: '#FF6B4A' },
  vacuum: { text: 'Vacuum', subtitle: 'robot vacuum', icon: 'house', color: '#FFB547' },
  timer: { text: 'Timer', subtitle: 'countdown', icon: 'stopwatch', color: '#FF9F43' },
  phone: { text: 'Phone', subtitle: 'pair and status', icon: 'phone', color: '#7FD49B' },
  wlink: { text: 'Watch', subtitle: 'find and connect', icon: 'clock', color: '#8FB6FF' },
  themeset: { text: 'Theme', subtitle: 'one colour', icon: 'moon', color: '#FF8A80', tile: 'Theme',
    sub: 'Theme on the watch: One colour on or off, Schedule, From, To, Days' },
  updset: { text: 'Update', subtitle: 'over Wi-Fi', icon: 'download', color: '#8FD8D2', tile: 'Update',
    sub: 'Update on the watch: the firmware, the studio\'s Wi-Fi, Slide to update' },
  aodset: { text: 'Always On', subtitle: 'settings', icon: 'moon', color: '#D7AEFB', tile: 'Always On',
    sub: 'Always On on the watch: After, Brightness, Dark if still, Wake up, Back to face, Burn-in shift, Cover to sleep' },
  video: { text: 'Video', subtitle: 'clips from the card', icon: 'play', color: '#8FB6FF' },
  radio: { text: 'Radio', subtitle: 'stations of the world', icon: 'radio', color: '#FF8A3D' },
  snkdots: { text: 'Dot Snake', subtitle: 'LED matrix', icon: 'gamepad', color: '#FFF8EE' },
  snkspace: { text: 'Comet', subtitle: 'snake in space', icon: 'gamepad', color: '#8ECBFF' },
  snkiso: { text: 'Voxel Snake', subtitle: 'isometric 3D', icon: 'gamepad', color: '#B8FF6A' },
  stepscreen: { text: 'Steps', subtitle: 'today and this week', icon: 'run', color: '#FF8A80', tile: 'Steps',
    sub: 'The Steps screen: today by the hour and this week, two pages' },
  // HaloWatch's Weather screen as an app: its card as HaloWatch's gallery has it (Weather / now and hourly, the sun)
  wxscreen: { text: 'Weather', subtitle: 'now and hourly', icon: 'sun', color: '#FFB030', tile: 'Weather',
    sub: 'HaloWatch\'s Weather screen: now and hourly, a page a city' },
  // About (variant 2 of web/mockups/hardware.html): a gallery of live cards, each opening its screen; Power — variant 10's
  // battery page (About's battery card opens it)
  about: { text: 'About', subtitle: 'this watch, live', icon: 'chip', color: '#A8C7FA', tile: 'About',
    sub: 'About this watch: live cards — the processor, the memory, the battery, the temperature, the sound, the motion — each opens its screen' },
  charge: { text: 'Power', subtitle: 'charge and voltages', icon: 'bolt', color: '#6DD58C', tile: 'Power',
    sub: 'Power: the charge along the edge, the voltages of USB and the system, the power chip' },
};
// A rectangle (variants L3 and A3, web/mockups/rect-apps.html): Settings is one tablet-like screen with the Display section
// and a row that opens About; About is one screen with everything on it
if (!ROUND) {
  Object.assign(SECTIONS.display, { text: 'Settings', subtitle: 'display and about', icon: 'gear', tile: 'Settings', sub: 'The screen\'s brightness and a row that opens About' });
  Object.assign(SECTIONS.about, { subtitle: 'this board, live', sub: 'About this board: the processor, the memory, the temperature, the sound' });
  Object.assign(SECTIONS.battery, { icon: 'battery', sub: 'The battery: the percent, how long it lasts, the last 24 hours' });  // (Power keeps the bolt)
  Object.assign(SECTIONS.charge, { sub: 'Power: the charge, the voltages of the battery, USB and the system, the power chip' });
}
// A PopkaWatch project (web/mockups/watch206-brightness.html, 6 Dec 2026): Display is Brightness again — its card in
// Gallery › Settings (a Bento gallery of its own, SECTION_PATH), the big slider tile and − / + behind it
if (POPKAWATCH) {
  Object.assign(SECTIONS.display, { text: 'Brightness', subtitle: 'screen', icon: 'sun', tile: 'Brightness', sub: 'The screen\'s brightness: a big slider tile, − and +' });
}
// About's cards (device.h), top to bottom: what each shows, its label, icon and accent
export const ABOUT_CARDS = [
  { what: 'cpu', text: 'Processor', icon: 'chip', color: '#A8C7FA' },
  { what: 'mem', text: 'Memory', icon: 'memory', color: '#D0BCFF' },
  { what: 'bat', text: 'Battery', icon: 'battery', color: '#6DD58C' },
  { what: 'temp', text: 'Temperature', icon: 'thermo', color: '#FFB86B' },
  { what: 'snd', text: 'Sound', icon: 'mic', color: '#FF9ECD' },
  { what: 'mot', text: 'Motion', icon: 'run', color: '#7DD8E8' },
];
// Power's screen: its own clock along the top edge — inside the charge's line at the bezel
const POWER_SCREEN = [['arc', { radius: 200 }], 'charge'];
// The Radio's screen: its own layer, then its parts as the user picked them (radio7.html variant 8) and tuned by hand
// (13 Nov 2026: the sizes in KINDS, the places here; studio.py RADIO_SCREEN — the same)
export const RADIO_PARTS = new Set(['rtime', 'rname', 'rsong', 'rbtn', 'rline', 'rrays', 'rplay']);
export const RADIO_SCREEN = ['radio', 'rrays', 'rtime', ['rname', { dy: -2 }], 'rsong', ['rbtn', { name: 'Stations', dx: -65, dy: 5 }], 'rline',
  ['rbtn', { name: 'Volume', what: 'volume', text: 'VOLUME', icon: 'volume', dx: 63, dy: 5 }], 'rplay'];
export const isRadio = (s) => !!s?.layers.some((l) => l.type === 'radio');
// The Radio's other screens (studio.py RADIO_SCREENS): made with it, STATIONS opens the first, the first a folder's
// stations, VOLUME the volume screen; their links — the Radio's own (RADIO_LINKED: set by what a button opens)
export const RADIO_SCREENS = [['rbrowse', 'Stations'], ['rfolder', 'Folder'], ['rvolume', 'Volume']];
export const RADIO_LINKED = new Set(['rbtn', 'rbrowse']);
const radioAny = (s) => !!s?.layers.some((l) => l.type === 'radio' || RADIO_SCREENS.some(([k]) => k === l.type));
// What may go on screen s: the Radio's parts only on its screen, and only they; its other screens — nothing (13 Nov 2026,
// the user's word)
export const allowedOn = (kind, s) => (RADIO_PARTS.has(kind) ? isRadio(s) : !radioAny(s));
// The screen a Radio button opens (its "what"): the Stations screen, or the volume screen, its Radio's own — the one
// its Radio's buttons link to already, else the first such screen in the project
export function radioTarget(s, what) {
  const kind = what === 'volume' ? 'rvolume' : 'rbrowse';
  const own = s.layers.filter((l) => l.type === 'rbtn' && l.tap).map((l) => screenById(l.tap.to)).find((q) => q?.layers.some((l) => l.type === kind));
  return own || screens().find((q) => q.layers.some((l) => l.type === kind)) || null;
}
// What a section's screen is made of: the Steps and Weather screens — their parts; the others — the one layer
// (a part may be [type, look]); About's — the look of its gallery, for its tile
const RECT_PARTS = { display: ['display', 'arc'], music: ['music', 'arc'], recorder: ['recorder', 'arc'], radio: ['radio'],
  battery: ['battery', 'arc'], charge: ['charge', 'arc'],  // (only the square has a battery: square-battery.html 1B, 2B)
  about: [['device', { what: 'cpu', color: '#8AD6F0' }], 'arc'] };
export const sectionParts = (kind) => (!ROUND && RECT_PARTS[kind]) || ({ stepscreen: STEPS_SCREEN, wxscreen: WEATHER_SCREEN, charge: POWER_SCREEN, radio: RADIO_SCREEN,
  about: [['title', { text: 'About' }], ...ABOUT_CARDS.slice(0, 3).map((c) => ['devcard', { ...c }]), 'arc'] }[kind] || [kind]);
const partOf = (t) => (Array.isArray(t) ? t : [t, null]);
export const sectionPart = partOf;
// Settings as on a phone: Battery and Display go into General — the gallery behind the card "General" (all settings);
// Display one deeper: General › Display › Brightness (its slider's screen). The looks — as the user made them by hand
// (5 Nov 2026: Project 1)
// A PopkaWatch project: Gallery › Settings › Display › Brightness and Always On, Phone in Settings (6 Dec 2026, the
// user's word — the Phone switch of System → App and the Always On switch put theirs there too); made the first time
// one comes; Display first in Settings, Brightness first in Display (panels.js toGallery)
export const SECTION_PATH = ROUND ? { battery: ['General'], display: ['General', 'Display'], charge: ['General'], about: ['General'], phone: ['General'] }
  : POPKAWATCH ? { display: ['Settings', 'Display'], aodset: ['Settings', 'Display'], themeset: ['Settings', 'Display'], phone: ['Settings'], updset: ['Settings'] } : {};
const SUB_GALLERIES = {
  General: { text: 'General', subtitle: 'all settings', icon: 'gear', color: '#A8C7FA' },
  Display: POPKAWATCH ? { text: 'Display', subtitle: 'brightness, always on', icon: 'tv', color: '#A4A7F9' }
    : { text: 'Display', subtitle: 'brightness', icon: 'tv', color: '#A4A7F9' },
  Settings: { text: 'Settings', subtitle: 'display and phone', icon: 'gear', color: '#A8C7FA' },
};
export const titleOf = (s) => s?.layers.find((l) => l.type === 'title')?.text;
// The gallery that gallery g's card `name` opens (General, Display); none — it is made: its title, the top clock, More
// (no starter card: what goes there brings its own), its card at the end of g's list. key — one undo step for a click
export function subGallery(g, name, key = null) {
  const found = g.layers.filter((l) => l.type === 'card' && l.tap).map((l) => screenById(l.tap.to))
    .find((q) => isGallery(q) && titleOf(q) === name);
  if (found) return found;
  if (screensLeft() <= 0) return null;
  let s = null, nm = name;
  for (let k = 2; screens().some((q) => q.name === nm); k++) nm = `${name} ${k}`;
  change((p) => {
    const [x, y] = freeSpot(g, p.screens);
    s = { id: nextId('screen'), name: nm, x, y, layers: [] };
    for (const type of GALLERY_SCREEN.filter((t) => t !== 'card')) s.layers.push(newLayer(type, null, s));
    s.layers.find((l) => l.type === 'title').text = name;
    p.screens.push(s);
    const card = newLayer('card', null, g);
    Object.assign(card, { name, ...SUB_GALLERIES[name] });
    card.tap = { to: s.id, fx: 'a16' };
    g.layers.splice(listIndex(g, listed(g).length), 0, card);
  }, { structure: true, key });
  return s;
}

// The Games gallery: the card "Games" in gallery g and a gallery behind it (its title "Games", the top clock, More —
// no starter card: the games' cards go there); the one there is, if any
export function gamesGallery(g, key = null) {
  const found = screens().find((s) => isGallery(s) && s.layers.some((l) => l.type === 'title' && l.text === 'Games'));
  if (found) return found;
  if (screensLeft() <= 0) return null;
  let s = null;
  let name = 'Games';
  for (let k = 2; screens().some((q) => q.name === name); k++) name = `Games ${k}`;
  change((p) => {
    const [x, y] = freeSpot(g, p.screens);
    s = { id: nextId('screen'), name, x, y, layers: [] };
    for (const type of GALLERY_SCREEN.filter((t) => t !== 'card')) s.layers.push(newLayer(type, null, s));
    s.layers.find((l) => l.type === 'title').text = 'Games';
    p.screens.push(s);
    const card = newLayer('card', null, g);
    Object.assign(card, { name: 'Games', text: 'Games', subtitle: 'self-playing snakes', icon: 'gamepad', color: '#C3F584' });
    card.tap = { to: s.id, fx: 'a16' };
    g.layers.splice(listIndex(g, listed(g).length), 0, card);
  }, { structure: true, key });
  return s;
}
// A rectangle's gallery opens with the weather, big and live (variant G6: gallery_rect.h); the title stays above it
const firstCard = (g) => listed(g).filter((l) => l.type === 'title').length;
export function addSection(g, kind, key = null) {
  const d = SECTIONS[kind], live = !ROUND && kind === 'wxscreen';
  // (Power made by About already, or an unlinked singleton app screen: the new card opens that one)
  const own = (kind === 'charge' || KINDS[kind]?.fixed) && screens().find((s) => s.layers.some((l) => l.type === kind));
  if (!own && screensLeft() <= (kind === 'radio' && ROUND ? RADIO_SCREENS.length : 0)) return null;  // (the round Radio: 4 screens)
  const card = newLayer('card', null, g);
  Object.assign(card, { name: d.text, text: d.text, subtitle: d.subtitle, icon: d.icon, color: d.color });
  if (own) {
    card.tap = { to: own.id, fx: 'a16' };
    change(() => g.layers.splice(listIndex(g, listed(g).length), 0, card), { structure: true, key });
    return card;
  }
  let name = d.text;
  for (let k = 2; screens().some((s) => s.name === name); k++) name = `${d.text} ${k}`;
  change((p) => {
    const [x, y] = freeSpot(g, p.screens);
    const scr = { id: nextId('screen'), name, x, y, layers: [] };
    for (const [type, look] of sectionParts(kind).map(partOf)) scr.layers.push(newLayer(type, look, scr));
    const vac = scr.layers.find((l) => l.type === 'vacuum');
    if (vac) setVacuumParts(scr, vac);  // (Vacuum: its three pages, each element a part layer)
    const tmr = scr.layers.find((l) => l.type === 'timer');
    if (tmr) setTimerParts(scr, tmr);  // (Timer: its screens, each element a part layer)
    p.screens.push(scr);
    if (kind === 'radio' && ROUND) {  // (its other screens to the right of it on the map, linked: STATIONS, a folder, VOLUME; a rectangle's — one screen)
      const made = {};
      let from = scr;
      for (const [type, nm] of RADIO_SCREENS) {
        const [x, y] = freeSpot(from, p.screens);
        const q = { id: nextId(type), name: nm, x, y, layers: [] };
        q.layers.push(newLayer(type, null, q));
        p.screens.push(q), (made[type] = q), (from = type === 'rbrowse' ? q : from);  // (Folder by Stations, Volume by it)
      }
      made.rbrowse.layers[0].tap = { to: made.rfolder.id, fx: 'a16' };
      for (const b of scr.layers.filter((l) => l.type === 'rbtn')) b.tap = { to: made[b.what === 'volume' ? 'rvolume' : 'rbrowse'].id, fx: 'a16' };
    }
    card.tap = { to: scr.id, fx: 'a16' };
    if (live) card.live = true;
    if (!ROUND && kind === 'display') {  // (its row About: the project's About, if it has one)
      const about = p.screens.find((q) => q.layers.some((l) => l.type === 'device'));
      if (about) scr.layers[0].tap = { to: about.id, fx: 'a16' };
    }
    if (!ROUND && kind === 'about') for (const q of p.screens) for (const l of q.layers) if (l.type === 'display' && !l.tap) l.tap = { to: scr.id, fx: 'a16' };
    // (Weather: as on HaloWatch, the face's first weather pill that opens nothing yet opens it too)
    const pill = kind === 'wxscreen' && p.screens[0].layers.find((l) => l.type === 'weather' && !l.tap);
    if (pill) pill.tap = { to: scr.id, fx: 'fade' };
    g.layers.splice(listIndex(g, live ? firstCard(g) : listed(g).length), 0, card);
  }, { structure: true, key });
  return card;
}

// About: its card in gallery g ("About / this watch, live") and the gallery behind it — the title, a live card each
// (ABOUT_CARDS), the scroll indicator, the top clock; each card opens its screen (the top clock and the device screen
// of that kind), the battery's — Power (the project's own, if it has one, else a new one). One undo step (key)
export function addAbout(g, key = null) {
  const power = screens().find((s) => s.layers.some((l) => l.type === 'charge'));
  if (screensLeft() < ABOUT_CARDS.length + (power ? 0 : 1)) return null;
  const named = (text) => {
    let name = text;
    for (let k = 2; screens().some((s) => s.name === name); k++) name = `${text} ${k}`;
    return name;
  };
  const d = SECTIONS.about, card = newLayer('card', null, g);
  Object.assign(card, { name: d.text, text: d.text, subtitle: d.subtitle, icon: d.icon, color: d.color });
  change((p) => {
    const screen = (name, near) => {
      const [x, y] = freeSpot(near, p.screens), s = { id: nextId('screen'), name: named(name), x, y, layers: [] };
      p.screens.push(s);
      return s;
    };
    const list = screen('About', g);
    list.layers.push(newLayer('title', { text: 'About' }, list));
    let pw = power;
    for (const c of ABOUT_CARDS) {
      let to = c.what === 'bat' ? pw : null;
      if (!to) {
        to = screen(c.what === 'bat' ? 'Power' : c.text, list);
        if (c.what === 'bat') {
          for (const [type, look] of POWER_SCREEN.map(partOf)) to.layers.push(newLayer(type, look, to));
          pw = to;
        } else {
          to.layers.push(newLayer('arc', null, to), newLayer('device', { what: c.what, color: c.color }, to));
        }
      }
      const dc = newLayer('devcard', { ...c, name: c.text }, list);
      dc.tap = { to: to.id, fx: 'a16' };
      list.layers.push(dc);
    }
    list.layers.push(newLayer('scroll', null, list), newLayer('arc', null, list));
    card.tap = { to: list.id, fx: 'a16' };
    g.layers.splice(listIndex(g, listed(g).length), 0, card);
  }, { structure: true, key });
  return card;
}

// ---------- Undo / redo: snapshots of the whole project ----------
const undo = [], redo = [];
let lastKey = null, lastAt = 0;

function snapshot() {
  return JSON.stringify({ project: state.project, sel: state.sel, screen: state.screen });
}

// Run fn on the project. history: false — no undo step (the middle of a drag); key — repeated changes with the same
// key within 1.5 s are one undo step (a slider being dragged, a number being typed)
export function change(fn, { history = true, key = null, structure = false } = {}) {
  if (history) {
    const now = performance.now();
    if (!(key && key === lastKey && now - lastAt < 1500)) {
      undo.push(snapshot());
      if (undo.length > 200) undo.shift();
      redo.length = 0;
    }
    lastKey = key, lastAt = now;
  }
  fn(state.project);
  if (structure) mapParts(state.project);  // (a map added, deleted, another look of it: its parts)
  const was = state.screen, deck = structure && deckRules(state.project);  // (the deck and its faces: one without the other)
  if (deck) fixSelection();
  save();  // (first: whatever happens in the panels, the change is kept)
  emit('project');
  if (structure) emit('structure');
  if (deck && state.screen !== was) state.page = 0, emit('screen');  // (the open screen went with them)
}

// The empty screens the editor used to make by itself for a card or More without a link (until 4 Nov 2026): named
// after it, nothing on them, opened by it alone — gone, the link with them. A card leads nowhere until its screen is
// made (Go to → + New screen); the board shows HaloWatch's stub with its title
// Layers this PopkaStudio has no code for (20 Dec 2026): someone's own widget whose code is not here — after an update,
// on another computer — or one from a newer version. They used to be deleted the moment the project opened, and that was
// saved. Now they are set apart: out of the screen's `layers`, where everything else looks, into its `apart` — with what
// each stood on. A save puts them back at their places (whole), so the file never loses them; Layers lists them grey
// (panels.js). A saved face's — the same. So is a piece of development/ whose folder is not here, or not for this board
const withLayers = (p) => [...p.screens, ...(p.faces || [])];
const known = (l) => !!KINDS[l.type] && (l.type !== 'piece' || (!!pieceOf(l.piece) && pieceFits(pieceOf(l.piece))));
function setApart(p) {
  for (const s of withLayers(p)) {
    if (s.layers.every(known)) continue;
    const apart = [];
    let after = null;
    s.layers.forEach((l, at) => (known(l) ? after = l.id : apart.push({ after, at, layer: l })));
    s.layers = s.layers.filter(known), s.apart = apart;
  }
}
// The pieces of development/ changed (pieces.js): a layer whose folder came back is a layer again, one whose folder went
// is set apart. Nothing of the file changes
export function sortApart() {
  if (!state.project) return;
  const all = withLayers(state.project);
  if (!all.some((s) => s.layers.some((l) => !known(l)) || s.apart?.some((a) => known(a.layer)))) return;
  state.project = whole(state.project);
  setApart(state.project);
  fixSelection();
}
// The project as it goes to the file: every layer set apart back where it stood — on the same layer as before, or, that
// one gone, at its old number
export function whole(p) {
  const back = (s) => {
    const { apart, ...rest } = s;
    if (!apart) return s;
    const left = [...apart], layers = [];
    const on = (id) => { for (let i = 0; i < left.length;) left[i].after === id ? layers.push(left.splice(i, 1)[0].layer) : i++; };
    on(null);
    for (const l of s.layers) layers.push(l), on(l.id);
    for (const a of left) layers.splice(Math.min(a.at, layers.length), 0, a.layer);
    return { ...rest, layers };
  };
  return withLayers(p).some((s) => s.apart) ? { ...p, screens: p.screens.map(back), ...(p.faces ? { faces: p.faces.map(back) } : {}) } : p;
}
export function removeApart(s, a) {
  change(() => { s.apart = s.apart.filter((q) => q !== a); }, { structure: true });
}
function dropPlaceholders(p) {
  let n = 0;
  for (const s of p.screens.slice(1)) {
    if (s.layers.length || s.apart?.length || s.id === p.main) continue;
    const from = p.screens.flatMap((q) => q.layers).filter((l) => l.tap && l.tap.to === s.id);
    if (from.length !== 1 || !TAPS.has(from[0].type) || ((from[0].text || '').trim() || from[0].name) !== s.name) continue;
    from[0].tap = null;
    p.screens.splice(p.screens.indexOf(s), 1);
    n++;
  }
  return n;
}

// A free place for a new screen next to screen `from`: to its right, a row at a time — level with it, then below and
// above; the next column further right
function freeSpot(from, all) {
  const m = GAP / 2, busy = (x, y) => all.some((q) => x < q.x + span(q) + m && x + TW + m > q.x && y < q.y + TH + m && y + TH + m > q.y);
  const step = TW + GAP, rowStep = TH + GAP;
  for (let c = 0; c < 12; c++) {
    for (const r of [0, 1, -1, 2, -2, 3]) {
      const x = from.x + span(from) + GAP + c * step, y = from.y + r * rowStep;
      if (!busy(x, y)) return [x, y];
    }
  }
  return [from.x + span(from) + GAP, from.y];
}
// … for a face of the deck: they stand together, four in a row, right of everything else (where the first ones are)
function faceSpot(p) {
  const faces = deckFaces(p), rest = p.screens.filter((s) => !s.wf), m = GAP / 2;
  const x0 = faces.length ? Math.min(...faces.map((s) => s.x)) : Math.max(...rest.map((s) => s.x + span(s))) + 2 * GAP;
  const y0 = faces.length ? Math.min(...faces.map((s) => s.y)) : Math.min(...rest.map((s) => s.y));
  for (let i = 0; ; i++) {
    const x = x0 + (i % 4) * (TW + GAP), y = y0 + Math.floor(i / 4) * (TH + GAP);
    if (!p.screens.some((q) => x < q.x + span(q) + m && x + TW + m > q.x && y < q.y + TH + m && y + TH + m > q.y)) return [x, y];
  }
}

// The start of a drag: one undo step for all of it
export function beginGesture() {
  undo.push(snapshot());
  redo.length = 0;
  lastKey = null;
}

function fixSelection() {
  if (!screenById(state.screen)) state.screen = home().id;
  const s = state.sel;
  if (!s) return;
  const ok = s.type === 'layer' || s.type === 'link' ? layerById(s.id) && (s.type !== 'link' || layerById(s.id).tap)
    : s.type === 'main' ? mainScreen() : s.type === 'fn' ? FUNCTIONS[s.id] || s.id === 'buttons' : screenById(s.id);
  if (!ok) state.sel = null;
}

function restore(s) {
  const o = JSON.parse(s), was = state.screen;
  state.project = o.project, state.sel = o.sel, state.screen = o.screen;
  fixSelection();
  save();
  emit('project'), emit('structure');
  if (state.screen !== was) state.page = 0, emit('screen');  // (the change was on another screen: there)
  emit('select');
}
export function doUndo() {
  if (!undo.length) return;
  redo.push(snapshot());
  restore(undo.pop());
  lastKey = null;
}
export function doRedo() {
  if (!redo.length) return;
  undo.push(snapshot());
  restore(redo.pop());
  lastKey = null;
}
export const canUndo = () => undo.length > 0;
export const canRedo = () => redo.length > 0;

// Select something; a layer or a screen also makes its screen the active one
export function select(sel) {
  const same = JSON.stringify(sel) === JSON.stringify(state.sel);
  state.sel = sel;
  let scr = null;
  if (sel && sel.type === 'layer') scr = screenOf(sel.id);
  if (sel && (sel.type === 'screen' || sel.type === 'back' || sel.type === 'main')) scr = screenById(sel.id);
  let page = sel && sel.type === 'screen' && sel.page !== undefined ? sel.page : null;  // (a page of it: {…, page})
  if (sel && sel.type === 'layer') {  // (Vacuum's part: its page shows)
    const l = layerById(sel.id);
    if (l?.type === 'vpart' && vpartPage(l) >= 0) page = vpartPage(l);
    if (l?.type === 'tpart') page = tpartPage(l, scr && scr.id === state.screen ? state.page : -1);  // (Timer's part: a page it is on)
    if (l?.type === 'kpart') page = kpartPage(l, scr && scr.id === state.screen ? state.page : -1);  // (the Agent's part: the same)
  }
  if (scr && page === null && scr.id !== state.screen && vacuumPaged(scr)) page = vacuumOrder(scr).indexOf(0);  // (Vacuum: on its status)
  if (scr && scr.id !== state.screen) state.screen = scr.id, state.page = page ?? 0, emit('screen');
  else if (page !== null) state.page = page;
  if (!same) emit('select');
}

// ---------- Saving: projects/<state.pid>.json through studio.py, half a second after the last change ----------
// Every save carries the revision it was made from (studio.py: save_project). Another window saved in between — this
// one takes that project (its own last change is lost, said in the status line); and every 2 s a window that has
// nothing to save checks for a newer revision and takes it: two windows show the same project.
let saveTimer = 0, dirty = false, saving = null;  // (dirty — something isn't saved yet; saving — the save on its way)
export const sync = { note: '' };

function save() {
  dirty = true;
  clearTimeout(saveTimer);
  saveTimer = setTimeout(saveNow, 500);
}

// One save at a time: two at once would carry the same revision, and the second be refused as another window's
async function saveNow() {
  clearTimeout(saveTimer);
  saveTimer = 0;
  while (saving) await saving;
  if (!state.pid || !dirty) return;  // (no project open: it was deleted)
  const mine = saving = putProject();
  await mine;
  if (saving === mine) saving = null;
}
async function putProject() {
  const pid = state.pid;
  dirty = false;
  let again = false;
  try {
    const r = await fetch(`/api/project?p=${pid}`, { method: 'PUT', body: JSON.stringify({ ...whole(state.project), rev: state.rev }) });
    const j = await r.json();
    if (pid !== state.pid) { /* closed meanwhile */ }
    else if (r.ok) state.rev = j.rev, emit('saved');
    else if (r.status === 409) adopt(j.project, 'The project was changed in another window — showing that version');
    else if (r.status === 404) gone();
    else again = true, sync.note = T`Not saved: ${j.error || r.status}`;
  } catch (e) { again = pid === state.pid; }  // (studio.py is not running)
  if (again) {  // (tried again in a moment, not with the next change only)
    dirty = true;
    if (!saveTimer) saveTimer = setTimeout(saveNow, 2000);
  }
}
// The page closed or loaded again within half a second of a change (keepalive: the browser sends it after the page is
// gone — up to 64 KB; a bigger project as it can)
window.addEventListener('pagehide', () => {
  if (!dirty || !state.pid) return;
  const body = JSON.stringify({ ...whole(state.project), rev: state.rev });
  dirty = false, clearTimeout(saveTimer), saveTimer = 0;
  fetch(`/api/project?p=${state.pid}`, { method: 'PUT', body, keepalive: new Blob([body]).size < 60000 }).catch(() => { dirty = true; });
});

// The open project was deleted (here, or in another window — the app and a browser at once): none is open now — the
// editor keeps what it shows but saves nothing (a new project under the same name gets the same id: the old one's
// content must not go into it); the start window shows the projects (start.js: 'gone')
export function closeProject() {
  clearTimeout(saveTimer);
  saveTimer = 0, dirty = false;
  state.pid = '';
  undo.length = redo.length = 0, lastKey = null;
}
function gone() {
  closeProject();
  emit('gone');
}

function adopt(project, note) {
  state.rev = project.rev;
  delete project.rev;
  setApart(project);
  state.project = project;
  clearTimeout(saveTimer), saveTimer = 0, dirty = false;
  if (dropPlaceholders(project) + splitSteps(project) + headFirst(project)) save();  // (an old page in another window may still make them)
  fixSelection();
  sync.note = note;
  emit('project'), emit('structure'), emit('select');
}

async function poll() {
  if (dirty || saving || !state.pid) return;
  try {
    const pid = state.pid;
    const r = await fetch(`/api/project/rev?p=${pid}`, { cache: 'no-store' });
    if (r.status === 404) return pid === state.pid && gone();  // (deleted in another window)
    const { rev } = await r.json();
    if (rev === undefined || rev === state.rev || dirty || saving || pid !== state.pid) return;
    const p = await (await fetch(`/api/project?p=${pid}`, { cache: 'no-store' })).json();
    if (!dirty && !saving && pid === state.pid) adopt(p, 'Updated from another window');
  } catch (e) { /* studio.py is not running */ }
}

// A Radio screen of one layer (before 13 Nov 2026): its parts over it, as a new one has them (studio.py: migrate) —
// how many screens got them
function radioParts(p) {
  let n = 0;
  if (!ROUND) return n;  // (a rectangle's Radio is one layer: radio_rect.h)
  for (const s of p.screens) {
    const at = s.layers.findIndex((l) => l.type === 'radio');
    if (at < 0 || s.layers.some((l) => RADIO_PARTS.has(l.type))) continue;
    s.layers.splice(at + 1, 0, ...RADIO_SCREEN.slice(1).map((t) => (Array.isArray(t) ? t : [t, null])).map(([type, look]) => newLayer(type, look, s)));
    n++;
  }
  return n;
}

// The Agent on the home (6 Dec 2026): onto a screen of its own (Agent, its pages) — how many moved
function talkScreen(p) {
  const home = p.screens[0], at = home.layers.findIndex((l) => l.type === 'talk');
  if (at < 0) return 0;
  const [l] = home.layers.splice(at, 1);
  for (const k of LOOK) if (!(k in l) && k in KINDS.talk) l[k] = KINDS.talk[k];
  if (!p.screens.some(talkPaged)) p.screens.push(newTalkScreen(l, p));
  return 1;
}

// A Dot flow made before its parts (28 Nov 2026): its face's parts after it, each a layer; made before On battery (29
// Nov 2026): Big gets it after its last part — how many changed
function flowParts(p) {
  let n = 0;
  for (const s of p.screens)
    for (const l of s.layers.filter((q) => q.type === 'flow' && (q.parts || 0) < FLOW_PARTS_V)) {
      if (!l.parts) setFlowParts(s, l);
      else {
        if (l.face === 'big' && !s.layers.some((q) => q.type === 'fpart' && q.part === 'run')) {
          const bat = s.layers.find((q) => q.type === 'fpart' && q.part === 'battery');  // (its row's height, as moved)
          const tmp = { id: '', layers: [...s.layers] }, run = newLayer('fpart', { part: 'run', name: 'On battery', dy: bat?.dy ?? 0 }, tmp);
          const last = s.layers.reduce((at, q, i) => (q.type === 'fpart' ? i : at), s.layers.indexOf(l));
          s.layers.splice(last + 1, 0, run);
        }
        l.parts = FLOW_PARTS_V;
      }
      n++;
    }
  return n;
}

// A Vacuum made before its parts (1 Dec 2026): Pages — the only look now (the user's word: Popka replaced), its parts
// after it, each a layer — how many screens changed
function vacuumParts(p) {
  let n = 0;
  for (const s of p.screens)
    for (const l of s.layers.filter((q) => q.type === 'vacuum')) {
      const was = l.look;
      l.look = 'pages';
      n += setVacuumParts(s, l) || was !== 'pages' ? 1 : 0;
    }
  return n;
}

// A Timer made before its parts (12 Dec 2026): its parts after it, each a layer — how many screens changed
function timerParts(p) {
  let n = 0;
  for (const s of p.screens)
    for (const l of s.layers.filter((q) => q.type === 'timer')) n += setTimerParts(s, l) ? 1 : 0;
  return n;
}

// An Agent made before its parts (21 Dec 2026): its parts after it, each a layer — how many screens changed
function talkParts(p) {
  let n = 0;
  for (const s of p.screens) if (talkPaged(s)) n += setTalkParts(s) ? 1 : 0;
  return n;
}

// The project pid (false — there is no such project)
async function fetchProject(pid) {
  const r = await fetch(`/api/project?p=${pid}`, { cache: 'no-store' });
  if (!r.ok) return false;
  const p = await r.json();
  state.pid = pid, state.rev = p.rev;
  delete p.rev;
  setApart(p);  // (the first: nothing below touches them)
  state.project = p;
  for (const s of p.screens) {
    s.x ??= 0, s.y ??= 0;
    for (const l of s.layers) {
      l.tap ??= null;
    }
  }
  state.screen = p.screens[0].id;
  await fetchKit(p);
  if (dropPlaceholders(p) + splitSteps(p) + headFirst(p) + radioParts(p) + flowParts(p) + vacuumParts(p) + timerParts(p) + talkScreen(p) + talkParts(p) + mapParts(p) + deckRules(p)) save();
  state.page = 0;
  state.sel = null;
  try {
    const ui = JSON.parse(localStorage.getItem('popka.ui.' + pid) || 'null');
    if (ui && typeof ui === 'object') {
      if (ui.screen && p.screens.some((s) => s.id === ui.screen)) state.screen = ui.screen;
      if (Number.isInteger(ui.page) && ui.page >= 0) state.page = ui.page;
      if (ui.sel && typeof ui.sel === 'object') state.sel = ui.sel;
    }
  } catch (e) { /* no storage */ }
  fixSelection();
  try { localStorage.setItem('popka.project', pid); } catch (e) { /* not kept: the newest one next time */ }
  return true;
}

// At the start: the project open last time in this browser, or the newest one (none — a new one)
export async function load() {
  let pid = null;
  await loadPieces();  // (what is in development/: a project's pieces are known by it)
  try { pid = localStorage.getItem('popka.project'); } catch (e) { /* no storage */ }
  if (!pid || !(await fetchProject(pid))) {
    const { projects } = await (await fetch('/api/projects', { cache: 'no-store' })).json();
    pid = projects[0]?.id || (await (await fetch('/api/projects', { method: 'POST', body: JSON.stringify({ board: 'amoled175' }) })).json()).id;
    await fetchProject(pid);
  }
  setInterval(poll, 2000);
  watchPieces();
}

// The last change can't be saved now (a full disk, a file that won't open): it is lost only when the user says so
function leaveUnsaved() {
  if (!confirm(T('This project can\'t be saved now. Leave it without the last change?'))) return false;
  dirty = false;
  return true;
}

// Another project instead of this one (the start window): this one's last change saved first; no undo across them
export async function openProject(pid) {
  if (dirty || saving) await saveNow();
  if (dirty && !leaveUnsaved()) return false;
  if (!(await fetchProject(pid))) return false;
  undo.length = redo.length = 0, lastKey = null;
  state.sel = null;
  emit('project'), emit('structure'), emit('select'), emit('screen');
  return true;
}

// The last change saved now, and this project remembered for the page's next start (opening a project of another board
// reloads the page for that board)
export async function saveAndRemember(pid) {
  if (dirty || saving) await saveNow();
  if (dirty && !leaveUnsaved()) return false;
  try { localStorage.setItem('popka.project', pid); } catch (e) { /* not kept */ }
  return true;
}

// The open project's name (the start window renames it here, so the next save keeps it)
export const projectName = () => state.project.name || state.pid.replace(/-/g, ' ').replace(/^./, (c) => c.toUpperCase());

export async function resetToDefault() {
  const r = await fetch(`/api/default?board=${BOARD.id}${BOARD.way ? `&orientation=${BOARD.way}` : ''}`, { cache: 'no-store' });
  const fresh = await r.json();
  change((p) => {
    p.screens = fresh.screens, p.main = fresh.main ?? null;
    state.screen = p.screens[0].id, state.page = 0, state.sel = null;
  }, { structure: true });
  emit('screen'), emit('select');
}
