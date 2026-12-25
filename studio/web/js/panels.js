// panels.js — Elements (three folders and the shelf of the open one: what can go on a screen), System (the watch's
// functions: Always On, the buttons, Wi-Fi, Bluetooth — a fourth tile, its menu to the right; each one's switch is in its
// Properties), Screens and Layers (of the active screen, a line between them to drag) and Properties (of a layer, a
// screen, a link, the way to the gallery or a function: what can be set, no more).
import { BOARD, ROUND, WATCH, TW, TH, CY, CORNER, HIDDEN, POPKAWATCH, allowed, lacks, screenIcon } from './screen.js';
import {
  state, fromYoutube, yt, screens, home, screenById, activeScreen, layers, selected, select, change, KINDS, layerById, screenOf,
  linkedScreens, links, newScreen, emit, PAGED, sync as saved, mainScreen, canLink, targetsFor, ICONS, TAPS, PAGES, paged,
  pagesOf, pageName, weatherPaged,
  LISTED, listed, moveInList, newLayer, FACE_SCREEN, FUNCTIONS, fnOf, setFn, ZONES, timeOf, setTime, citiesOf, unitsOf,
  setWeather, WX_MAX, moveCity, isGallery, galleryFor, SECTIONS, sectionParts, sectionPart, addSection, addAbout, DEVS, SECTION_PATH, titleOf, subGallery, keepHead, gamesGallery, newList, stepsSet, STEP_FAMILY,
  savedFaces, saveFace, removeFace, faceLayers, ofFace, faceScreen, putFace, SWIPES, swipeOf, setSwipe, swipeWords, GAL_LOOKS, galLooks, WX_LOOKS, wxLook,
  roomFor, relayClock, relaySizes, WXW, wxLooksOf, FACE_PRESETS, FOUR_SIDES, CURVES, INFOS, PIXEL_ART, SHADE_LOOKS, CLOCK_LOOKS, clockLook,
  RADIO_PARTS, isRadio, allowedOn, RADIO_LINKED, radioTarget, AGENT_LOOKS, AGENT_MOODS, PRESENCE_LOOKS, WFACE_PARTS, WFACE_FACES, WFACE_MORE, WFACE_SHOWS, WFACE_ALIGN, WFACE_DIMS, wfaceCan, wfaceMute, vpartOf, VACUUM_ORDERS, orderName,
  MORPH_PICS, MORPH_WX, MORPH_FLY, MORPH_PALS, MORPH_DENS, MORPH_LANGS, FLOW_FACES, FLOW_BGS, FLOW_PAIRS, FLOW_PARTS, FLOW_PFONTS, FLOW_PDOTS, FLOW_PBIG, FLOW_WVIEWS, FLOW_WSKIES, FLOW_PLOOKS, FLOW_PTOPS, FLOW_AVARS, FLOW_ATEXTS, FLOW_AVOICES, FLOW_ASIZES, setFlowParts, SHIFT_LOOKS, SHIFT_TEMPOS,
  stuck, MAP_ZOOMS, MAP_THEMES, mapTheme, setMapTheme, hasMapPicks, addMapPicks, mapPartOf, mapPartHas, mapPartSet, mapPartReset, mapPartsGone, newTalkScreen, talkValue, talkPaged, kpartOf, kpartColors, tpartOf, tpartCorners, timerPaged, removeApart,
  isDeck, deckScreen, deckFaces, homeFace, pickFace, faceToHome, moveFace,
} from './state.js';
import { thumb } from './previews.js';
import {
  SHADE_OWN, shadeItems, shadeStatus, ownItems, applyPreset, builtinPresets, presetOf, convertItems, sideNow, freeSpot, glyph, QS_ICONS, arcBox, intoGlass,
  QS_ACTIONS, QS_PIECES, PIECE_ICON, SHAPES, SLIDER_LOOKS, BRANDS, pagesOf as qsPagesOf, editPage, setEditPage, onPage, fromLines, iconFromFile, ownPicture,
  marksOf, MARK_SIZE,
} from './shade.js';
import { openWifi, needWifi } from './wifi.js';
import { made, pieces, pieceOf, layerPieces, fits as pieceFits, pieceName, pieceAbout, say, valueOf, troubleOf, placeOf, newPiece, copyPiece, openFolder } from './pieces.js';
import { clipsGroup, streamGroup } from './video.js';
import { T, RU } from './i18n.js';

// A layer's icon: its kind's (a part of Dot flow's face — its part's)
const PART_ICON = { clock: 'clock', date: 'date', weather: 'weather', battery: 'battery', steps: 'steps', heart: 'flow', next: 'date', run: 'battery' };
const iconOf = (l) => ICON[l.type === 'fpart' ? PART_ICON[l.part] || 'flow' : l.type === 'vpart' ? (vpartOf(l)[3] ? 'title' : 'vacuum')
  : l.type === 'tpart' ? (tpartOf(l)[3] === 'text' ? 'title' : 'timer') : l.type === 'kpart' ? (kpartOf(l)[3] === 'text' ? 'title' : 'talk') : l.type === 'mpart' ? (MAP_TEXTS.has(l.part) ? 'title' : 'gpsmap') : l.type] || ICON.vacuum;

// What a tile adds, made apart from the project (for its picture): layers on a screen of their own
const apart = (parts) => () => {
  const s = { id: 'pv', layers: [] };
  for (const [kind, look] of parts) s.layers.push(newLayer(kind, look, s));
  return s.layers;
};

const $ = (id) => document.getElementById(id);
const h = (tag, attrs = {}, ...kids) => {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === undefined || v === null || v === false) continue;
    if (k === 'class') e.className = v;
    else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
    else if (k === 'html') e.innerHTML = v;
    else e.setAttribute(k, v === true ? '' : v);
  }
  for (const k of kids) if (k != null) e.append(k);
  return e;
};

const ICON = {
  clock: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="6"/><path d="M8 4.8V8l2.2 1.4"/></svg>',
  // the Radio's parts (Layers → Radio)
  rtime: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="6"/><path d="M8 4.8V8l2.2 1.4"/></svg>',
  rname: '<svg viewBox="0 0 16 16"><path d="M3 4h10M8 4v8.5"/></svg>',
  rsong: '<svg viewBox="0 0 16 16"><path d="M6 12V3.5l7-1.5v8.5"/><circle cx="4.3" cy="12" r="1.8"/><circle cx="11.3" cy="10.5" r="1.8"/></svg>',
  rbtn: '<svg viewBox="0 0 16 16"><path d="M5 3.5h6M5 6h6"/><path d="M3 10.5h10M3.5 13h9"/></svg>',
  rline: '<svg viewBox="0 0 16 16"><path d="M8 2.5v11"/></svg>',
  rrays: '<svg viewBox="0 0 16 16"><path d="M2 5.5h2.5M2 8h4M2 10.5h3M14 5.5h-3M14 8h-2M14 10.5h-3.5"/></svg>',
  rplay: '<svg viewBox="0 0 16 16"><path d="M3 9.5h10c0 2.2-2.2 4-5 4s-5-1.8-5-4z"/><path d="M7 2.8v3.4l2.7-1.7z"/></svg>',
  // the clock of sixteen looks (Layers → Clock: Hairline, LCD, Sport…) — a clock as the big one's
  sclock: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="6"/><path d="M8 4.8V8l2.2 1.4"/></svg>',
  watch: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="4.3"/><path d="M6 3.9 6.5 1.5h3l.5 2.4M6 12.1l.5 2.4h3l.5-2.4M8 6v2l1.3.8"/></svg>',
  widgets: '<svg viewBox="0 0 16 16"><rect x="2" y="2" width="5" height="5" rx="1.3"/><rect x="2" y="9" width="5" height="5" rx="1.3"/><rect x="9" y="9" width="5" height="5" rx="1.3"/><path d="M11.5 1.5 14 4l-2.5 2.5L9 4z"/></svg>',
  stack: '<svg viewBox="0 0 16 16"><path d="M8 2 14 5.2 8 8.4 2 5.2z"/><path d="M2 8.1 8 11.3 14 8.1"/><path d="M2 11 8 14.2 14 11"/></svg>',
  apps: '<svg viewBox="0 0 16 16"><circle cx="4" cy="4" r="1.6"/><circle cx="8" cy="4" r="1.6"/><circle cx="12" cy="4" r="1.6"/><circle cx="4" cy="8" r="1.6"/><circle cx="8" cy="8" r="1.6"/><circle cx="12" cy="8" r="1.6"/><circle cx="4" cy="12" r="1.6"/><circle cx="8" cy="12" r="1.6"/><circle cx="12" cy="12" r="1.6"/></svg>',
  date: '<svg viewBox="0 0 16 16"><rect x="2.5" y="3.5" width="11" height="10" rx="2"/><path d="M2.5 6.5h11M5.5 2v3M10.5 2v3"/></svg>',
  weather: '<svg viewBox="0 0 16 16"><path d="M4.5 12.5h7a2.5 2.5 0 0 0 0-5 3.5 3.5 0 0 0-6.8.6A2.2 2.2 0 0 0 4.5 12.5z"/></svg>',
  stars: '<svg viewBox="0 0 16 16"><path d="M6 2.5l.9 2.3 2.3.9-2.3.9L6 8.9l-.9-2.3-2.3-.9 2.3-.9zM11.5 8l.6 1.4 1.4.6-1.4.6-.6 1.4-.6-1.4-1.4-.6 1.4-.6zM4.5 11.5h0M13 3.5h0" /></svg>',
  parrot: '<svg viewBox="0 0 16 16"><path d="M11 5.2a3.4 3.4 0 0 0-6.3 1.6c0 .6.1 1.1.4 1.6L2 13l4.4-2a4.6 4.6 0 0 0 6.1-4.2"/><path d="M11 5.2l2.6.8-2 2"/><circle cx="8.9" cy="5.6" r=".5"/></svg>',
  steps: '<svg viewBox="0 0 16 16"><path d="M4.6 2.2c1.5 0 2.2 1.6 2.2 3.4S6 8.8 4.6 8.8 2.6 7.3 2.6 5.5s.6-3.3 2-3.3zM3.2 10.6h2.9l-.2 1.6a1.3 1.3 0 0 1-2.6 0zM11.4 4.8c1.4 0 2 1.5 2 3.3s-.6 3.3-2 3.3-2.2-1.4-2.2-3.2.7-3.4 2.2-3.4zM10 13.2h2.9l-.2 1.4a1.3 1.3 0 0 1-2.6 0z"/></svg>',
  curve: '<svg viewBox="0 0 16 16"><path d="M2.5 7.5a6.5 6.5 0 0 1 11 0M4.5 10.5a4 4 0 0 1 7 0"/></svg>',
  stepring: '<svg viewBox="0 0 16 16"><path d="M8 2a6 6 0 1 1-5.7 7.9"/></svg>',
  batring: '<svg viewBox="0 0 16 16"><path d="M8 2a6 6 0 1 1-5.7 7.9"/><rect x="6.2" y="6" width="3.6" height="5" rx=".8"/><path d="M7.2 5.2h1.6"/></svg>',
  weekarc: '<svg viewBox="0 0 16 16"><circle cx="8" cy="5" r="2"/><path d="M2.5 9.5h.01M5 6.5h.01M11 6.5h.01M13.5 9.5h.01"/></svg>',
  infoline: '<svg viewBox="0 0 16 16"><path d="M2.5 8h3M7.5 8h6"/></svg>',
  forecast: '<svg viewBox="0 0 16 16"><path d="M3 11a2 2 0 0 1 .4-4 3 3 0 0 1 5.8.9A1.6 1.6 0 1 1 9.6 11z"/><path d="M11.5 3.5v1M14 6h-1M13.3 4.2l-.7.7"/></svg>',
  dateframe: '<svg viewBox="0 0 16 16"><path d="M4 4.5h8M4 11.5h8M6 2.5h4M6 13.5h4"/></svg>',
  dotclock: '<svg viewBox="0 0 16 16"><path d="M3 5h.01M3 8h.01M3 11h.01M6 5h.01M6 11h.01M8 6.5h.01M8 9.5h.01M10 5h.01M10 8h.01M10 11h.01M13 5h.01M13 8h.01M13 11h.01"/></svg>',
  wface: '<svg viewBox="0 0 16 16"><rect x="2" y="3" width="12" height="10" rx="3.5"/><path d="M5 8h2.2M9 8h2M5 10.5h6"/></svg>',  // (Watch faces: the watch held wide, its lines)
  mappick: '<svg viewBox="0 0 16 16"><circle cx="8" cy="7" r="3.8"/><path d="M1.6 4.5v5M14.4 4.5v5M6 13.5h.01M8 13.5h.01M10 13.5h.01"/></svg>',  // (the map's pickers)
  gpsmap: '<svg viewBox="0 0 16 16"><path d="M2.5 4 6 2.5l4 1.5 3.5-1.5v9.5L10 13.5 6 12l-3.5 1.5z"/><path d="M6 2.5V12M10 4v9.5"/></svg>',  // (Maps: a folded map)
  presence: '<svg viewBox="0 0 16 16"><path d="M2.5 7.5 8 3l5.5 4.5V13h-11z"/><circle cx="6.2" cy="9.6" r="1.1"/><circle cx="9.8" cy="9.6" r="1.1"/></svg>',  // (Presence: a house, two people)
  agent: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="6"/><path d="M5.8 7h.01M10.2 7h.01M5.9 10c1.2 1 3 1 4.2 0"/></svg>',
  talk: '<svg viewBox="0 0 16 16"><path d="M3 4.5h10a1.5 1.5 0 0 1 1.5 1.5v4a1.5 1.5 0 0 1-1.5 1.5H8l-3 2.5v-2.5H3A1.5 1.5 0 0 1 1.5 10V6A1.5 1.5 0 0 1 3 4.5z"/><path d="M5 8h.01M8 8h.01M11 8h.01"/></svg>',
  dev: '<svg viewBox="0 0 16 16"><path d="M5.5 4.5 2 8l3.5 3.5M10.5 4.5 14 8l-3.5 3.5M9.2 3 6.8 13"/></svg>',  // (Development: what is being tried)
  flow: '<svg viewBox="0 0 16 16"><path d="M2.5 5.5h.01M4.5 4h.01M6.5 5h.01M3.5 8h.01M5.5 7.2h.01M8 8h.01M10 9h.01M12 7.5h.01M13.5 9.5h.01M11.5 11h.01M9.5 12h.01M7.5 11.2h.01"/><path d="M5 10.5c1.5-.8 3-.8 4.5 0" opacity=".5"/></svg>',
  liquid: '<svg viewBox="0 0 16 16"><path d="M8 2.5c2.2 2.9 4 5.1 4 7.2a4 4 0 0 1-8 0c0-2.1 1.8-4.3 4-7.2Z"/><path d="M6.3 10.2a1.8 1.8 0 0 0 1.6 1.6" opacity=".6"/></svg>',
  focus: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="2.2"/><circle cx="8" cy="8" r="5.2" opacity=".45"/></svg>',
  glow: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="2.4"/><path d="M3 6h.01M4.5 3.6h.01M12.2 4.2h.01M13 9h.01M11 12.4h.01M4 11.6h.01" opacity=".6"/></svg>',
  focus2: '<svg viewBox="0 0 16 16"><circle cx="6" cy="8" r="1.8"/><circle cx="10.5" cy="8" r="1.8"/><circle cx="8" cy="8" r="5.6" opacity=".45"/></svg>',
  land: '<svg viewBox="0 0 16 16"><path d="M4.5 11.5h7"/><path d="M8 2.5h.01M5.5 4.5h.01M10.5 4.5h.01M8 6.5h.01M6.5 8.6h.01M9.5 8.6h.01" opacity=".6"/></svg>',
  morph: '<svg viewBox="0 0 16 16"><path d="M3 5h.01M5 3.4h.01M7.5 3h.01M4 7.5h.01M6 6h.01M3.5 10h.01M10 7h.01M12 6h.01M13 8.5h.01M11 9.5h.01M12.5 11.5h.01M9.5 12h.01"/></svg>',
  wxdigits: '<svg viewBox="0 0 16 16"><path d="M1.5 6a2 2 0 1 1 3.4 1.4L1.5 12h4M10 12V4L7.5 9.5H12"/><circle cx="14" cy="4.5" r="1.2"/></svg>',
  wxcurve: '<svg viewBox="0 0 16 16"><path d="M1.5 11c2-4 3.5-6 5.5-6s2.5 3 4.5 3 2.5-1.5 3-2.5M1.5 14h13"/></svg>',
  wxbaro: '<svg viewBox="0 0 16 16"><path d="M2.5 11a5.5 5.5 0 1 1 11 0M8 11l3-4"/><circle cx="8" cy="11" r="1"/></svg>',
  wxwear: '<svg viewBox="0 0 16 16"><path d="M5.5 2.5L2 4.5l1.5 3 1.5-.8v6.8h6V6.7l1.5.8 1.5-3-3.5-2a2.6 2.6 0 0 1-5 0z"/></svg>',
  wxbuddy: '<svg viewBox="0 0 16 16"><path d="M4 12.5a2.5 2.5 0 0 1-.2-5A4 4 0 0 1 11.6 6a3.2 3.2 0 0 1 .4 6.5z"/><path d="M6.5 9.5h.01M9.5 9.5h.01"/></svg>',
  wxpixel: '<svg viewBox="0 0 16 16"><path d="M3 3h3v3H3zM7 7h3v3H7zM11 3h2v2h-2zM2.5 12.5h11"/></svg>',
  wxweek: '<svg viewBox="0 0 16 16"><path d="M3 6v6M6.5 4v7M10 7v6M13.5 5v5"/></svg>',
  stnum: '<svg viewBox="0 0 16 16"><path d="M3 12V4l-1.5 1.2M6.5 5.5a2 2 0 1 1 3.2 1.6L6.5 12h3.6M12 4.5h2.3l-1.6 2.6a1.9 1.9 0 1 1-1.6 3"/></svg>',
  stcap: '<svg viewBox="0 0 16 16"><path d="M2.5 6.5h11M2.5 9.5h7"/></svg>',
  stfoot: '<svg viewBox="0 0 16 16"><path d="M3 11.5h10M5.5 8.5h5"/></svg>',
  stchart: '<svg viewBox="0 0 16 16"><path d="M3 13V9M6.3 13V5M9.7 13V7.5M13 13V3.5"/></svg>',
  arc: '<svg viewBox="0 0 16 16"><path d="M2.5 10a5.5 5.5 0 0 1 11 0M8 4.5v2"/></svg>',
  city: '<svg viewBox="0 0 16 16"><path d="M8 14s-4.5-4.2-4.5-7.5a4.5 4.5 0 0 1 9 0C12.5 9.8 8 14 8 14z"/><circle cx="8" cy="6.5" r="1.6"/></svg>',
  wxicon: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="2.8"/><path d="M8 1.8v1.5M8 12.7v1.5M1.8 8h1.5M12.7 8h1.5M3.6 3.6l1 1M11.4 11.4l1 1M3.6 12.4l1-1M11.4 4.6l1-1"/></svg>',
  wxtemp: '<svg viewBox="0 0 16 16"><path d="M6.5 9.6V3.5a1.5 1.5 0 0 1 3 0v6.1a3 3 0 1 1-3 0z"/></svg>',
  feels: '<svg viewBox="0 0 16 16"><path d="M5 9.6V3.5a1.5 1.5 0 0 1 3 0v6.1a3 3 0 1 1-3 0z"/><path d="M10.5 5.5c.9-.7 1.8-.7 2.7 0M10.5 8.5c.9-.7 1.8-.7 2.7 0"/></svg>',
  wxhilo: '<svg viewBox="0 0 16 16"><path d="M5 13V3M2.8 5.2 5 3l2.2 2.2M11 3v10M8.8 10.8 11 13l2.2-2.2"/></svg>',
  hourly: '<svg viewBox="0 0 16 16"><rect x="1.5" y="4.5" width="13" height="7" rx="3.5"/><path d="M5 8h0M8 8h0M11 8h0" stroke-width="2.4"/></svg>',
  dots: '<svg viewBox="0 0 16 16"><path d="M3 10.5h0M6.3 11.8h0M9.7 11.8h0M13 10.5h0" stroke-width="2.6"/></svg>',
  rain: '<svg viewBox="0 0 16 16"><path d="M4.5 10h7a2.5 2.5 0 0 0 0-5 3.5 3.5 0 0 0-6.8.6A2.2 2.2 0 0 0 4.5 10z"/><path d="M6 12.3l-.6 1.4M9 12.3l-.6 1.4M12 12.3l-.6 1.4"/></svg>',
  newScreen: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.8"/><path d="M8 5.5v5M5.5 8h5"/></svg>',
  whole: '<svg viewBox="0 0 16 16"><rect x="2.5" y="2.5" width="4.5" height="4.5" rx="1"/><rect x="9" y="2.5" width="4.5" height="4.5" rx="1"/><rect x="2.5" y="9" width="4.5" height="4.5" rx="1"/><rect x="9" y="9" width="4.5" height="4.5" rx="1"/></svg>',
  empty: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.8" stroke-dasharray="2.3 2"/></svg>',
  home: '<svg viewBox="0 0 16 16"><path d="M2.5 7.5 8 3l5.5 4.5M4 6.5V13h8V6.5"/></svg>',
  screen: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.8"/></svg>',
  link: '<svg viewBox="0 0 16 16"><path d="M2.5 11.5C4 6 9 4 13.5 5.5M10.5 3.2l3 2.3-2.6 2.7"/></svg>',
  up: '<svg viewBox="0 0 16 16"><path d="M4 10l4-4 4 4"/></svg>',
  down: '<svg viewBox="0 0 16 16"><path d="M4 6l4 4 4-4"/></svg>',
  eye: '<svg viewBox="0 0 16 16"><path d="M1.5 8s2.4-4.5 6.5-4.5S14.5 8 14.5 8 12.1 12.5 8 12.5 1.5 8 1.5 8z"/><circle cx="8" cy="8" r="2"/></svg>',
  eyeOff: '<svg viewBox="0 0 16 16"><path d="M2 2l12 12M6.6 3.7A6.9 6.9 0 0 1 8 3.5C12.1 3.5 14.5 8 14.5 8a11 11 0 0 1-1.9 2.5M10.1 10.4A2 2 0 0 1 6.6 7.5M4.2 5.1A11 11 0 0 0 1.5 8S3.9 12.5 8 12.5a6.4 6.4 0 0 0 2.6-.6"/></svg>',
  trash: '<svg viewBox="0 0 16 16"><path d="M3 4.5h10M6.5 4.5V3h3v1.5M4.5 4.5l.6 8.5h5.8l.6-8.5"/></svg>',
  // a layer whose code is not here: an empty place for a piece
  apart: '<svg viewBox="0 0 16 16"><rect x="2.5" y="2.5" width="11" height="11" rx="2.5" stroke-dasharray="2.4 2.2"/></svg>',
  chev: '<svg viewBox="0 0 16 16"><path d="M6 3.5 10.5 8 6 12.5"/></svg>',
  plus: '<svg viewBox="0 0 16 16"><path d="M8 3v10M3 8h10"/></svg>',
  title: '<svg viewBox="0 0 16 16"><path d="M3.5 4h9M8 4v8.5"/></svg>',
  card: '<svg viewBox="0 0 16 16"><rect x="1.5" y="4" width="13" height="8" rx="4"/><circle cx="5.5" cy="8" r="1.6"/></svg>',
  edge: '<svg viewBox="0 0 16 16"><path d="M3 9.5h10c0 2.2-2.2 4-5 4s-5-1.8-5-4z"/></svg>',
  scroll: '<svg viewBox="0 0 16 16"><path d="M11.5 3.5a6 6 0 0 1 0 9" stroke-width="1.2" opacity=".5"/><path d="M13 6a6 6 0 0 1 0 4" stroke-width="2.2"/></svg>',
  gallery: '<svg viewBox="0 0 16 16"><rect x="2.5" y="2.5" width="11" height="4" rx="2"/><rect x="2.5" y="9.5" width="11" height="4" rx="2"/></svg>',
  functions: '<svg viewBox="0 0 16 16"><path d="M3 4.5h5M11 4.5h2M3 11.5h2M8 11.5h5"/><circle cx="9.5" cy="4.5" r="1.5"/><circle cx="6.5" cy="11.5" r="1.5"/></svg>',
  // System (the watch's functions: the fourth tile at the top of the left card): a chip
  system: '<svg viewBox="0 0 16 16"><rect x="4" y="4" width="8" height="8" rx="1.6"/><path d="M6.5 1.8V4M9.5 1.8V4M6.5 12v2.2M9.5 12v2.2M1.8 6.5H4M1.8 9.5H4M12 6.5h2.2M12 9.5h2.2"/></svg>',
  aod: '<svg viewBox="0 0 16 16"><path d="M13 9.6A5.5 5.5 0 1 1 6.4 3a4.3 4.3 0 0 0 6.6 6.6z"/></svg>',
  aodset: '<svg viewBox="0 0 16 16"><path d="M13 9.6A5.5 5.5 0 1 1 6.4 3a4.3 4.3 0 0 0 6.6 6.6z"/></svg>',  // (Always On's settings screen)
  updset: '<svg viewBox="0 0 16 16"><path d="M8 2.5v7.5M5 7l3 3 3-3"/><path d="M3 10.5v1.8c0 .7.5 1.2 1.2 1.2h7.6c.7 0 1.2-.5 1.2-1.2v-1.8"/></svg>',  // (Update's screen)
  themeset: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.5"/><path d="M8 2.5v11"/><path d="M8 5.2 12.6 5.2M8 8h5.4M8 10.8h4.6"/></svg>',  // (Theme's screen)
  facepick: '<svg viewBox="0 0 16 16"><path d="M8 2.2a5.8 5.8 0 1 0 0 11.6c.9 0 1.4-.6 1.4-1.3 0-.8-.6-1.1-.6-1.8 0-.6.5-1 1.1-1h1.5c1.5 0 2.4-1 2.4-2.3C13.8 4.5 11.2 2.2 8 2.2z"/><path d="M5 8.6h.01M5.9 5.6h.01M8.9 4.9h.01M11.3 6.5h.01"/></svg>',  // (Watch faces: a palette)
  lang: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.5"/><path d="M2.5 8h11M8 2.5c-2 2-2 9 0 11M8 2.5c2 2 2 9 0 11"/></svg>',  // (Language)
  theme: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.5"/><path d="M8 2.5v11"/><path d="M8 5.2 12.6 5.2M8 8h5.4M8 10.8h4.6"/></svg>',
  boot: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.8"/><circle cx="8" cy="8" r="2"/></svg>',
  pwr: '<svg viewBox="0 0 16 16"><path d="M8 2.5V8M4.6 4.6a4.8 4.8 0 1 0 6.8 0"/></svg>',
  display: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="2.6"/><path d="M8 1.8v1.6M8 12.6v1.6M1.8 8h1.6M12.6 8h1.6M3.6 3.6l1.1 1.1M11.3 11.3l1.1 1.1M3.6 12.4l1.1-1.1M11.3 4.7l1.1-1.1"/></svg>',
  music: '<svg viewBox="0 0 16 16"><path d="M6 12V3.5l7-1.5v8.5"/><circle cx="4.3" cy="12" r="1.8"/><circle cx="11.3" cy="10.5" r="1.8"/></svg>',
  games: '<svg viewBox="0 0 16 16"><rect x="1.8" y="4.5" width="12.4" height="7" rx="3.5"/><path d="M5 6.6v2.8M3.6 8h2.8"/><circle cx="10.4" cy="7.2" r=".6"/><circle cx="11.8" cy="8.8" r=".6"/></svg>',
  snkdots: '<svg viewBox="0 0 16 16"><path d="M3 13h4v-4h6V3"/></svg>',
  snkspace: '<svg viewBox="0 0 16 16"><path d="M3 13h4v-4h6V3"/></svg>',
  snkiso: '<svg viewBox="0 0 16 16"><path d="M3 13h4v-4h6V3"/></svg>',
  recorder: '<svg viewBox="0 0 16 16"><rect x="5.8" y="1.8" width="4.4" height="7.6" rx="2.2"/><path d="M3.6 7.6a4.4 4.4 0 0 0 8.8 0M8 12v2.2"/></svg>',
  // Pomodoro: a ring with a part of it gone, a hand
  pomodoro: '<svg viewBox="0 0 16 16"><path d="M8 2.2a5.8 5.8 0 1 1-5.4 3.7"/><path d="M8 5v3l2 1.4M6.6 1.4h2.8"/></svg>',
  timer: '<svg viewBox="0 0 16 16"><path d="M4 1.8h8M4 14.2h8M5 1.8c0 3.4 6 3.4 6 6.2s-6 2.8-6 6.2M11 1.8c0 3.4-6 3.4-6 6.2s6 2.8 6 6.2"/></svg>',
  // Vacuum: a robot vacuum seen from above — its body, the lidar, the bumper's slit
  vacuum: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="6.2"/><circle cx="8" cy="6" r="1.8"/><path d="M5.6 10.6h4.8"/></svg>',
  // The Tools shelf: a wrench
  tools: '<svg viewBox="0 0 16 16"><path d="M10.4 2a3.4 3.4 0 0 0-3.2 4.5L2.4 11.3a1.3 1.3 0 0 0 1.9 1.9l4.8-4.8A3.4 3.4 0 0 0 13.6 5l-2 2-1.8-.6-.6-1.8 2-2a3.4 3.4 0 0 0-.8-.6z"/></svg>',
  video: '<svg viewBox="0 0 16 16"><rect x="1.8" y="3.2" width="12.4" height="9.6" rx="2"/><path d="M6.6 6v4l3.4-2z"/></svg>',
  radio: '<svg viewBox="0 0 16 16"><rect x="1.8" y="5.4" width="12.4" height="8.4" rx="2"/><path d="M4 5.4l7.4-3.4"/><circle cx="10.6" cy="9.6" r="1.8"/><path d="M4.4 8.2h2.6M4.4 10.8h2.6"/></svg>',
  // The quick settings panel: a sheet pulled down from the top edge, a slider and switches on it
  shade: '<svg viewBox="0 0 16 16"><path d="M1.8 2.2h12.4v7.2a2 2 0 0 1-2 2H3.8a2 2 0 0 1-2-2z"/><path d="M4.2 5.2h4.6M10.8 5.2h1M6.6 13.8h2.8"/></svg>',
  battery: '<svg viewBox="0 0 16 16"><rect x="1.5" y="5" width="11.5" height="6" rx="1.6"/><path d="M14.5 7v2M3.6 7.2v1.6M5.6 7.2v1.6"/></svg>',
  // About: a chip; its screen — a chart; Power — a plug's bolt in a ring
  devcard: '<svg viewBox="0 0 16 16"><rect x="4" y="4" width="8" height="8" rx="1.6"/><path d="M6.2 1.8v2.2M9.8 1.8v2.2M6.2 12v2.2M9.8 12v2.2M1.8 6.2h2.2M1.8 9.8h2.2M12 6.2h2.2M12 9.8h2.2"/></svg>',
  device: '<svg viewBox="0 0 16 16"><path d="M2 12.5l3.2-4 2.6 2.2 3.4-5.2 2.8 3.2"/><path d="M2 14.2h12"/></svg>',
  charge: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="6.2"/><path d="M8.8 4.2 6.2 8.4h3.4l-2.4 3.6"/></svg>',
  about: '<svg viewBox="0 0 16 16"><rect x="4" y="4" width="8" height="8" rx="1.6"/><path d="M6.2 1.8v2.2M9.8 1.8v2.2M6.2 12v2.2M9.8 12v2.2M1.8 6.2h2.2M1.8 9.8h2.2M12 6.2h2.2M12 9.8h2.2"/></svg>',
  buttons: '<svg viewBox="0 0 16 16"><circle cx="7" cy="8" r="5.3"/><path d="M14 4.6v1.8M14 9.6v1.8"/></svg>',
  tap: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="2.3"/><path d="M3.6 5.2a5.2 5.2 0 0 1 8.8 0M3.6 10.8a5.2 5.2 0 0 0 8.8 0" opacity=".55"/></svg>',
  raise: '<svg viewBox="0 0 16 16"><path d="M3.5 12.5c0-4.6 3-7.6 7.4-7.6M8.8 2.8l2.4 2.1-2.4 2.1"/></svg>',
  wifi: '<svg viewBox="0 0 16 16"><path d="M1.6 6.2a9.2 9.2 0 0 1 12.8 0M3.7 8.4a6.2 6.2 0 0 1 8.6 0M5.8 10.6a3.2 3.2 0 0 1 4.4 0"/><circle cx="8" cy="12.9" r=".6"/></svg>',
  bt: '<svg viewBox="0 0 16 16"><path d="M4.8 5.2l6 5.6L8 13.3V2.7l2.8 2.5-6 5.6"/></svg>',
  rx: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="1.4"/><path d="M4.9 11.1a4.4 4.4 0 0 1 0-6.2M11.1 4.9a4.4 4.4 0 0 1 0 6.2M2.9 13.1a7.2 7.2 0 0 1 0-10.2M13.1 2.9a7.2 7.2 0 0 1 0 10.2"/></svg>',
  app: '<svg viewBox="0 0 16 16"><rect x="4.4" y="1.8" width="7.2" height="12.4" rx="1.8"/><path d="M7.2 12h1.6"/></svg>',
  // Phone (the pairing screen): a phone and the link's two waves
  phone: '<svg viewBox="0 0 16 16"><rect x="2.6" y="2.2" width="6.4" height="11.6" rx="1.6"/><path d="M5.2 11.8h1.2M11 6a2.8 2.8 0 0 1 0 4M12.8 4.4a5 5 0 0 1 0 7.2"/></svg>',
  // Watch (the room receiver's watch): the watch standing and the air it is heard by
  wlink: '<svg viewBox="0 0 16 16"><rect x="2.4" y="4" width="7" height="8" rx="2"/><path d="M4 4V2.4h3.8V4M4 12v1.6h3.8V12M11.6 6.2a2.6 2.6 0 0 1 0 3.6M13.2 4.6a4.8 4.8 0 0 1 0 6.8"/></svg>',
  wx: '<svg viewBox="0 0 16 16"><path d="M4.6 12.6h6.6a2.7 2.7 0 0 0 .2-5.4 3.6 3.6 0 0 0-6.9.9 2.3 2.3 0 0 0 .1 4.5z"/><path d="M11.6 3.2l.6-1M13.6 5l1-.5"/></svg>',
  lock: '<svg viewBox="0 0 16 16"><rect x="3.5" y="7" width="9" height="6.5" rx="1.5"/><path d="M5.5 7V5.3a2.5 2.5 0 0 1 5 0V7"/></svg>',
  refresh: '<svg viewBox="0 0 16 16"><path d="M13 8a5 5 0 1 1-1.6-3.7M13 2.8v2.7h-2.7"/></svg>',
  check: '<svg viewBox="0 0 16 16"><path d="M3.5 8.5l3 3 6-7"/></svg>',
  pen: '<svg viewBox="0 0 16 16"><path d="M3 13h2.3l6.9-6.9-2.3-2.3L3 10.7zM8.6 4.8l2.5 2.5"/></svg>',
  saved: '<svg viewBox="0 0 16 16"><path d="M4.5 2.5h7v11L8 10.8l-3.5 2.7z"/></svg>',
  info: '<svg viewBox="0 0 16 16"><circle cx="8" cy="8" r="5.8"/><path d="M8 7.4v3.4"/><circle cx="8" cy="5.1" r=".55" fill="currentColor" stroke="none"/></svg>',
};
// Wi-Fi's strength: n of its 3 arcs lit (the board's dBm: -60 and up — 3, -75 and up — 2)
const signal = (rssi) => {
  const n = rssi == null ? 3 : rssi >= -60 ? 3 : rssi >= -75 ? 2 : 1;
  return `<svg class="sig" viewBox="0 0 16 16"><path${n < 3 ? ' class="off"' : ''} d="M1.6 6.2a9.2 9.2 0 0 1 12.8 0"/><path${n < 2 ? ' class="off"' : ''} d="M3.7 8.4a6.2 6.2 0 0 1 8.6 0"/><path d="M5.8 10.6a3.2 3.2 0 0 1 4.4 0"/><circle cx="8" cy="12.9" r=".6"/></svg>`;
};

// ---------- Elements: three folders at the top of the left card, under its head — Faces, Layers, App: equal low tiles,
// an icon over the name, under the heading ADD and how many they hold in all; past a line the fourth tile, System — its
// heading says how many functions are on (6 Nov 2026, web/mockups/panels.html, variants 3 and 7; 11 Nov 2026 —
// web/mockups/fnname.html). The open one's content shows to the
// right of the card, over the field (it moves nothing): its categories in a column — an icon, a name, how many — and the
// chosen one's tiles beside them, three in a row (each folder's chosen category is kept: localStorage 'popka.cat'). A
// tile of an element: drag it onto a screen, or click — onto the active screen, at its place on HaloWatch. A tile of a
// screen: a new screen to the right on the map. The content stays open after a tile is used (11 Nov 2026, the user's
// word: pick several in a row; its "on the watch" marks follow — refreshShelf); it closes (folding back to the left) by
// its folder again, Esc or a click anywhere else
const FOLDERS = [
  { id: 'faces', name: 'Home', icon: 'screen', title: 'Your saved faces and the layers for a watch face' },
  { id: 'face', name: 'Layers', icon: 'stack', title: 'Layers for a watch face: clocks, dates, weather, steps, battery, backgrounds' },  // (Widgets until 6 Nov 2026)
  { id: 'app', name: 'App', icon: 'widgets', title: 'Apps: Gallery, Display, Battery, Power, About, Music, Recorder, Weather, Steps, games — each its own screen' },
];
const FACE_SUB = 'HaloWatch\'s watch face: the date, the clock and the weather pill — becomes the watch face in place of the one before';
// Where a straight line stands on a rectangle (widgets: the angle, as on the round watch's four sides)
const LINE_PLACES = [['-90', 'Top left'], ['0', 'Top'], ['90', 'Top right'], ['-150', 'Bottom left'], ['180', 'Bottom'], ['150', 'Bottom right'], ['-100', 'Left side'], ['100', 'Right side']];
const SCREEN_CARDS = {
  fwhole: { name: 'HaloWatch', icon: 'whole', kind: 'face', sub: FACE_SUB },
  fours: { name: 'Four sides', icon: 'whole', kind: 'foursides', sub: 'The clock, and the weekday, the date, the weather and the steps along the four sides — becomes the watch face in place of the one before' },
  fempty: { name: 'Empty', icon: 'empty', kind: 'blankface', sub: 'An empty watch face: nothing on it — put on it what you like (Layers) — in place of the one before' },
  fscreen: { name: 'Watch face', icon: 'clock', kind: 'face', sub: FACE_SUB },
  gscreen: { name: 'Gallery', icon: 'gallery', kind: 'gallery', get sub() {  // (the project's swipes: up or to the left)
    return ROUND ? T`A new gallery: the title, the top clock, one card and More; ${swipeWords()} on the face opens it`
      : T`A new gallery: the title, the time and a card; ${swipeWords()} on the home screen opens it`;
  } },
  empty: { name: 'Empty', icon: 'empty', kind: 'empty', sub: 'A blank screen' },
};
if (!ROUND) {
  SCREEN_CARDS.fwhole.name = 'Status line';
  SCREEN_CARDS.fwhole.sub = 'The date and the weather along the top, a big clock in the middle — becomes the home screen in place of the one before';
  SCREEN_CARDS.fours.sub = 'The clock, and the weekday, the date, the weather and the city along the four sides — becomes the home screen in place of the one before';
}
// A folder's tiles by category (the column at the left of its content: a click shows that category's tiles)
// Watch face parts (wface.h) of one shelf: Clock, Date, Weather, Battery, Decor, Backgrounds; after a part — the same one
// shown its other ways (the hours alone, the weekday alone …)
const wfShelf = (shelf) => WFACE_PARTS.filter((q) => q[5] === shelf).flatMap(([k]) => [k, ...WFACE_MORE.filter((m) => m[2] === k).map(([m]) => m)]).map((k) => 'pWf' + k);
const DEV = 'Development';
const SHELVES = {
  faces: [
    { name: 'Built-in', icon: 'watch', items: ['fwhole', 'fours', 'fempty'] },
    { name: 'Saved', icon: 'saved', items: [] },  // (the project's own faces and Add: savedFaces)
  ],
  face: [
    { name: 'Clock', icon: 'clock', items: ['clock', 'pDotClock', ...CLOCK_LOOKS.map(([k]) => 'pc' + k[0].toUpperCase() + k.slice(1)), ...wfShelf('clock')] },
    { name: 'Date', icon: 'date', items: ['date', 'pDateArc', 'pWeekday', 'pDayMonth', 'pWeek', 'pDateFrame', ...wfShelf('date')] },
    { name: 'Weather', icon: 'weather', items: ['weather', 'pWxArc', 'pForecast', ...WXW, ...wfShelf('weather')] },
    { name: 'Steps', icon: 'steps', items: ['steps', 'pStepsRing', 'pStepsArc'] },
    { name: 'Battery', icon: 'battery', items: ['pBatRing', 'pBatArc', ...wfShelf('battery')] },
    { name: 'Combined', icon: 'infoline', items: ['pDateSteps', 'pInfoWords', 'pInfoShort', 'pInfoIcons'] },  // (several at once)
    { name: 'Backgrounds', icon: 'stars', items: ['stars', 'parrot', ...wfShelf('backgrounds')] },
    { name: 'Decor', icon: 'wface', items: wfShelf('decor') },  // (wface.h: a style's small pieces — tabs, a status line)
    { name: 'Presence', icon: 'presence', items: ['pPresList', 'pPresRails', 'pPresTable'] },  // (presence.h: who is home, a look each)
    { name: 'Agent', icon: 'agent', items: ['pAgentFace', 'pAgentOrb', 'pAgentMorph', 'pAgentMorphFace'] },  // (agent.h: a look each, its moods in the panel; morph.h)
    // What is being tried (20 Dec 2026, the user's word: "this shelf is always there, on every board"): what people make,
    // a folder each in development/ (pieces.js), and + New — also when there is nothing in it yet (shelfCats)
    { name: DEV, icon: 'dev', items: [] },
    // the Radio's main screen's parts: onto its screen only (state.js allowedOn)
    { name: 'Radio', icon: 'radio', items: ['rtime', 'rname', 'rsong', 'rbtn', 'rline', 'rrays', 'rplay'] },
  ],
  app: [
    { name: 'Gallery', icon: 'gallery', items: ['gscreen', 'display', 'aodset', 'themeset', 'updset', 'battery', 'charge', 'about', 'phone', 'wlink'] },  // (Watch: only with System → Receiver on)  // (Phone: only with System → App on — fits)
    { name: 'Watch faces', icon: 'facepick', items: WFACE_FACES.map(([k]) => k) },  // (whole faces of wface.h's parts, changed on the watch: facepick.h — the 2.06 held wide)
    { name: 'Shade', icon: 'shade', items: ROUND ? ['shWear'] : ['shFull', 'shDual', 'shCorner', 'shStrip'] },  // (the home's quick settings: SHADES)
    { name: 'Media', icon: 'music', items: ['music', 'recorder', 'radio', 'video'] },
    { name: 'Info', icon: 'info', items: ['wxscreen', 'stepscreen'] },
    { name: 'Games', icon: 'games', items: ['snkdots', 'snkspace', 'snkiso'] },  // (in the Games gallery: toGames)
    { name: 'Tools', icon: 'tools', items: ['pomodoro', 'timer', 'vacuum'] },
    { name: 'Agent', icon: 'talk', items: ['talk'] },  // (talk.h: onto the home, one — a finger held on the face asks it)  // (Pomodoro: every board's — a rectangle's in its shorter side's square)
  ],
};
// Tried before the folders came, their code in the firmware itself (Dot flow — flow.h; Liquid, Focus, Focus 2.0, Glow, Landing — shift.h)
// The GPS map (gpsmap.h): the round AMOLED 1.75 G (made on it) and 1.75C. The 1.43C builds too (18 Dec 2026), held
// back till someone tries it on the board (the user's word). The 7-inch P4, held wide: 24 Dec 2026
if (['amoled175g', 'amoled175'].includes(BOARD.id) || (BOARD.id === 'p4lcd7' && !HIDDEN.has('gpsmap'))) SHELVES.face.push({ name: 'Maps', icon: 'gpsmap', items: ['gpsmap'] });
// A face part or piece not put in a category yet (a new one) — in "More" at the end of Face, never lost
{
  const placed = new Set([...SHELVES.face.flatMap((c) => c.items), ...WFACE_FACES.map(([k]) => k)]);
  const rest = [...Object.keys(KINDS).filter((k) => KINDS[k].group === 'face'), ...Object.keys(FACE_PRESETS)].filter((k) => !placed.has(k));
  if (rest.length) SHELVES.face.push({ name: 'More', icon: 'plus', items: rest });
}
// One folder, Home, on every board (2 Dec 2026 for PopkaWatch, 13 Dec 2026 for all — the user's word): its icon the
// board's screen; in it Saved at the top, then the Built-in faces (a PopkaWatch project hides them: HIDDEN), then every
// Layers category (no Layers folder of its own; the passports' old "faces_name" is no longer read)
SHELVES.faces = [SHELVES.faces.find((c) => c.name === 'Saved'), SHELVES.faces.find((c) => c.name === 'Built-in'), ...SHELVES.face];
ICON.piece = ICON.dev;
ICON.screen = `<svg viewBox="0 0 16 16">${screenIcon()}</svg>`;
FOLDERS.splice(FOLDERS.findIndex((f) => f.id === 'face'), 1);
// Each folder's chosen category — kept after a restart
const catOf = (() => { try { return JSON.parse(localStorage.getItem('popka.cat')) || {}; } catch { return {}; } })();
let shelf = '', paletteStage = null;  // the open folder

// The pieces of development/ on these shelves (pieces.js): Development has them all, but a ready one with a shelf of its
// own in its piece.json ("stage": "ready", "shelf": "Clock") stands there. A tile's key — dev:<its id>
const ownShelf = (p) => p.stage === 'ready' && p.shelf !== DEV && SHELVES.face.some((c) => c.name === p.shelf);
const pieceKeys = (cat) => (SHELVES.face.includes(cat) ? layerPieces().filter((p) => pieceFits(p) && (ownShelf(p) ? p.shelf : DEV) === cat.name).map((p) => 'dev:' + p.id) : []);
const tile = (stage, key, i) => onWatch(key.startsWith('dev:') ? pieceCard(stage, pieceOf(key.slice(4))) : SCREEN_CARDS[key] ? screenCard(stage, key, i) : SECTIONS[key] ? sectionCard(stage, key)
  : SHADES[key] ? shadeCard(stage, key) : FACE_PRESETS[key] ? presetCard(stage, key) : elementCard(stage, key), placesOf(key));
// The quick settings panel's looks (App → Shade): a tile each, it puts the panel on the home in place of another one
const SHADES = Object.fromEntries(SHADE_LOOKS.map(([look, name]) => ['sh' + look[0].toUpperCase() + look.slice(1), { look, name }]));

// What is on the watch already (6 Nov 2026, variant 5 of web/mockups/added.html): a tile whose element is in the project
// gets a green chip on its picture's lower edge — a watch and how many — and a green frame; its tip starts with where it
// is. Only the tiles inside a folder: no marks on the folders or the categories (the user's word). Counted: a widget —
// the layers of its kind; a ready piece (Curved date…) — the layers of its kind with its "what" / "format"; an app —
// the screens with its own layer (Weather — a city, Steps — the number…); a watch face — when the home is that one
// (Empty — only while the home has nothing on it)
// (a watch face's part of square dots — its own tile, where there is one)
const wfSquares = (l) => l.wdots === 'square' && WFACE_MORE.some((m) => m[2] === l.part && m[3].wdots && m[3].wshow === l.wshow);
const sig = (l) => l.type === 'piece' ? 'dev:' + l.piece : l.type === 'flow' && l.face === 'luma' ? 'flow|luma' : `${l.type}|${l.what ?? ''}|${l.format ?? ''}|${l.type === 'sclock' || l.type === 'agent' || l.type === 'shift' || l.type === 'presence' ? l.look : ''}${l.type === 'wface' ? `${l.part}:${l.wshow || (l.wlen ? 'len' : '')}${wfSquares(l) ? ':sq' : ''}` : ''}${l.type === 'morph' && l.picture === 'face' ? 'face' : ''}`;
const presetSigs = new Map();
const presetSig = (key) => presetSigs.get(key) ?? presetSigs.set(key, sig(apart([FACE_PRESETS[key].parts[FACE_PRESETS[key].by || 0]])()[0])).get(key);
const isWholeFace = (key) => WFACE_FACES.some(([k]) => k === key);
// (p — the open project, or a YouTube copy's ready one: what that copy may add, fits)
function placesOf(key, p = state.project) {
  const all = p.screens, hm = all[0], main = all.find((s) => s.id === p.main && s !== hm);
  const where = [], layersWhere = (test) => { for (const s of all) for (const l of s.layers) if (test(l)) where.push(s.name); };
  if (key.startsWith('dev:')) layersWhere((l) => sig(l) === key);
  else if (SCREEN_CARDS[key]) {
    const kind = SCREEN_CARDS[key].kind;
    if (kind === 'gallery') main && where.push(main.name);
    else if (hm.face === kind && (kind !== 'blankface' || !hm.layers.length)) where.push(hm.name);  // (Empty — while it is)
  } else if (SECTIONS[key]) {
    const own = sectionParts(key).map(sectionPart).map(([k]) => k).find((k) => !['arc', 'title', 'dots', 'scroll'].includes(k));
    for (const s of all) if (s.layers.some((l) => l.type === own)) where.push(s.name);
  } else if (SHADES[key]) {
    if (hm.layers.some((l) => l.type === 'shade' && (ROUND || l.look === SHADES[key].look))) where.push(hm.name);  // (round: one look)
  } else if (isWholeFace(key)) {  // (the home's own, one of the deck's)
    if (homeFace(p) === key) where.push(hm.name);
    if (deckFaces(p).some((s) => s.wf === key)) where.push(deckScreen(p)?.name || hm.name);
  } else if (FACE_PRESETS[key]) layersWhere((l) => sig(l) === presetSig(key));
  else layersWhere((l) => l.type === key);
  return where;
}
function onWatch(b, where) {
  if (!where.length) return b;
  const n = new Map();
  for (const w of where) n.set(w, (n.get(w) || 0) + 1);
  const list = [...n].map(([w, k]) => (k > 1 ? `${w} ×${k}` : w)).join(', ');
  b.classList.add('on');
  b.title = where.length > 1 ? T('On the watch {0} times: {1}\n{2}', where.length, list, b.title) : T('On the watch: {0}\n{1}', list, b.title);
  b.firstChild.after(h('span', { class: 'on-watch', html: ICON.watch + where.length }));
  return b;
}
// A folder's categories: how many each holds and its tiles (Faces → Saved: the project's own faces, then Add)
const saved_ = (id, cat) => id === 'faces' && cat.name === 'Saved';
// What this board offers (its passport's lists: none — everything)
// A copy from the YouTube tab: only what its ready project has (state.js: yt.kit; no kit — nothing)
const inKit = (key) => !fromYoutube() || (!!yt.kit && placesOf(key, yt.kit).length > 0);
const hidden = (key) => HIDDEN.has(key) || !!FACE_PRESETS[key]?.parts.some(([k]) => HIDDEN.has(k)) || (isWholeFace(key) && (HIDDEN.has('facepick') || !allowed('layers', 'facepick')));
const fits = (key) => !hidden(key) && inKit(key) && (key === 'updset' ? POPKAWATCH && !!BOARD.updater && allowed('layers', key) : key === 'themeset' ? allowed('layers', key) && allowed('functions', 'theme') && !!fnOf('theme').on : key === 'phone' ? BOARD.wxble === 'client' && allowed('layers', key) && !!fnOf('wx').on
  : key === 'wlink' ? !!BOARD.receiver && allowed('layers', key) && !!fnOf('rx').on : SCREEN_CARDS[key] ? allowed('screens', SCREEN_CARDS[key].kind) : SHADES[key] ? allowed('layers', 'shade')
  : FACE_PRESETS[key] ? FACE_PRESETS[key].parts.every(([k, look]) => allowed('layers', k) && (k !== 'curve' || !BOARD.curves || BOARD.curves.includes(look.what)))
    : RADIO_PARTS.has(key) ? allowed('layers', key) && screens().some(isRadio)  // (the Radio's parts: with a Radio screen)
    : allowed('layers', key));
const itemsOf = (cat) => [...cat.items.filter(fits), ...pieceKeys(cat).filter(inKit)];
const devCat = (id, cat) => id === 'faces' && cat.name === DEV && !fromYoutube();
const itemsOf_some = (cat) => itemsOf(cat).length > 0;
const qsCat = (id, cat) => SHADE_OWN && id === 'app' && cat.name === 'Shade';  // (the watch's own panel: its presets)
const shelfCats = (stage, id) => SHELVES[id].map((cat) => qsCat(id, cat)
  ? (qsLoadShelf(stage), { cat, n: qsPresets().length, tiles: () => [...qsPresets().map((p) => qsTile(stage, p)), ...(fromYoutube() ? [] : [qsAddTile(stage)])] })
  : saved_(id, cat)
  ? { cat, n: savedFaces().length, tiles: () => [...savedFaces().map((f) => onWatch(savedFaceCard(stage, f), home().face === 'saved:' + f.id ? [home().name] : [])), ...(fromYoutube() ? [] : [addFaceCard(stage)])] }
  : { cat, n: itemsOf(cat).length, tiles: () => [...itemsOf(cat).map((key, i) => tile(stage, key, i)), ...(devCat(id, cat) ? [newPieceCard(stage)] : [])] })
  .filter((c) => (saved_(id, c.cat) && !fromYoutube()) || devCat(id, c.cat) || c.n);  // (a category with nothing to add now — gone: Radio's parts only with a Radio screen)

// The content closes by folding back to the left (shelf-close), then it is gone; another folder's — at once
function setShelf(id) {
  const open = $('shelf-box').querySelector('.shelf');
  shelf = id;
  if (id || !open) return renderPalette(paletteStage);
  open.classList.add('closing');
  for (const b of document.querySelectorAll('#palette .folder')) b.classList.remove('open'), b.setAttribute('aria-expanded', 'false');
  setTimeout(() => { if (!shelf) renderPalette(paletteStage); }, 120);
}

let PALETTE_STAGE = null;  // (the stage, for what a panel adds by itself: the App's Phone screen)
const hasPhone = () => screens().some((s) => s.layers.some((l) => l.type === 'phone'));
const hasWlink = () => screens().some((s) => s.layers.some((l) => l.type === 'wlink'));
const hasAodset = () => screens().some((s) => s.layers.some((l) => l.type === 'aodset'));
const hasThemeset = () => screens().some((s) => s.layers.some((l) => l.type === 'themeset'));
export function renderPalette(stage) {
  PALETTE_STAGE = stage;
  if (!paletteStage) {
    // a click anywhere else closes the folder (System's menu stays while its function is set in the right card)
    document.addEventListener('pointerdown', (e) => {
      if (shelf && !e.target.closest(shelf === SYSTEM ? '#palette, #shelf-box, #right' : '#palette, #shelf-box')) setShelf('');
    });
    // Esc closes the folder only (before main.js's Esc, which drops the selection)
    document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && shelf) e.stopPropagation(), setShelf(''); }, true);
  }
  paletteStage = stage;
  // (Faces with Saved alone — a PopkaWatch project hides the built-in ones: still there, for the project's own)
  const folders = FOLDERS.filter((f) => (!BOARD.layers && !fromYoutube()) || SHELVES[f.id].some((c) => (saved_(f.id, c) && (!fromYoutube() || savedFaces().length)) || itemsOf_some(c)));
  const folderTile = (id, name, icon, title) => {
    const b = h('button', { class: 'folder' + (shelf === id ? ' open' : ''), title, 'aria-expanded': String(shelf === id) },
      h('span', { class: 'folder-ic', html: ICON[icon] }), name);
    b.addEventListener('click', () => setShelf(shelf === id ? '' : id));
    return b;
  };
  const rows = sysRows();
  // (every board, as PopkaWatch since 2 Dec 2026: no headings and no line before System — one row of equal tiles)
  const n = folders.length + (rows.length ? 1 : 0);
  const row = h('div', { class: 'folders-row', style: `--n:${n}` },
    ...folders.map((f) => folderTile(f.id, f.name, f.icon, f.title)),
    ...(rows.length ? [folderTile(SYSTEM, 'System', 'system', T('How the watch works: {0}', rows.map((id) => T(fnRow(id).name)).join(', ')))] : []));
  $('palette').replaceChildren(row);
  renderShelf(stage);
}

// ---------- System: the watch's functions, a menu to the right of the left card (where a folder's content opens) — a
// row each: its icon, its name over how it is set, On / Off; a click — its settings in the right card (its switch in
// their head). The menu stays while they are set there; a click anywhere else, Esc or the tile again close it ----------
const SYSTEM = 'system';
// (a YouTube copy: the functions its ready project has on — kitOn)
const kitOn = (id) => {
  if (!fromYoutube()) return true;
  const of = (k) => ({ ...FUNCTIONS[k], ...(yt.kit?.functions?.[k] || {}) });
  return !!yt.kit && (id === 'buttons' ? of('boot').on || (of('pwr').on && !lacks('pwr')) : !!of(id).on);
};
const sysRows = () => FN_ROWS.filter((id) => id === 'lang' || allowed('functions', id) && kitOn(id) && (id !== 'wifi' || !POPKAWATCH) && (id !== 'wx' || BOARD.wxble) && (id !== 'rx' || BOARD.receiver));
function sysSub(id) {
  const f = fnRow(id);
  if (id === 'lang') return f.on ? 'Русский' : 'English';
  if (!f.on) return 'Off';
  if (id === 'aod') return T('After {0}', (AFTER.find(([v]) => v === f.idle) || [])[1] || T('{0} s', f.idle));
  if (id === 'buttons') return ['pwr', 'boot'].filter((b) => fnOf(b).on && !(b === 'pwr' && lacks('pwr'))).map((b) => b.toUpperCase()).join(' · ');
  if (id === 'wifi') return wifi.current || 'No network';
  if (id === 'wx') return BOARD.wxble === 'station' ? 'The station' : f.every ? 'iPhone · weather, time' : 'iPhone · when woken';
  if (id === 'rx') return (RX_ROOMS.find(([v]) => v === f.room) || [])[1] || '';
  if (id === 'theme') return f.sched ? `${hhmm(f.from)} – ${hhmm(f.to)}` : 'By hand';
  return 'Visible';
}
function sysMenu() {
  if (!wifi.asked) wifi.asked = true, wifiCall().then(renderFunctions, () => {});  // (Wi-Fi's network: its name in the row)
  return h('div', { class: 'shelf sys', role: 'menu', 'aria-label': 'System' }, ...sysRows().map((id) => {
    const f = fnRow(id), picked = state.sel?.type === 'fn' && fnRowOf(state.sel.id) === id;
    const b = h('button', { class: 'sys-row' + (f.on || id === 'lang' ? '' : ' off') + (picked ? ' sel' : ''), role: 'menuitem' },
      h('span', { class: 'sys-ic', html: ICON[id === 'wx' && isApp() ? 'app' : id] }),
      h('span', { class: 'sys-txt' }, h('span', { class: 'sys-name' }, f.name), h('span', { class: 'sys-sub' }, sysSub(id))),
      h('span', { class: 'sys-st' }, id === 'lang' ? (f.on ? 'RU' : 'EN') : f.on ? 'On' : 'Off'));
    b.addEventListener('click', () => select({ type: 'fn', id }));
    return b;
  }));
}

// The open folder's content: its categories at the left, the chosen one's tiles at the right (scrolling when they are
// more than the window holds). Grows out to the right only when it opens — built again while open (a face saved), it
// stays put
function renderShelf(stage) {
  const box = $('shelf-box');
  if (shelf === SYSTEM) {
    const m = sysMenu();
    if (box.querySelector('.shelf:not(.closing)')) m.classList.add('still');  // (built again while open: it stays put)
    return box.replaceChildren(m);
  }
  if (!shelf || !SHELVES[shelf]) return box.replaceChildren();
  const id = shelf, cats = shelfCats(stage, id), on = cats.find((c) => c.cat.name === catOf[id]) || cats[0];
  const grid = h('div', { class: 'cat-tiles' }, ...on.tiles()), pane = h('div', { class: 'shelf-tiles' }, grid);
  const rows = cats.map((c) => {
    const r = h('button', { class: 'cat-row' + (c === on ? ' on' : ''), 'aria-pressed': String(c === on) },
      h('span', { class: 'cat-ic', html: ICON[c.cat.icon] }), h('span', { class: 'cat-name' }, c.cat.name), h('span', { class: 'cat-n' }, String(c.n)));
    r.addEventListener('click', () => {
      catOf[id] = c.cat.name;
      localStorage.setItem('popka.cat', JSON.stringify(catOf));
      for (const q of rows) q.classList.toggle('on', q === r), q.setAttribute('aria-pressed', String(q === r));
      grid.replaceChildren(...c.tiles());
      pane.scrollTop = 0;
    });
    return r;
  });
  const still = !!box.querySelector('.shelf:not(.closing)');
  box.replaceChildren(h('div', { class: 'shelf' + (still ? ' still' : ''), role: 'dialog', 'aria-label': FOLDERS.find((f) => f.id === id).name },
    h('div', { class: 'shelf-cats' }, ...rows), pane));
}

// ---------- The line between Screens and Layers: dragged up or down (or the arrows when it has the focus), Screens are
// as tall as it was let go — kept after a restart (localStorage 'popka.split', px); Layers take the rest. A double
// click — back to half and half. Each keeps a little room whatever the window ----------
// (a whole screen's page has one of its own — its files and the log: own() — how tall the upper one is by itself)
export function initSplit(top = $('screens-panel'), line = $('split'), rest = $('layers-panel'), key = 'popka.split', own = null) {
  const card = document.querySelector('.left');
  const MIN_S = 76, MIN_L = 96;
  let want = +localStorage.getItem(key) || 0;
  const room = () => card.clientHeight - [...card.children].reduce((n, e) => (e === top || e === rest ? n : n + e.offsetHeight), 0) + 8;
  const place = () => {
    const r = room(), v = Math.round(Math.max(MIN_S, Math.min(r - MIN_L, want || (own ? Math.min(own(), r / 2) : r / 2))));
    top.style.height = v + 'px';
    return v;
  };
  const keep = (v) => { want = v; v ? localStorage.setItem(key, String(v)) : localStorage.removeItem(key); place(); };
  line.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    e.preventDefault();
    line.setPointerCapture(e.pointerId);
    const y0 = e.clientY, h0 = top.offsetHeight;
    line.classList.add('on'), document.body.classList.add('splitting');
    const move = (m) => { want = h0 + m.clientY - y0, want = place(); };
    const up = () => {
      line.removeEventListener('pointermove', move), line.removeEventListener('pointerup', up), line.removeEventListener('pointercancel', up);
      line.classList.remove('on'), document.body.classList.remove('splitting');
      keep(want);
    };
    line.addEventListener('pointermove', move), line.addEventListener('pointerup', up), line.addEventListener('pointercancel', up);
  });
  line.addEventListener('dblclick', () => keep(0));
  line.addEventListener('keydown', (e) => {
    if (e.key !== 'ArrowUp' && e.key !== 'ArrowDown') return;
    e.preventDefault(), e.stopPropagation();
    keep(top.offsetHeight + (e.key === 'ArrowUp' ? -24 : 24));
  });
  new ResizeObserver(place).observe(card);
  new ResizeObserver(place).observe(own ? top.querySelector('.layers') : $('palette'));  // (the tiles: as tall as the page's font makes them)
  place();
}

function elementCard(stage, kind) {
  const d = KINDS[kind];
  const b = h('button', { class: 'tool', draggable: 'true', title: T`${d.name} — ${d.sub}. Drag onto a screen, or click: onto the active one, at its place on HaloWatch` },
    thumb('kind:' + kind, ICON[kind], apart(kind === 'dots' ? [['stnum', { hidden: true }], ['dots', null]] : [[kind, null]]),
      kind === 'stars'), d.name);  // (the dots show on a screen with pages: a hidden part of the Steps screen gives two)
  b.addEventListener('click', () => {
    if (IN_GALLERY.has(kind)) return toGallery(stage, kind);
    if (kind === 'talk') {  // (the Agent: one, on a screen of its own — Agent, its pages Question and Answer)
      const was = screens().flatMap((q) => q.layers).find((l) => l.type === 'talk');
      if (was) return select({ type: 'layer', id: was.id });
      const s = newTalkScreen();
      change((p) => { p.screens.push(s); }, { structure: true });
      state.screen = s.id;
      select({ type: 'layer', id: s.layers[0].id });
      return emit('screen');
    }
    const s = RADIO_PARTS.has(kind) && !isRadio(activeScreen()) ? screens().find(isRadio) : activeScreen();
    if (s) stage.add(kind, s);
  });
  dragsOut(b, kind);
  return b;
}
// A tile that can be dragged onto a screen (stage.js: drop)
function dragsOut(b, kind) {
  b.addEventListener('dragstart', (e) => {
    e.dataTransfer.setData('text/x-popka-kind', kind);
    e.dataTransfer.effectAllowed = 'copy';
    // the menu over the field steps aside: see-through, the drop lands on the screen under it too
    setTimeout(() => b.closest('.shelf')?.classList.add('dragging'));
  });
  b.addEventListener('dragend', () => document.querySelector('#shelf-box .shelf')?.classList.remove('dragging'));  // (it stays open)
}

// What goes into a list goes into a gallery — the screen being edited if it is one, else the gallery (the swipe up's);
// no gallery yet — one is made, the whole of it (a title, the top clock, a card, More). Never onto the face or another
// screen over everything. A section (Display, Battery): its card in the gallery and its screen behind it; a new gallery
// gets it as its first card (and no plain card)
export const IN_GALLERY = new Set(['title', 'card', 'edge', 'scroll', 'devcard']);
// Battery and Display go deeper (SECTION_PATH: Gallery › General, Gallery › General › Display): from the gallery being
// edited if it is on that path, else from the main one; the galleries on the way are made if missing — one undo step
export function toGallery(stage, kind, quiet = false) {
  let g = galleryFor(activeScreen());
  const fresh = !g;
  if (fresh) g = addScreen(stage, null, 'gallery', { card: !SECTIONS[kind] });
  if (SECTIONS[kind]) {
    if (KINDS[kind]?.fixed) {
      const existingScr = screens().find((s) => s.layers.some((l) => l.type === kind));
      if (existingScr) {
        const existingCard = screens().flatMap((s) => s.layers.map((l) => [s, l]))
          .find(([s, l]) => l.type === 'card' && l.tap?.to === existingScr.id);
        if (existingCard) {
          if (!quiet) {
            select({ type: 'layer', id: existingCard[1].id });
            if (state.screen !== existingCard[0].id) state.screen = existingCard[0].id, emit('screen');
          }
          return;
        }
      }
    }
    const key = `app:${kind}:${performance.now()}`;
    let path = SECTION_PATH[kind] || [];
    const at = path.indexOf(titleOf(g));
    if (at >= 0) path = path.slice(at + 1);
    else if (path.length && isGallery(mainScreen())) g = mainScreen();
    // PopkaWatch's galleries are Bento: a gallery's first card is the tall one — Display's in Settings, Brightness's in
    // Display (their percent and bar)
    const first = (gal, card) => card && change(() => {
      gal.layers.splice(gal.layers.indexOf(card), 1);
      gal.layers.splice(gal.layers.findIndex((l) => l.type === 'title') + 1, 0, card);
    }, { structure: true, key });
    for (const name of path) {
      const up = g;
      g = g && subGallery(g, name, key);
      if (g && POPKAWATCH && name === 'Display') first(up, up.layers.find((l) => l.type === 'card' && l.tap?.to === g.id));
    }
    const card = g && (kind === 'about' && ROUND ? addAbout(g, key) : addSection(g, kind, key));
    if (POPKAWATCH && kind === 'display') first(g, card);
    if (card && !quiet) select({ type: 'layer', id: card.id });
  } else if (!fresh) {
    stage.add(kind, g);
  }
  if (g && !quiet && state.screen !== g.id) state.screen = g.id, emit('screen');
}

// A game: its card in the Games gallery (made the first time: the card "Games" in the main gallery and the gallery
// behind it) and its screen behind the card
export function toGames(stage, kind) {
  const main = mainScreen();
  let g = isGallery(main) ? main : galleryFor(activeScreen());
  if (!g) g = addScreen(stage, null, 'gallery', { card: false });
  const key = `app:${kind}:${performance.now()}`;  // (one undo step)
  const games = gamesGallery(g, key);
  if (!games) return;
  const card = addSection(games, kind, key);
  if (card) select({ type: 'layer', id: card.id });
  if (state.screen !== games.id) state.screen = games.id, emit('screen');
}

// A whole watch face (App → Watch faces): a click puts it into the watch's deck — the deck, its card in the gallery come
// with the first one (state.js pickFace) —, another click takes it out. The home's own face is there always: a click shows
// it. Dragged onto the home, or onto one of the deck's — in place of the face there
function wholeFaceCard(stage, key) {
  const p = FACE_PRESETS[key], b = h('button', { class: 'tool', draggable: 'true', title: T`${p.name} — a whole watch face. Click: onto the watch, into its Watch faces; again — off it. Drag onto a screen: in place of the face there` },
    thumb('preset:' + key, ICON[p.icon], apart(p.parts)), p.name);
  b.setAttribute('aria-pressed', String(placesOf(key).length > 0));
  b.addEventListener('click', () => pickWhole(stage, key));
  dragsOut(b, 'preset:' + key);
  return b;
}
function pickWhole(stage, key) {
  const name = T(FACE_PRESETS[key].name), show = (s, sel) => {
    select(sel || { type: 'screen', id: s.id });
    if (state.screen !== s.id) state.screen = s.id, emit('screen');
  };
  if (homeFace() === key && !deckFaces().some((s) => s.wf === key)) return show(home()), stage.focus(home());
  const main = mainScreen(), was = deckScreen();
  const g = isGallery(main) ? main : galleryFor(activeScreen()) || (was ? null : addScreen(stage, null, 'gallery', { card: false }));
  const r = pickFace(key, g), deck = deckScreen();
  if (!r) return void (saved.note = T('No room for one more watch face'));
  if (r.gone) {
    saved.note = T('{0}: off the watch · Undo brings it back', name);
    return deck ? show(deck) : g && show(g);
  }
  if (r.card) return show(g, { type: 'layer', id: r.card.id });  // (the first one: its card in the gallery)
  show(deck), stage.turnTo(r.face);
}
// … dropped on screen s (stage.js): the home, a face of the deck, a screen with nothing but a face — else the home
export function dropFace(stage, key, s) {
  if (!isWholeFace(key) || hidden(key)) return;
  if (s !== home() && !s.wf && (isDeck(s) || isGallery(s) || !s.layers.every(ofFace))) s = home();
  const there = s.wf && s.wf !== key && deckFaces().find((q) => q.wf === key);  // (in the deck already, in another place: that one is shown)
  if (there) s = there;
  const ls = (!there && putFace(s, key)) || s.layers.filter(ofFace);
  if (state.screen !== s.id) state.screen = s.id, emit('screen'), stage.focus(s);
  select({ type: 'layer', id: ls[ls.length - 1].id });
}
// A ready piece of a face (state.js FACE_PRESETS): its layers onto the active screen, in their looks
function presetCard(stage, key) {
  if (isWholeFace(key)) return wholeFaceCard(stage, key);
  const p = FACE_PRESETS[key], full = activeScreen().layers.length + p.parts.length > LAYERS_MAX;  // (no room for all of it)
  const b = h('button', { class: 'tool', disabled: full, title: full ? T('No room: a screen holds {0} layers', LAYERS_MAX) : T`${p.name} — ${KINDS[p.parts[0][0]].sub}. Click: onto the active screen` },
    thumb('preset:' + key, ICON[p.icon], apart(p.parts)), p.name);
  b.addEventListener('click', () => {
    const s = activeScreen(), tmp = { id: '', layers: [...s.layers] }, shifts = roomFor(p.parts[0][0], s);
    const ls = p.parts.map(([kind, look]) => { const l = newLayer(kind, look, tmp); return tmp.layers.push(l), l; });  // (two of a kind: each its own id)
    if (!p.parts.every(([kind]) => allowedOn(kind, s))) return;  // (the Radio's screen: its own parts only)
    change(() => { s.layers.push(...ls), shifts(); }, { structure: true });
    select({ type: 'layer', id: ls[p.parts[0][0] === 'flow' ? 0 : ls.length - 1].id });  // (Dot flow: it, not its last part)
  });
  return b;
}

// A piece of development/: its picture drawn by its own code (the engine's pieces: anew when its code is); a click puts it
// onto the active screen. What is wrong with it — a red mark, its words in the tip
function pieceCard(stage, p) {
  const at = () => ({ piece: p.id, ...placeOf(p) }), trouble = troubleOf(p), about = pieceAbout(p);
  const b = h('button', { class: 'tool' + (trouble ? ' bad' : ''), title: T`${pieceName(p)}${trouble ? ' — ' + trouble : about ? ' — ' + about : ''}. Click: onto the active screen` },
    thumb(`piece:${p.id}:${made.has[p.id] || ''}`, ICON.dev, () => [newLayer('piece', at(), { id: '', layers: [] })]), h('span', { translate: 'no' }, pieceName(p)));
  if (p.author && !p.mine) b.append(h('span', { class: 'tool-by', translate: 'no' }, T('by') + ' ' + p.author));
  b.addEventListener('click', () => addPiece(stage, p));
  return b;
}
function addPiece(stage, p) {
  const s = activeScreen();
  if (!allowedOn('piece', s)) return;  // (the Radio's screen: its own parts only)
  const l = newLayer('piece', { piece: p.id, ...placeOf(p) }, s);
  change(() => { s.layers.push(l); }, { structure: true });
  select({ type: 'layer', id: l.id });
}
// A name typed in a tile: Enter — done(name), Esc or a click away — done('')
function nameInTile(b, name, done) {
  const input = h('input', { class: 'tool-name', type: 'text', value: name, maxlength: '40', spellcheck: 'false', 'aria-label': 'Name' });
  b.replaceWith(h('div', { class: 'tool editing' }, h('span', { class: 'tool-pic', html: ICON.plus }), input));
  input.focus(), input.select();
  let over = false;  // (Enter, then the field's blur as it goes: once)
  const end = (v) => { if (!over) over = true, done(v); };
  input.addEventListener('keydown', (e) => {
    e.stopPropagation();
    if (e.key === 'Enter') end(input.value.trim());
    if (e.key === 'Escape') end('');
  });
  input.addEventListener('blur', () => setTimeout(() => { if (document.contains(input)) end(''); }));
}
// + New: a folder of one's own in development/ — the starter's copy under this name — and its layer on the screen
function newPieceCard(stage) {
  const b = h('button', { class: 'tool', title: T`A new one of your own: a folder in ${made.home} with its code` }, h('span', { class: 'tool-pic', html: ICON.plus }), 'New piece');
  b.addEventListener('click', () => {
    const taken = (n) => pieces().some((p) => p.name === n);
    let name = 'My piece';
    for (let k = 2; taken(name); k++) name = `My piece ${k}`;
    nameInTile(b, name, (v) => makePiece(stage, v && newPiece(v)));
  });
  return b;
}
async function makePiece(stage, making) {
  try {
    const p = making && pieceOf(await making);
    if (p) addPiece(stage, p), saved.note = T`${p.name}: ${made.home}/${p.id}`;
  } catch (e) { saved.note = T`Not made: ${e.message}`; }
  renderPalette(stage);
}

// A look of the quick settings panel: its picture — the panel open over a home's date and clock; a click puts it on
// the home (the one panel: another look there before is replaced) and selects it — the map shows it open
function shadeCard(stage, key) {
  const c = SHADES[key];
  const b = h('button', { class: 'tool', title: T`${c.name} — ${KINDS.shade.sub}. Click: onto the home screen` },
    thumb('shade:' + key, ICON.shade, apart([['date', {}], ['clock', {}], ['shade', { look: c.look }]]), true), c.name);
  b.addEventListener('click', () => {
    const s = home(), was = s.layers.find((l) => l.type === 'shade');
    const l = was && (ROUND || was.look === c.look) ? was : newLayer('shade', { look: c.look, color: was?.color ?? KINDS.shade.color }, s);
    if (ROUND && was) was.look = c.look;  // (a stub of the rectangle's looks from before: now the round board's own)
    if (l !== was) change(() => { s.layers = s.layers.filter((o) => o.type !== 'shade'), s.layers.push(l); }, { structure: true });
    select({ type: 'layer', id: l.id });
  });
  return b;
}

// Who sent an app (its kind's "by"): "by <name>" under a shelf's tile — the name opens their GitHub (not the tile's click)
function byLine(by) {
  const a = h('span', { class: 'by-link', role: 'link', title: by.url }, by.name);
  a.addEventListener('click', (e) => { e.stopPropagation(), e.preventDefault(), window.open(by.url, '_blank', 'noopener'); });
  return h('span', { class: 'tool-by' }, T('by') + ' ', a);
}

let lastSectionClick = 0;
function sectionCard(stage, kind) {
  const sub = SECTIONS[kind].sub || KINDS[kind].sub, what = sub.startsWith('HaloWatch') ? T`HaloWatch's ${sub.replace(/^HaloWatch's \w+: /, '')}` : sub;
  const where = SECTION_PATH[kind] ? [T('Gallery'), ...SECTION_PATH[kind].map((q) => T(q))].join(' › ') : KINDS[kind]?.game ? T('the Games gallery') : T('the gallery');
  const by = KINDS[kind]?.by;
  const b = h('button', { class: 'tool', title: T`${SECTIONS[kind].tile || SECTIONS[kind].text} — ${what}: its card in ${where} and its screen` + (by ? T` · Community · by ${by.name}` : '') },
    thumb('section:' + kind, ICON[SECTIONS[kind].tile ? 'whole' : kind],
      apart(sectionParts(kind).map(sectionPart)), true),
    SECTIONS[kind].tile || SECTIONS[kind].text, by ? byLine(by) : null);
  b.addEventListener('click', () => {
    const now = performance.now();
    if (now - lastSectionClick < 350) return;
    lastSectionClick = now;
    KINDS[kind]?.game ? toGames(stage, kind) : toGallery(stage, kind);
  });
  return b;
}

function screenCard(stage, key, i) {
  const c = SCREEN_CARDS[key];
  const face = c.kind === 'face' || c.kind === 'foursides' || c.kind === 'blankface';  // (Faces: the home's)
  const b = h('button', { class: 'tool' + (i === 0 && key.endsWith('whole') ? ' main' : ''), title: T('{0}. Click: {1}', c.sub, face ? 'it becomes the watch face' : 'a new screen on the map') },
    c.kind === 'empty' ? h('span', { html: ICON[c.icon] }) : thumb('screen:' + c.kind, ICON[c.icon], () => newScreen(c.kind).layers, true), c.name);
  b.addEventListener('click', () => {
    if (face) toHomeFace(stage, c.kind);
    else stage.focus(addScreen(stage, null, c.kind));
  });
  return b;
}

// A whole face from Faces becomes THE watch face (the home: the first screen) in place of the one before: the
// home keeps its id and its place on the map, its layers are the new face's — the old face is gone (Undo brings it
// back; Faces → Saved → Add keeps one). What the old face's layers opened, the new face's layers of the same part open
// (the pill — Weather); a pill that opens nothing — the first Weather screen, as on HaloWatch. The same face again
// puts it back as it was (a part deleted or changed — there again); untouched — nothing happens
export function toHomeFace(stage, kind) {
  const own = kind.startsWith('saved:') ? savedFaces().find((f) => 'saved:' + f.id === kind) : null;
  if (kind.startsWith('saved:') && !own) return;
  const hm = home(), was = hm.name, old = hm.layers;
  const title = own ? own.name : BOARD.home || { face: 'HaloWatch', foursides: 'Four sides', blankface: 'Watch face' }[kind];
  const part = (l) => l.type + ':' + (l.what || '');
  hm.layers = [];  // (made on the home itself, one by one: each new layer's id counts the ones before it)
  if (own) hm.layers = faceLayers(own, hm);
  else if (kind !== 'blankface') {  // (Empty: no layers — what the face gets is added from Layers)
    for (const [type, look] of kind === 'foursides' ? FOUR_SIDES : FACE_SCREEN.map((t) => [t, null])) hm.layers.push(newLayer(type, look, hm));
  }
  const ls = hm.layers;
  hm.layers = old;
  const taps = old.filter((l) => l.tap && screenById(l.tap.to));
  for (const l of ls) {
    const i = l.tap ? -1 : taps.findIndex((q) => part(q) === part(l));
    if (i >= 0) l.tap = { ...taps[i].tap }, taps.splice(i, 1);
  }
  const weather = screens().find((q) => q !== hm && q.layers.some((l) => PAGED.has(l.type)));
  const pill = ls.find((l) => l.type === 'weather' && !l.tap);
  if (weather && pill) pill.tap = { to: weather.id, fx: 'fade' };
  const plain = (a) => JSON.stringify(a.map(({ id, ...l }) => l));
  if (hm.face === kind && plain(ls) === plain(old)) {
    saved.note = T`${hm.name} is the watch face already`;
    return stage.focus(hm);
  }
  const again = hm.face === kind;
  change(() => {
    hm.layers = ls;
    if (own?.apart) hm.apart = JSON.parse(JSON.stringify(own.apart));
    else delete hm.apart;
    hm.face = kind;
    hm.name = title;
    for (let k = 2; screens().some((q) => q !== hm && q.name === hm.name); k++) hm.name = `${title} ${k}`;
  }, { structure: true });
  saved.note = kind === 'blankface' ? T`${hm.name}: empty — put on it what you like (Layers)` : again ? T`${hm.name}: back as it was`
    : was === hm.name ? T`${hm.name}: the watch face` : T`${hm.name}: the watch face now, in place of ${was}`;
  select({ type: 'screen', id: hm.id });
  state.screen = hm.id;
  emit('screen');
  stage.focus(hm);
  return hm;
}
// A face saved from the project: its picture, its name; the bin — out of Faces (Undo brings it back)
function savedFaceCard(stage, f) {
  const b = h('button', { class: 'tool', title: T`${f.name} — saved from this project. Click: it becomes the watch face` },
    thumb('saved:' + f.id, ICON.whole, () => f.layers, true), f.name);
  const del = h('span', { class: 'tool-del', title: 'Delete this watch face', role: 'button', html: ICON.trash });
  del.addEventListener('click', (e) => {
    e.stopPropagation();
    removeFace(f.id);
    saved.note = T`${f.name}: deleted from Home`;
    renderPalette(stage);
  });
  b.append(del);
  b.addEventListener('click', () => { toHomeFace(stage, 'saved:' + f.id); });
  return b;
}
// Add: the watch face now saved as a new one — first its name (one is offered); Enter saves, Esc or a click away — not
function addFaceCard(stage) {
  const b = h('button', { class: 'tool', title: 'Save the current watch face as a new one' }, h('span', { class: 'tool-pic', html: ICON.plus }), 'Add');
  b.addEventListener('click', () => {
    const base = home().name, taken = (n) => savedFaces().some((f) => f.name === n) || n === 'HaloWatch' || n === 'Four sides';
    let name = base;
    for (let k = 2; taken(name); k++) name = `${base} ${k}`;
    const input = h('input', { class: 'tool-name', type: 'text', value: name, spellcheck: 'false', 'aria-label': 'Name' });
    const edit = h('div', { class: 'tool editing' }, h('span', { class: 'tool-pic', html: ICON.plus }), input);
    b.replaceWith(edit);
    input.focus(), input.select();
    const done = (ok) => {
      const v = input.value.trim();
      if (ok && v) saveFace(v), (saved.note = T`${v}: saved in Home`);
      renderPalette(stage);
    };
    input.addEventListener('keydown', (e) => {
      e.stopPropagation();
      if (e.key === 'Enter') done(true);
      if (e.key === 'Escape') done(false);
    });
    input.addEventListener('blur', () => setTimeout(() => { if (document.contains(input)) done(false); }));
  });
  return b;
}

// A face of the deck on the home, the home's own in the deck in its place (the home keeps its quick settings, its place)
function wearFace(stage, s) {
  const name = s.name, h0 = home();
  faceToHome(s);
  saved.note = T('{0}: on the home screen now', name);
  select({ type: 'screen', id: h0.id });
  if (state.screen !== h0.id) state.screen = h0.id, emit('screen');
  stage.focus(h0);
}
// Any screen as the watch face: it goes first (the home) and takes the home's place on the map; the old home stays
export function makeHome(stage, s) {
  const was = home();
  if (s === was) return stage.focus(s);
  change((p) => {
    p.screens.splice(p.screens.indexOf(s), 1), p.screens.unshift(s);
    [s.x, was.x] = [was.x, s.x], [s.y, was.y] = [was.y, s.y];
  }, { structure: true });
  saved.note = T`${s.name}: the watch face now · ${was.name} stays on the map`;
  select({ type: 'screen', id: s.id });
  state.screen = s.id;
  emit('screen');
  stage.focus(s);
  return s;
}

// The project's structure changed (a tile used, a layer gone, a face saved): an open folder's tiles again — their "on
// the watch" marks and counts — where they were scrolled
export function refreshShelf() {
  if (!paletteStage || !shelf || shelf === SYSTEM) return;
  const at = (q) => $('shelf-box').querySelector(q)?.scrollTop || 0, tiles = at('.shelf-tiles'), cats = at('.shelf-cats');
  renderPalette(paletteStage);
  const box = $('shelf-box'), t = box.querySelector('.shelf-tiles'), c = box.querySelector('.shelf-cats');
  if (t) t.scrollTop = tiles;
  if (c) c.scrollTop = cats;
}

// A function changed or picked: System's menu, when it is open
export function renderFunctions() {
  if (!paletteStage) return;
  if (shelf === SYSTEM) renderShelf(paletteStage);
}

// The rows: the buttons are one row — Buttons (both on its switch, each its own action in Properties)
const FN_ROWS = ['aod', 'theme', 'buttons', 'wifi', 'bt', 'wx', 'rx', 'lang'];
// Language (lang.h): the words on the board's screen — the project's; a layer's own Language wins for its words
const LANGS = [[false, 'English'], [true, 'Русский']];
const WORDS = [['', 'Project'], ['en', 'EN'], ['ru', 'RU']];
// The kinds of layer whose words have a language (firmware: TR(FL_*, …), lang.h)
const WORDY = new Set(['date', 'weather', 'city', 'wxhilo', 'hourly', 'feels', 'title', 'card', 'steps', 'display', 'battery',
  'stnum', 'stcap', 'stfoot', 'stchart', 'curve', 'weekarc', 'infoline', 'forecast', 'dateframe', 'music', 'recorder',
  'devcard', 'device', 'charge', 'video', 'sclock', 'radio', 'rbtn', 'rbrowse', 'rfolder', 'rvolume', 'wxcurve', 'wxbaro',
  'wxwear', 'wxbuddy', 'wxpixel', 'wxweek', 'pomodoro', 'flow', 'shift', 'vacuum', 'phone', 'presence', 'wface', 'aodset',
  'talk', 'wlink', 'themeset', 'timer', 'updset', 'arc', 'facepick']);
// Receiver (the passport's "receiver" — the 4B; receiver.h): the board's room, as the Presence layer names them
const RX_ROOMS = [['bed', 'Bedroom'], ['kitchen', 'Kitchen'], ['living', 'Living room']];
// System → App (the passport's "wxble": "client" — a watch): the PopkaWatch app on the iPhone is the watch's one gate
// to the phone — the weather, its cities and the time come, the battery and the steps go (wxble.h). The function's id
// stays "wx" (the projects have it); every > 0 — visits by time too (the firmware's own 15 min worn / 1 h dark; the
// app's Developer screen may change them), 0 — only when woken. The C6 ("station") keeps its Weather row
const APP_VISITS = [[15, 'Auto'], [0, 'When woken']];
// Presence (the passport's "beacon" — the 2.06; beacon.h): the watch says "I am here" over Bluetooth all the time, for
// trackers in the rooms. The user, 3 Dec 2026: "a real switch to pick the mode for the task, with a short clear
// description in it" — so each position has its line under the switch
const PRESENCE = [[0, 'Off'], [1, 'Saver']];
const PRESENCE_NOTE = {
  0: 'The watch is silent between visits to the phone. Room trackers can\'t see it. Longest battery.',
  1: 'Always visible to room trackers (ESPresense): 4 signals a second while you move, 1 lying still. The phone still syncs by visits. About 2 hours less on a full charge.',
};
const isApp = () => BOARD.wxble === 'client';
// (the phone's app; in Russian "App" is the tile of the watch's own apps, «Сервисы»)
const APP_LINK = RU ? 'Приложение' : 'App';
const fnRowOf = (id) => (id === 'boot' || id === 'pwr' ? 'buttons' : id);
const fnRow = (id) => (id === 'buttons' ? { name: 'Buttons', on: fnOf('boot').on || (fnOf('pwr').on && !lacks('pwr')) }
  : id === 'wx' && isApp() ? { ...fnOf(id), name: APP_LINK } : fnOf(id));
function setRow(id, on) {
  if (id !== 'buttons') return setFn(id, { on }, { structure: true });
  change((p) => {
    p.functions ??= {};
    for (const b of ['boot', 'pwr']) p.functions[b] = { ...p.functions[b], on };
  }, { structure: true });
}

// ---------- Wi-Fi, opened under its row: the board's network on top (Connected — its last sync went well), then the
// networks the board sees (studio.py asks it over USB: wifi scan; ↻ — again), a password under the picked one; Join —
// studio.py keeps it on this Mac (secrets/wifi.json: never in the project, never in git), the board joins it after
// Flash. Other… — a network by its name (a hidden one, or the board not on USB) ----------
const OTHER = '\u0000other';
const wifi = { asked: false, loaded: false, busy: false, nets: [], status: null, current: '', saved: [], pick: null, err: '',
               name: '', pass: '', show: false, focus: false };
let wifiEl = null;

async function wifiCall(body) {
  const r = await fetch('/api/wifi', body ? { method: 'POST', body: JSON.stringify(body) } : {});
  const d = await r.json().catch(() => ({}));
  if (d.current !== undefined) wifi.current = d.current, wifi.saved = d.saved || [];
  if (!r.ok) throw new Error(d.error || `${r.status}`);
  return d;
}
async function wifiScan() {
  if (wifi.busy) return;
  wifi.busy = true, wifi.err = '', drawWifi();
  try {
    const d = await wifiCall({ scan: true });
    wifi.nets = d.networks || [], wifi.status = d.status || null;
  } catch (e) {
    wifi.err = e.message;
  }
  wifi.busy = false, drawWifi();
}
async function wifiJoin(ssid, password) {
  if (!ssid) return;
  try {
    await wifiCall(password == null ? { ssid } : { ssid, password });
    wifi.pick = null, wifi.pass = '', wifi.name = '', wifi.err = '';
  } catch (e) {
    wifi.err = e.message;
  }
  drawWifi();
}

// Wi-Fi's Properties under its head (on): the board's network, the networks it sees — asked once the first time
function wifiBox() {
  if (!wifiEl) wifiEl = h('div', { class: 'group acc' });
  if (!wifi.loaded) wifi.loaded = true, wifiCall().then(drawWifi, () => {}), wifiScan();
  drawWifi();
  return wifiEl;
}
function drawWifi() {
  if (!wifiEl) return;
  const focus = document.activeElement, key = wifiEl.contains(focus) ? focus.dataset.k : null, at = focus?.selectionStart;
  const st = wifi.status, here = wifi.nets.find((n) => n.ssid === wifi.current);
  const tag = !st || !wifi.current ? '' : st.ssid !== wifi.current ? 'After Load'
    : { synced: 'Connected', nonet: 'Can\'t connect', noinet: 'No internet' }[st.state] || '';
  const rows = [];
  if (wifi.current) {
    rows.push(h('li', { class: 'layer cur' }, h('span', { class: 'layer-icon', html: signal(here?.rssi) }),
      h('span', { class: 'layer-name' }, wifi.current), h('span', { class: 'tag' }, tag),
      h('span', { class: 'layer-icon ok-ic', html: ICON.check })));
  }
  rows.push(h('li', { class: 'acc-h' }, 'Networks', h('button', {
    class: 'icon-btn' + (wifi.busy ? ' spin' : ''), title: 'Look again', 'aria-label': 'Look again', html: ICON.refresh,
    onclick: (e) => { e.stopPropagation(); wifiScan(); },
  })));
  if (wifi.err) rows.push(h('li', { class: 'empty' }, wifi.err));
  // The networks scroll in a list of their own (a crowded street has dozens: the menu would grow past the window's
  // top); the board's network above it and Other… below stay put
  const nets = [], was = wifiEl.querySelector('.nets')?.scrollTop || 0;
  for (const n of wifi.nets.filter((q) => q.ssid !== wifi.current)) {
    const row = h('li', { class: 'layer net' + (wifi.pick === n.ssid ? ' sel' : '') }, h('span', { class: 'layer-icon', html: signal(n.rssi) }),
      h('span', { class: 'layer-name' }, n.ssid), h('span', { class: 'lk', html: n.lock ? ICON.lock : '' }), h('span'));
    row.addEventListener('click', () => { wifi.pick = wifi.pick === n.ssid ? null : n.ssid, wifi.pass = '', wifi.focus = true, drawWifi(); });
    nets.push(row);
    if (wifi.pick === n.ssid) nets.push(joinRow(n.ssid, n.lock && !wifi.saved.includes(n.ssid)));
  }
  const list = nets.length ? h('ul', { class: 'layers nets' }, ...nets) : null;
  if (list) rows.push(h('li', {}, list));
  const other = h('li', { class: 'layer net' + (wifi.pick === OTHER ? ' sel' : '') }, h('span', { class: 'layer-icon', html: ICON.plus }),
    h('span', { class: 'layer-name' }, 'Other…'), h('span'), h('span'));
  other.addEventListener('click', () => { wifi.pick = wifi.pick === OTHER ? null : OTHER, wifi.pass = '', wifi.focus = true, drawWifi(); });
  rows.push(other);
  if (wifi.pick === OTHER) rows.push(joinRow(null, true));
  wifiEl.replaceChildren(h('ul', { class: 'layers' }, ...rows));
  if (list) {
    list.scrollTop = was;  // (redrawn: the list stays where it was scrolled)
    list.querySelector('.pw')?.scrollIntoView({ block: 'nearest' });  // the picked one's password — in sight
  }
  const back = key && wifiEl.querySelector(`[data-k="${key}"]`);
  if (back) back.focus(), at != null && back.setSelectionRange(at, at);
}
// Under the picked network: its password (a saved or open one — none) and Join; Other… — its name too
function joinRow(ssid, needsPass) {
  const field = (k, kind, label) => {
    const input = h('input', { type: kind, value: wifi[k], placeholder: label, 'aria-label': label, spellcheck: 'false', autocomplete: 'off', 'data-k': k });
    input.addEventListener('input', () => { wifi[k] = input.value; });
    input.addEventListener('keydown', (e) => { e.stopPropagation(); if (e.key === 'Enter') join(); });
    return input;
  };
  const join = () => wifiJoin(ssid ?? wifi.name.trim(), needsPass ? wifi.pass : null);
  const eye = h('button', { class: 'icon-btn', title: wifi.show ? 'Hide' : 'Show', 'aria-label': 'Show the password', html: wifi.show ? ICON.eyeOff : ICON.eye });
  eye.addEventListener('click', (e) => { e.stopPropagation(); wifi.show = !wifi.show, drawWifi(); });
  const kids = [];
  if (ssid == null) kids.push(h('label', { class: 'field wide' }, field('name', 'text', 'Name')));
  if (needsPass) kids.push(h('label', { class: 'field' }, field('pass', wifi.show ? 'text' : 'password', 'Password'), eye));
  else kids.push(h('span'));
  const go = h('button', { class: 'primary' }, 'Join');
  go.addEventListener('click', (e) => { e.stopPropagation(); join(); });
  kids.push(go);
  const row = h('li', { class: 'pw' }, ...kids);
  row.addEventListener('click', (e) => e.stopPropagation());
  if (wifi.focus) wifi.focus = false, setTimeout(() => row.querySelector('input')?.focus());  // (just picked)
  return row;
}

// A switch (on — accent); set(on) on a click (it doesn't select the row under it)
function toggle(on, set, label) {
  return h('button', {
    class: 'switch' + (on ? ' on' : ''), role: 'switch', 'aria-checked': String(on), 'aria-label': label,
    onclick: (e) => { e.stopPropagation(); set(!on); },
  });
}

// ---------- Screens ----------
// A new screen (empty, HaloWatch's Weather screen or a new gallery). linkFrom — the layer that opens it (of the face,
// or a card or the button of a gallery); as on HaloWatch, the Weather screen is opened by the face's first weather
// pill that opens nothing yet; the gallery — by a swipe up on the face (if nothing else is there yet)
export function addScreen(stage, linkFrom, kind = 'empty', opts = {}) {
  if ((kind === 'face' || kind === 'foursides') && !home().layers.length) return fillHome(kind);
  const s = kind === 'list' ? newList(layerById(linkFrom)) : newScreen(kind, opts);
  if (!linkFrom && kind === 'weather') linkFrom = home().layers.find((l) => l.type === 'weather' && !l.tap)?.id;
  const main = kind === 'gallery' && !mainScreen();
  change((p) => {
    p.screens.push(s);
    const from = linkFrom && layerById(linkFrom);
    if (from) from.tap = { to: s.id, fx: TAPS.has(from.type) ? 'a16' : 'fade' };
    if (main) p.main = s.id;
  }, { structure: true });
  if (kind === 'weather') saved.note = T`${s.name}: HaloWatch's Weather screen` + (linkFrom ? T` · ${layerById(linkFrom).name} on ${home().name} opens it` : '');
  if (kind === 'face') saved.note = T`${s.name}: HaloWatch's watch face on a screen of its own (the home is ${home().name})`;
  if (kind === 'foursides') saved.note = T`${s.name}: the clock and four curved lines (the home is ${home().name})`;
  if (kind === 'gallery') saved.note = T`${s.name}: the title, the top clock, a card and More` + (main ? T` · ${swipeWords()} on ${home().name} opens it` : '');
  if (kind === 'list') saved.note = T`${s.name}: the title, the top clock, a card and More · ${layerById(linkFrom).name} opens it`;
  select(linkFrom && kind === 'empty' ? { type: 'link', id: linkFrom } : { type: 'screen', id: s.id });
  state.screen = s.id;
  emit('screen');
  return s;
}

// HaloWatch's watch face onto the empty home: the date, the clock and the pill at their places; as on HaloWatch, the
// pill opens the first Weather screen (Fade)
function fillHome(kind = 'face') {
  const s = home(), weather = screens().find((q) => q !== s && q.layers.some((l) => PAGED.has(l.type)));
  change(() => {
    if (kind === 'foursides') for (const [type, look] of FOUR_SIDES) s.layers.push(newLayer(type, look, s));
    else for (const type of FACE_SCREEN) s.layers.push(newLayer(type, null, s));
    const pill = s.layers.find((l) => l.type === 'weather');
    if (weather && pill) pill.tap = { to: weather.id, fx: 'fade' };
  }, { structure: true });
  saved.note = T`${s.name}: HaloWatch's watch face` + (weather ? T` · its pill opens ${weather.name}` : '');
  select({ type: 'screen', id: s.id });
  state.screen = s.id;
  emit('screen');
  return s;
}

// A screen goes with everything under it in Screens (6 Nov 2026, at the user's word: a gallery deleted — all its
// screens too, however many and however deep; before, the games stayed when their gallery went). A gallery's card that
// opened one of them goes too (it was its way in); the face's layers and More that opened one open nothing now. One
// Undo brings it all back
export function removeScreen(id) {
  const s = screenById(id), n = screenTree().find((q) => q.s === s);
  const gone = new Set([...(n ? carried(n) : [s])].map((q) => q.id));
  change((p) => {
    p.screens = p.screens.filter((q) => !gone.has(q.id));
    for (const q of p.screens) {
      q.layers = q.layers.filter((l) => !(l.tap && gone.has(l.tap.to) && LISTED.has(l.type) && q !== p.screens[0]));
      for (const l of q.layers) if (l.tap && gone.has(l.tap.to)) l.tap = null;
    }
    if (gone.has(p.main)) p.main = null;
  }, { structure: true });
  if (gone.has(state.screen)) state.screen = home().id, emit('screen');
  if (gone.size > 1) saved.note = T`${s.name} and ${gone.size - 1} under it: deleted · Undo brings them back`;
  select(null);
}

// Screens as a tree (6 Nov 2026, at the user's word: "the gallery folds into a list, as Weather and Steps do"): a
// gallery's screens — the ones its cards and its More open, in its list's order — under it, a step in; a gallery in a
// gallery (General › Display) — its own under it again. A screen opened from several galleries — under the first one
// met from the top; opened only from the watch face (the pill's Weather) — at the top level, as the screens nothing
// opens. A twist folds a gallery (its screens) or a screen with pages (the Weather's cities, the Steps' two pages): a
// gallery starts open, pages start folded; what was folded or opened by hand is kept per project
// (localStorage 'popka.tree'). The screen being edited is always in sight: its galleries open when it becomes the active
// one; folded away by hand later — its gallery's row is lit instead
const tree = (() => { try { return JSON.parse(localStorage.getItem('popka.tree')) || {}; } catch { return {}; } })();
const treeKey = (s) => `${state.pid}:${s.id}`;
const isOpen = (s, kids) => tree[treeKey(s)] ?? kids;  // (a gallery — open, pages — folded, until set by hand)
const setOpen = (s, v) => { tree[treeKey(s)] = v; localStorage.setItem('popka.tree', JSON.stringify(tree)); };
let revealed = null;  // the active screen whose galleries were last opened

// The screens in the list's order: {s, depth, kids, parent} — kids: whether screens are under it
function screenTree() {
  const under = new Map();  // a gallery → the screens its cards and More open (not the face's links)
  for (const k of links()) {
    if (k.from === home() || k.from.wf) continue;
    const a = under.get(k.from) || [];
    if (!a.includes(k.to)) a.push(k.to);
    under.set(k.from, a);
  }
  if (deckScreen()) under.set(deckScreen(), deckFaces());  // (Watch faces: its faces, in the deck's order)
  const child = new Set([...under.values()].flat()), out = [], placed = new Set();
  const visit = (s, depth, parent = null) => {
    if (placed.has(s)) return;
    placed.add(s);
    const node = { s, depth, kids: false, parent };  // (parent — the gallery whose card places it here; null — the top)
    out.push(node);
    const at = out.length;
    for (const q of under.get(s) || []) visit(q, depth + 1, s);
    node.kids = out.length > at;
  };
  for (const q of screens()) if (!child.has(q)) visit(q, 0);
  for (const q of screens()) visit(q, 0);  // (galleries opening each other in a ring: none is at the top otherwise)
  return out;
}

export function renderScreens(stage) {
  if (treeDrag) endTreeDrag(false);  // (drawn anew under a drag: its rows are gone)
  treeStage = stage;
  const list = screenTree();
  const at = list.findIndex((n) => n.s.id === state.screen);
  if (state.screen !== revealed && at >= 0) {  // the active screen's galleries open (once, when it becomes the active one)
    revealed = state.screen;
    for (let i = at - 1, d = list[at].depth; i >= 0 && d > 0; i--) if (list[i].depth < d) d = list[i].depth, isOpen(list[i].s, true) || setOpen(list[i].s, true);
  }
  const rows = [];
  const under = (i) => { const k = list.slice(i + 1).findIndex((q) => q.depth <= list[i].depth); return k < 0 ? list.length - i - 1 : k; };
  treeBlocks = [];
  let shut = Infinity;  // inside a folded gallery: its depth
  list.forEach((n, i) => {
    if (n.depth > shut) return;
    shut = Infinity;
    const s = n.s, pages = paged(s), twist = n.kids || pages, open = twist && isOpen(s, n.kids), cur = s.id === state.screen;
    // folded: lit when the active screen is in it (its pages, or a screen under the gallery)
    let inside = cur && pages && !open;
    for (let j = i + 1; !open && n.kids && j < list.length && list[j].depth > n.depth; j++) inside ||= list[j].s.id === state.screen;
    const qsOn = s === home() && qsSel();  // (its Quick settings picked: that row is lit, not the home's)
    // (pages open: the row is lit when the screen itself was picked — a click on it; a page picked — that page's row)
    const whole = cur && state.sel?.type === 'screen' && state.sel.whole;
    const row = h('li', { class: 'layer' + (((cur && (!(pages && open) || whole)) || inside) && !qsOn ? ' sel' : ''), style: `padding-left: ${8 + n.depth * 16}px` },
      h('span', { class: 'layer-icon', html: s === home() ? ICON.home : isDeck(s) ? ICON.facepick : n.kids || isGallery(s) ? ICON.gallery : ICON.screen }),
      h('span', { class: 'layer-name', ondblclick: (e) => rename(e, s.name, (v) => { s.name = v; }) }, s.name),
      twist ? h('button', {
        class: 'icon-btn twist' + (open ? ' open' : ''), html: ICON.chev,
        title: open ? (n.kids ? 'Fold its screens' : 'Hide its pages') : n.kids ? 'Its screens' : 'Its pages',
        onclick: (e) => { e.stopPropagation(); setOpen(s, !open); renderScreens(stage); },
      }) : h('span', { class: 'tag' }, s === home() || s.wf || linkedScreens().includes(s) ? '' : 'not linked'),
      s === home() ? h('span') : h('button', {
        class: 'icon-btn', html: ICON.trash,
        title: n.kids ? T`Delete it and the ${under(i)} screens under it` : 'Delete the screen',
        onclick: (e) => { e.stopPropagation(); removeScreen(s.id); },
      }));
    // (Map: only picked, as a click on it there — the map stays still; Edit, Try: shown in the screen's place)
    row.addEventListener('click', () => { select({ type: 'screen', id: s.id, ...(pages ? { whole: true } : {}) }); if (state.mode !== 'map') stage.focus(s); });
    rows.push(row);
    const block = { node: n, row, pages: [], open: n.kids && open };
    treeBlocks.push(block);
    if (s !== home()) {  // (the face stays first, at the top)
      row.classList.add('sortable');
      row.addEventListener('pointerdown', (e) => {
        if (e.button !== 0 || e.target.closest('button, input') || sorting) return;
        treeDrag = { block, id: e.pointerId, x0: e.clientX, y0: e.clientY, live: false, to: null };
      });
    }
    if (s === home() && homeShade()) rows.push(shadeRow(stage));  // (the home's quick settings: a row under it, not a layer)
    if (n.kids && !open) shut = n.depth;
    if (!pages || !open) return;
    const subs = Array.from({ length: pagesOf(s) }, (_, k) => {
      const sub = h('li', { class: 'layer sub' + (cur && !whole && state.page === k ? ' sel' : ''), style: `padding-left: ${30 + n.depth * 16}px` },
        h('span', { class: 'page-dot' }), h('span', { class: 'layer-name' }, pageName(s, k)));
      sub.addEventListener('click', () => stage.showPage(s, k));
      return sub;
    });
    if (weatherPaged(s)) sortable(subs, (from, to) => { moveCity(from, to); stage.keepPage(); });  // (the cities' order)
    rows.push(...subs);
    block.pages = subs;
  });
  $('screens').replaceChildren(...rows);
}

// The home's quick settings panel (6 Dec 2026, the user's word): in Screens, a row under Home — it is a screen of its own
// on the watch (down from the top edge), not a part of the face; Layers don't list it. A click picks it (its panel on
// the right, the stage shows it open); the bin deletes it. In the project it stays the home's `shade` layer
const homeShade = () => home()?.layers.find((l) => l.type === 'shade') || null;
const qsSel = () => { const l = homeShade(); return !!l && state.sel?.type === 'layer' && state.sel.id === l.id; };
function shadeRow(stage) {
  const l = homeShade();
  const row = h('li', { class: 'layer' + (qsSel() ? ' sel' : ''), style: 'padding-left: 24px' },
    h('span', { class: 'layer-icon', html: ICON.shade }),
    h('span', { class: 'layer-name', ondblclick: (e) => rename(e, l.name, (v) => { l.name = v; }) }, l.name || 'Quick settings'),
    h('span', { class: 'tag' }, ''),
    h('button', { class: 'icon-btn', html: ICON.trash, title: 'Delete the quick settings', onclick: (e) => { e.stopPropagation(); remove(l.id); } }));
  row.addEventListener('click', () => { select({ type: 'layer', id: l.id }); if (state.mode !== 'map') stage.focus(home()); });
  return row;
}

// ---------- Layers of the active screen: the top row is drawn last (in front) ----------

// A layer whose code is not in this PopkaStudio (state.js: setApart): grey, under the others — it is not drawn and not
// loaded, but it stays in the project, at its place, and works again once its code is back. Its bin deletes it
function apartRow(s, a) {
  return h('li', { class: 'layer apart', title: T('Its code is not in this PopkaStudio. The layer stays in the project and works again when the code is back.') },
    h('span', { class: 'layer-icon', html: ICON.apart }), h('span', { class: 'layer-name' }, a.layer.name || a.layer.type),
    h('span', { class: 'tag' }, 'No code'),
    h('button', { class: 'icon-btn', title: 'Delete', html: ICON.trash, onclick: () => removeApart(s, a) }));
}

// The parts of an app or of the map: a layer each, one of each, hidden and never deleted (it would come back)
const PARTS = new Set(['tpart', 'kpart', 'mpart']);
export function renderLayers() {
  const list = $('layers'), s = activeScreen();
  $('layers-title').textContent = s.name;
  // (Timer's screen: its parts on the page being looked at — 31 of them in all, 8 pages; timer.h TV_*)
  const page = timerPaged(s) ? (s.id === state.screen ? state.page : 0) : -1;
  const kpage = talkPaged(s) ? (s.id === state.screen ? state.page : 0) : -1;  // (the Agent's parts: the same)
  const shown = s.layers.filter((l) => l.type !== 'shade' && (page < 0 || l.type !== 'tpart' || tpartOf(l)[2].includes(page))
    && (kpage < 0 || l.type !== 'kpart' || kpartOf(l)[2].includes(kpage))
    && (l.type !== 'mpart' || (mapPartHas(l) && !l.gone)))  // (the map's parts: those its look has, not the deleted)
    .reverse();  // (the top row — drawn last, in front; the shade — in Screens)
  const apart = (s.apart || []).map((a) => apartRow(s, a)).reverse();
  if (!shown.length && !apart.length) {
    list.replaceChildren(h('li', { class: 'empty' }, 'The screen is empty — add elements from above or drag them onto it.'));
    return;
  }
  const rows = shown.map((l) => {
    const sel = state.sel && state.sel.type === 'layer' && state.sel.id === l.id;
    const row = h('li', { class: 'layer' + (sel ? ' sel' : '') + (l.hidden ? ' off' : '') },
      h('span', { class: 'layer-icon', html: iconOf(l) }),
      h('span', { class: 'layer-name', ondblclick: (e) => rename(e, l.name, (v) => { l.name = v; }) },
        l.name, l.tap && screenById(l.tap.to) ? h('span', { class: 'link-dot', title: T('A tap opens {0}', screenById(l.tap.to).name), html: ICON.link }) : null),
      h('button', {
        class: 'icon-btn eye', title: l.hidden ? 'Show' : 'Hide', html: l.hidden ? ICON.eyeOff : ICON.eye,
        onclick: (e) => { e.stopPropagation(); toggleHidden(l.id); },
      }),
      PARTS.has(l.type) && l.type !== 'mpart' ? null : h('button', {  // (a part of Timer's or the Agent's: hidden, never deleted — it would come back)
        class: 'icon-btn', title: 'Delete', html: ICON.trash,
        onclick: (e) => { e.stopPropagation(); remove(l.id); },
      }));
    row.addEventListener('click', () => select({ type: 'layer', id: l.id }));
    return row;
  });
  list.replaceChildren(...rows, ...apart);
  // a row to place `to` of the list: above the one there (going up) or below it (going down)
  sortable(rows, (from, to) => move(shown[from].id, shown[to].id, to < from));
}

// ---------- Screens: a screen dragged to another place in the tree (6 Nov 2026, at the user's word: "drag Weather where
// it should be, and everything it has comes with it"). Grab a row (not the face's) and move it: what it carries — the
// screens under it and its pages — fades, a label follows the pointer, a blue line shows where it goes (indented as it
// will be), or a gallery's row lights up — into it, at the end of its list. Let go — it moves; Esc — nothing. What
// moves is the card that opens it: from its gallery into the new one, at the line's place (its look and its text go
// with it); what is under it comes along by itself (its own cards open those). A screen nothing in a gallery opens (at
// the top) dropped into a gallery gets a new card named after it there; at the top only the order changes. Never: into
// itself or into what it carries, into a screen that is no gallery, a gallery's screen out to the top (its card would
// be lost), the gallery the swipe opens into another one, the pages — a city stays in its Weather screen (they are put
// in order only among themselves). A gallery has room for 24 items (lib/Halo HALO_LIST_MAX) and a screen for 32 layers
const LIST_MAX = 24, LAYERS_MAX = 32;
let treeDrag = null, treeBlocks = [], treeStage = null, treeLine = null, treeGhost = null;
const linkIn = (g, s) => (s.wf ? s : links().find((k) => k.from === g && k.to === s)?.layer || null);  // (a face of the deck — by itself)
// What a dragged screen carries: itself and the screens under it (all of them, folded or not)
function carried(n) {
  const list = screenTree(), at = list.findIndex((q) => q.s === n.s), out = new Set([n.s]);
  for (let i = at + 1; i < list.length && list[i].depth > list[at].depth; i++) out.add(list[i].s);
  return out;
}
// May screen s (now under gallery `from`, null — at the top) go to `to` ({into: gallery or null — the top, ...})?
function canDrop(s, from, to, carry) {
  if (s.wf || (to.into && isDeck(to.into))) return !!s.wf && !!to.into && isDeck(to.into);  // (a face of the deck: its order there, nowhere else)
  if (!to.into) return !from && !(to.ref === home() && to.place === 'before');  // (the top: its own order, the face first)
  const g = to.into;
  if (carry.has(g) || g === home() || !isGallery(g) || s === mainScreen()) return false;
  if (g !== from && linkIn(g, s)) return false;  // (it opens it already)
  if (g === from) return true;
  return listed(g).length < LIST_MAX && g.layers.length < LAYERS_MAX;
}
// Where the pointer is: {into, ref, place, line: [y, depth] | null, lit: row | null} or null (nowhere it may go)
function dropAt(d, y) {
  const blocks = treeBlocks.filter((b) => !d.carry.has(b.node.s));
  for (const b of treeBlocks) {
    const r = b.row.getBoundingClientRect(), bottom = (b.pages.at(-1) || b.row).getBoundingClientRect().bottom;
    if (y < r.top - 1 || y >= bottom + 1) continue;
    if (d.carry.has(b.node.s)) return null;  // (over itself or what it carries)
    const n = b.node, rel = (y - r.top) / r.height;
    const before = n.parent ? { into: n.parent, ref: linkIn(n.parent, n.s), place: 'before' } : { into: null, ref: n.s, place: 'before' };
    const after = b.open ? { into: n.s, ref: null, place: 'start' }  // (an open gallery: at the top of its screens)
      : n.parent ? { into: n.parent, ref: linkIn(n.parent, n.s), place: 'after' } : { into: null, ref: n.s, place: 'after' };
    const into = { into: n.s, ref: null, place: 'end' };
    const gallery = n.s !== home() && isGallery(n.s);
    const pick = y >= r.bottom ? after : gallery && rel > 0.28 && rel < 0.72 ? into : rel < 0.5 ? before : after;
    if (!canDrop(d.s, d.from, pick, d.carry)) return null;
    if (pick === into) return { ...pick, lit: b.row };
    // the line: above this row, or under it (an open gallery — its first screen's place; else — under its pages)
    const ly = pick === before ? r.top - 1 : (pick.place === 'start' ? r.bottom : bottom) + 1;
    return { ...pick, line: [ly, pick === after && b.open ? n.depth + 1 : n.depth] };
  }
  // under the last row: the end of the top
  const last = blocks.filter((b) => !b.node.parent).at(-1);
  if (!last || d.from) return null;
  const end = { into: null, ref: last.node.s, place: 'after' };
  const bottom = treeBlocks.at(-1);
  return { ...end, line: [(bottom.pages.at(-1) || bottom.row).getBoundingClientRect().bottom + 1, 0] };
}
function startTreeDrag(d) {
  d.live = true;
  d.s = d.block.node.s, d.from = d.block.node.parent, d.carry = carried(d.block.node);
  for (const b of treeBlocks) if (d.carry.has(b.node.s)) for (const r of [b.row, ...b.pages]) r.classList.add('carried');
  treeLine = h('div', { class: 'tree-line' });
  const more = d.carry.size - 1;
  treeGhost = h('div', { class: 'tree-ghost' }, h('span', { html: ICON[isDeck(d.s) ? 'facepick' : d.block.node.kids || isGallery(d.s) ? 'gallery' : 'screen'] }), d.s.name,
    more ? h('span', { class: 'n' }, `+${more}`) : null);
  document.body.append(treeLine, treeGhost);
  document.body.classList.add('sorting');
}
document.addEventListener('pointermove', (e) => {
  const d = treeDrag;
  if (!d || e.pointerId !== d.id) return;
  if (!d.live) {
    if (Math.hypot(e.clientX - d.x0, e.clientY - d.y0) < 5) return;  // (a click, not a drag)
    startTreeDrag(d);
  }
  // at the very edge of Screens (or past it), when there is more that way: it scrolls
  const box = $('screens').closest('.screens-panel'), br = box.getBoundingClientRect();
  if (e.clientY < br.top + 10 && box.scrollTop > 0) box.scrollTop -= 8;
  else if (e.clientY > br.bottom - 10 && box.scrollTop + box.clientHeight < box.scrollHeight) box.scrollTop += 8;
  treeGhost.style.transform = `translate(${e.clientX + 14}px, ${e.clientY + 10}px)`;
  for (const r of document.querySelectorAll('#screens .drop-into')) r.classList.remove('drop-into');
  d.to = dropAt(d, e.clientY);
  treeLine.hidden = !d.to?.line;
  if (d.to?.lit) d.to.lit.classList.add('drop-into');
  if (d.to?.line) {
    const lr = $('screens').getBoundingClientRect(), x = lr.left + 6 + d.to.line[1] * 16;
    Object.assign(treeLine.style, { left: x + 'px', top: d.to.line[0] - 1 + 'px', width: lr.right - x - 4 + 'px' });
  }
  document.body.classList.toggle('no-drop', !d.to);
});
function endTreeDrag(keep) {
  const d = treeDrag;
  treeDrag = null;
  if (!d?.live) return;
  clickAfterSort = true;  // (the click that ends a drag picks nothing)
  setTimeout(() => { clickAfterSort = false; });
  treeLine?.remove(), treeGhost?.remove(), treeLine = treeGhost = null;
  document.body.classList.remove('sorting', 'no-drop');
  for (const r of document.querySelectorAll('#screens .carried, #screens .drop-into')) r.classList.remove('carried', 'drop-into');
  if (keep && d.to) moveScreen(d.s, d.from, d.to);
}
document.addEventListener('pointerup', (e) => { if (treeDrag && e.pointerId === treeDrag.id) endTreeDrag(true); });
document.addEventListener('pointercancel', (e) => { if (treeDrag && e.pointerId === treeDrag.id) endTreeDrag(false); });
document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && treeDrag?.live) e.stopPropagation(), endTreeDrag(false); }, true);

// Screen s from gallery `from` (null — the top) to `to`: its card moves into the new gallery's list at the place (More
// that opened it stays and opens nothing — the screen gets a card), or a new card named after it; at the top — the order
export function moveScreen(s, from, to) {
  if (s.wf) return moveFace(s, to.ref || deckFaces()[0], to.place === 'after');
  const link = from && linkIn(from, s);
  if (to.into === from && (to.ref === s || to.ref === link)) return;  // (onto its own place)
  change((p) => {
    if (!to.into) {
      p.screens.splice(p.screens.indexOf(s), 1);
      const k = p.screens.indexOf(to.ref) + (to.place === 'after' ? 1 : 0);
      p.screens.splice(Math.max(1, k), 0, s);  // (the face stays first)
      return;
    }
    const g = to.into;
    let card = link && LISTED.has(link.type) ? link : null;
    if (link && !card) link.tap = null;
    if (card) from.layers.splice(from.layers.indexOf(card), 1);
    else {
      const text = [...s.name].filter((c) => c >= ' ' && c <= '~').join('').trim().slice(0, 39) || 'Card';
      card = newLayer('card', { name: text, text, subtitle: '', tap: { to: s.id, fx: 'a16' } }, g);
    }
    const items = g.layers.filter((l) => LISTED.has(l.type)), first = items.find((l) => l.type !== 'title');
    const k = to.ref && g.layers.includes(to.ref) ? g.layers.indexOf(to.ref) + (to.place === 'after' ? 1 : 0)
      : to.place === 'start' && first ? g.layers.indexOf(first)
        : items.length ? g.layers.indexOf(items.at(-1)) + 1 : g.layers.length;
    g.layers.splice(k, 0, card);
    keepHead(g, card);
  }, { structure: true });
  if (to.into && to.into !== from) saved.note = T`${s.name}: in ${to.into.name} now`;
}

// ---------- A short list put in order by dragging a row (the layers, the cities): the row lifts and follows the
// pointer, the others slide apart to show where it lands; let go — it settles into the gap; Esc — all back ----------
let sorting = null, clickAfterSort = false;
function sortable(rows, onMove) {
  if (rows.length < 2) return;
  rows.forEach((row, k) => {
    row.classList.add('sortable');
    row.addEventListener('pointerdown', (e) => {
      if (e.button !== 0 || e.target.closest('button, input')) return;
      sorting = { rows, k, to: k, y0: e.clientY, id: e.pointerId, row, live: false, onMove };
    });
  });
}
document.addEventListener('pointermove', (e) => {
  const s = sorting;
  if (!s || e.pointerId !== s.id) return;
  const dy = e.clientY - s.y0;
  if (!s.live) {
    if (Math.abs(dy) < 4) return;  // (a click, not a drag)
    s.live = true;
    s.rects = s.rows.map((r) => r.getBoundingClientRect());
    s.step = s.rects[1].top - s.rects[0].top;  // a row and the gap after it
    s.row.classList.add('lifted');
    for (const r of s.rows) if (r !== s.row) r.classList.add('making-room');
    document.body.classList.add('sorting');
  }
  const r0 = s.rects[s.k], d = Math.max(s.rects[0].top - r0.top, Math.min(s.rects.at(-1).bottom - r0.bottom, dy));
  s.row.style.transform = `translateY(${d}px) scale(1.02)`;
  // where it lands: past the middle of a row — that row's place
  const mid = r0.top + r0.height / 2 + d;
  // (held at the end of the list, its middle is right at the last row's: the half pixel the way it goes lets it take
  // the last place, and the first one going up)
  s.to = s.rects.filter((r, i) => i !== s.k && mid + Math.sign(d) * 0.5 > r.top + r.height / 2).length;
  s.rows.forEach((r, i) => {
    if (i === s.k) return;
    const shift = s.k < s.to && i > s.k && i <= s.to ? -s.step : s.k > s.to && i >= s.to && i < s.k ? s.step : 0;
    r.style.transform = shift ? `translateY(${shift}px)` : '';
  });
});
function endSort(keep) {
  const s = sorting;
  sorting = null;
  if (!s?.live) return;
  clickAfterSort = true;  // (the click that ends a drag picks nothing)
  setTimeout(() => { clickAfterSort = false; });
  const to = keep ? s.to : s.k;
  s.row.classList.add('settling');
  s.row.style.transform = `translateY(${(to - s.k) * s.step}px)`;
  if (!keep) for (const r of s.rows) if (r !== s.row) r.style.transform = '';
  setTimeout(() => {
    document.body.classList.remove('sorting');
    for (const r of s.rows) r.style.transform = '', r.classList.remove('lifted', 'settling', 'making-room');
    if (to !== s.k) s.onMove(s.k, to);  // (the list is drawn anew in its new order)
  }, 150);
}
document.addEventListener('pointerup', (e) => { if (sorting && e.pointerId === sorting.id) endSort(true); });
document.addEventListener('pointercancel', (e) => { if (sorting && e.pointerId === sorting.id) endSort(false); });
document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && sorting?.live) e.stopPropagation(), endSort(false); }, true);
document.addEventListener('click', (e) => { if (clickAfterSort) e.stopPropagation(), e.preventDefault(); }, true);

// Double click on a name: edit it in place
function rename(e, name, set) {
  const span = e.currentTarget;
  const input = h('input', { value: name });
  span.replaceChildren(input);
  input.focus(), input.select();
  let done = false;
  const finish = (ok) => {
    if (done) return;
    done = true;
    const v = input.value.trim();
    if (ok && v && v !== name) change(() => set(v), { structure: true });
    else emit('structure');
  };
  input.addEventListener('keydown', (ev) => {
    if (ev.key === 'Enter') finish(true);
    if (ev.key === 'Escape') finish(false);
    ev.stopPropagation();
  });
  input.addEventListener('blur', () => finish(true));
}

export function toggleHidden(id) {
  change(() => { const l = layerById(id); l.hidden = !l.hidden; }, { structure: true });
}

export function remove(id) {
  const s = screenOf(id), l = layerById(id);
  if (l?.type === 'mpart') {  // (the map's part: gone from this look; the map's own panel opens — it has it back)
    change(() => { l.gone = true; }, { structure: true });
    const map = s.layers.find((q) => q.type === 'gpsmap');
    return map && select({ type: 'layer', id: map.id });
  }
  if (l?.type === 'facepick') return removeScreen(s.id);  // (the deck: its card and its faces with it)
  if (l && PARTS.has(l.type)) return l.hidden || toggleHidden(id);  // (a part of Timer's screens: Delete hides it — it is drawn by Timer)
  // A card or the button goes with its own screen if that is still empty (or a single-app section screen) and nothing else opens it
  const own = l && TAPS.has(l.type) && l.tap && screenById(l.tap.to);
  const sectionOnly = own && own.layers.length > 0 && own.layers.every((v) => KINDS[v.type]?.group === 'section');
  const alone = own && !own.apart?.length && (!own.layers.length || (l.type === 'card' && sectionOnly)) && own !== home() && own !== mainScreen() &&
    !screens().some((q) => q.layers.some((v) => v !== l && v.tap?.to === own.id));
  change((p) => {
    s.layers = s.layers.filter((q) => q.id !== id);
    if (alone) p.screens = p.screens.filter((q) => q !== own);
  }, { structure: true });
  if (state.sel && state.sel.id === id) select(null);
}

export function duplicate(id) {
  const l = layerById(id), s = screenOf(id);
  if (!l || PARTS.has(l.type) || l.type === 'facepick' || fromYoutube()) return;  // (Timer's parts, the deck: one of each)
  const copy = JSON.parse(JSON.stringify(l));
  const used = new Set(screens().flatMap((q) => q.layers.map((v) => v.id)));
  let n = 1;
  while (used.has(l.type + n)) n++;
  copy.id = l.type + n, copy.name = l.name + ' copy', copy.dx += 12, copy.dy += 12;
  const to = copy.tap && screenById(copy.tap.to);
  if (TAPS.has(copy.type) && to && !to.layers.length) copy.tap = null;  // (a card's copy gets a screen of its own)
  change(() => s.layers.splice(s.layers.indexOf(l) + 1, 0, copy), { structure: true });
  select({ type: 'layer', id: copy.id });
}

// Rows are shown top = front; in the project the front is last
function move(id, targetId, above) {
  const s = screenOf(id);
  if (screenOf(targetId) !== s) return;
  change(() => {
    const arr = s.layers, from = arr.findIndex((q) => q.id === id);
    const [l] = arr.splice(from, 1);
    const t = arr.findIndex((q) => q.id === targetId);
    arr.splice(above ? t + 1 : t, 0, l);
    keepHead(s, l);  // (a gallery: nothing above its title)
  }, { structure: true });
}

// ---------- Properties ----------
// A number field: label, value, unit; set(v) on typing (one undo step per field while typing)
function num(label, get, set, { step = 1, min, max, unit = '', key }) {
  const input = h('input', { type: 'number', step, min, max });
  input.value = fmt(get(), step);
  input.addEventListener('input', () => {
    const v = parseFloat(input.value);
    if (Number.isFinite(v)) set(clamp(v, min, max), key);
  });
  input.addEventListener('keydown', (e) => e.stopPropagation());
  input.addEventListener('blur', () => { input.value = fmt(get(), step); });
  refreshers.push(() => { if (document.activeElement !== input) input.value = fmt(get(), step); });
  return h('label', { class: 'field' }, h('span', {}, label), input, unit ? h('span', { class: 'unit' }, unit) : null);
}

function slider(label, get, set, { min, max, step = 1, unit = '', key, wide = false }) {
  const range = h('input', { type: 'range', min, max, step });
  range.value = get();
  range.addEventListener('input', () => set(parseFloat(range.value), key));
  refreshers.push(() => { if (document.activeElement !== range) range.value = get(); });
  return h('div', { class: 'slider' + (wide ? ' wide' : '') }, h('label', {}, label), range, num('', get, set, { step, min, max, unit, key }));
}

// Copy and paste a colour (6 Dec 2026, the user's word: "copy the brightness slider's colour, paste it into a button or
// the vacuum"): every colour field has both at its right end, shown on hover — copy takes its colour into the studio's
// own clipboard (kept after a restart: localStorage 'popka.color'; also the computer's, as text), paste puts that one in
// (a "#RRGGBB" copied elsewhere — the computer's clipboard first). The paste button shows the colour it holds
let colorClip = (() => { try { return localStorage.getItem('popka.color') || ''; } catch { return ''; } })();
const clipFields = new Set();  // (the paste buttons on the panel now: their swatch follows a copy)
const hexOf = (t) => { const m = /^\s*#?([0-9a-fA-F]{6})\s*$/.exec(t || ''); return m ? '#' + m[1].toUpperCase() : ''; };
function setClip(v) {
  colorClip = v;
  try { localStorage.setItem('popka.color', v); } catch (e) { /* only for now */ }
  navigator.clipboard?.writeText(v).catch(() => {});
  for (const f of clipFields) f.isConnected ? f() : clipFields.delete(f);
}
const COPY_SVG = '<svg viewBox="0 0 16 16"><rect x="5.5" y="5.5" width="8" height="8" rx="1.6"/><path d="M10.5 3.2V3a1 1 0 0 0-1-1H3.5a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h.3"/></svg>';
const PASTE_SVG = '<svg viewBox="0 0 16 16"><path d="M5.6 2.6H4a1.4 1.4 0 0 0-1.4 1.4v8.6A1.4 1.4 0 0 0 4 14h8a1.4 1.4 0 0 0 1.4-1.4V4A1.4 1.4 0 0 0 12 2.6h-1.6"/><rect x="5.6" y="1.6" width="4.8" height="2.4" rx="1"/></svg>';
const PLAIN_SCREENS = new Set(['timer', 'phone', 'wlink', 'aodset', 'themeset', 'updset', 'mappick', 'facepick']);  // (a whole screen of the watch: nothing to set)
function color(label, read, set, key) {
  const get = () => read() || '#FFFFFF';  // (a layer without this colour: never a broken panel)
  const pick = h('input', { type: 'color' });
  const text = h('input', { type: 'text', spellcheck: 'false', maxlength: '7' });
  const show = () => { pick.value = get().toLowerCase(); if (document.activeElement !== text) text.value = get().toUpperCase(); };
  show();
  pick.addEventListener('input', () => set(pick.value.toUpperCase(), key));
  text.addEventListener('input', () => {
    let v = text.value.trim();
    if (!v.startsWith('#')) v = '#' + v;
    if (/^#[0-9a-fA-F]{6}$/.test(v)) set(v.toUpperCase(), key);
  });
  text.addEventListener('keydown', (e) => e.stopPropagation());
  text.addEventListener('blur', show);
  refreshers.push(show);
  const copy = h('button', { class: 'clip', title: 'Copy the colour', html: COPY_SVG });
  const paste = h('button', { class: 'clip', html: PASTE_SVG });
  const chip = h('span', { class: 'clip-chip' });
  paste.append(chip);
  const mark = () => {
    paste.disabled = !colorClip, chip.style.background = colorClip || 'transparent';
    paste.title = colorClip ? T`Paste ${colorClip}` : T('Paste a colour: copy one first');
  };
  mark();
  clipFields.add(mark);
  copy.addEventListener('click', (e) => {
    e.preventDefault();
    setClip(get().toUpperCase());
    copy.classList.add('done'), setTimeout(() => copy.classList.remove('done'), 700);
  });
  paste.addEventListener('click', async (e) => {
    e.preventDefault();
    let v = colorClip;
    try { v = hexOf(await navigator.clipboard.readText()) || v; } catch (err) { /* the studio's own */ }
    if (!v) return;
    if (v !== colorClip) setClip(v);
    set(v, null), show();
  });
  return h('div', { class: 'color' }, h('label', {}, label), h('div', { class: 'field' }, pick, text, copy, paste));
}

// A row of choices, one lit: options [[value, label], ...]; value — or a getter (the lit one follows it)
function segmented(label, value, options, set) {
  const now = typeof value === 'function' ? value : () => value;
  const buttons = options.map(([v, t]) => {
    const b = h('button', { role: 'radio' }, t);
    b.addEventListener('click', () => set(v));
    return b;
  });
  const mark = () => buttons.forEach((b, i) => {
    const on = options[i][0] === now();
    b.classList.toggle('on', on), b.setAttribute('aria-checked', String(on));
  });
  mark();
  refreshers.push(mark);
  return h('div', { class: 'color' }, h('label', {}, label), h('div', { class: 'seg', role: 'radiogroup', 'aria-label': label }, ...buttons));
}

// A choice: options [[value, label], ...]
function choice(label, value, options, set) {
  const sel = h('select', { class: 'select' }, ...options.map(([v, t]) => h('option', { value: v, selected: v === value }, t)));
  sel.addEventListener('change', () => set(sel.value));
  return h('div', { class: 'color' }, h('label', {}, label), sel);
}

const clamp = (v, lo, hi) => Math.min(hi ?? Infinity, Math.max(lo ?? -Infinity, v));
const fmt = (v, step = 1) => (Math.abs(v - Math.round(v)) < (step < 0.1 ? 0.005 : 0.05) ? String(Math.round(v)) : v.toFixed(step < 0.1 ? 2 : 1));
const NEW = '__new__', NEW_LIST = '__list__';
// Go to's last choices: a new empty screen; for a card or the button — also a new gallery under it (newList)
const newChoices = (l) => fromYoutube() ? [] : [[NEW, '+ New screen'], ...(TAPS.has(l.type) ? [[NEW_LIST, '+ New gallery']] : [])];

let refreshers = [];
let shownFor;

// The panel's head: an icon, the name (an element or text) and what it is; right — on the right: {title, fn} — a trash
// button that deletes it, or an element (a function's switch)
function head(icon, title, kind, right) {
  return h('div', { class: 'props-head' },
    icon ? h('div', { class: 'layer-icon', html: icon }) : null,
    h('div', { class: 'props-name' }, typeof title === 'string' ? h('div', { class: 'props-title' }, title) : title,
      kind instanceof Element ? kind : kind ? h('div', { class: 'props-kind' }, kind) : null),
    right instanceof Element ? right
      : right ? h('button', { class: 'icon-btn del', title: right.title, 'aria-label': right.title, html: ICON.trash, onclick: right.fn }) : null);
}

// Built anew when the selection changes; otherwise only its values are refreshed (typing keeps the focus)
export function renderProps(stage, force = false) {
  const key = JSON.stringify(state.sel);
  if (!force && key === shownFor) return refreshers.forEach((f) => f());
  shownFor = key;
  refreshers = [];
  // Only its head (a screen with nothing to set: its name and bin are in Screens too) — no properties, as with nothing
  // selected: the right card is its own head alone (the board, Load)
  const s = state.sel, show = (parts, keep = false) => {
    parts = parts.filter(Boolean);
    const bare = !keep && parts.every((p) => p.classList.contains('props-head'));
    $('props').replaceChildren(...(bare ? [] : parts));
    $('right').classList.toggle('bare', bare);
  };
  if (s && s.type === 'layer' && layerById(s.id)) return show(layerProps(stage, layerById(s.id)));
  if (s && s.type === 'link' && layerById(s.id)?.tap) return show(linkProps(stage, layerById(s.id)));
  if (s && s.type === 'main' && mainScreen()) return show(mainProps(stage, mainScreen()));
  if (s && (s.type === 'screen' || s.type === 'back') && screenById(s.id)) return show(screenProps(stage, screenById(s.id)));
  if (s && s.type === 'fn' && FN_ROWS.includes(fnRowOf(s.id))) return show(fnProps(fnRowOf(s.id)), true);  // (Bluetooth: its switch alone)
  show([]);  // nothing selected: the head alone
}

const MAP_TEXTS = new Set(['homedist', 'speed', 'kmh', 'dist', 'street']);
// The GPS map's zoom: three of them; a tap on the board — the next one (gpsmap.h GM_ZOOMS)
const mapZoom = (l) => choice('Zoom', l.zoom, MAP_ZOOMS, (v) => change(() => { l.zoom = v; }, { structure: true }));
function layerProps(stage, l) {
  if (l.type === 'shade' && SHADE_OWN) return propsStage = stage, shadeProps(stage, l);  // (the watch's own panel)
  const d = KINDS[l.type], scr = screenOf(l.id);
  const upd = (prop) => (v, key) => change(() => { l[prop] = v; }, { key: l.id + prop });
  const title = h('div', { class: 'props-title' }, l.name);
  refreshers.push(() => { title.textContent = l.name; });  // (a card's name follows its title)
  // (an app someone sent: "Community · by <name>", the name — a link to their GitHub, as a community board's mark)
  const kindLine = d.by ? h('div', { class: 'props-kind' }, 'Community · by ', h('a', { href: d.by.url, target: '_blank', rel: 'noopener' }, d.by.name))
    : T`${d.name} · ${scr.name}`;
  const groups = [head(iconOf(l), title, kindLine, PARTS.has(l.type) && l.type !== 'mpart' ? null : { title: 'Delete', fn: () => remove(l.id) })];  // (Timer's parts: hidden only)
  if (canLink(l) && !RADIO_LINKED.has(l.type)) groups.push(onTap(stage, l));  // (the Radio's: set by what it opens)
  if (LISTED.has(l.type)) {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Position', listOrder(l, scr))));
  } else if (!stuck(l)) {
    const base = () => stage.base(l);  // (asked each time: a turn moves it)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Position'), h('div', { class: 'row' },
      num('X', () => base()[0] + l.dx, (v, k) => upd('dx')(v - base()[0], k), { key: 'x' }),
      num('Y', () => base()[1] + l.dy, (v, k) => upd('dy')(v - base()[1], k), { key: 'y' }))));
  }
  const text = (title, ...extra) => h('div', { class: 'group' }, h('h3', {}, title),
    slider('Size', () => l.size, upd('size'), { min: 8, max: 300, unit: 'px', key: 'size' }),
    slider('Weight', () => l.weight, upd('weight'), { min: 100, max: 1000, step: 10, key: 'weight' }),
    slider('Width', () => l.width, upd('width'), { min: 25, max: 151, key: 'width' }),
    slider('Spacing', () => l.spacing, upd('spacing'), { min: -20, max: 40, unit: 'px', key: 'spacing' }),
    ...extra);
  const scale = (label) => slider(label, () => Math.round(l.scale * 100), (v, k) => upd('scale')(Math.round(v) / 100, k), { min: 20, max: 300, unit: '%', key: 'scale' });
  // A turn round the screen's middle, 0–360° clockwise from the top (kept as -180…180, as the firmware takes it); its
  // place (Position) — once the board's code has drawn it there
  const turn = () => slider('Rotation', () => (Math.round(l.angle ?? 0) + 360) % 360, (v, k) => {
    v = Math.round(v) % 360;
    upd('angle')(v > 180 ? v - 360 : v, k);
    requestAnimationFrame(() => requestAnimationFrame(() => refreshers.forEach((f) => f())));
  }, { min: 0, max: 360, unit: '°', key: 'angle' });
  // The gallery's text: Latin letters (its fonts are HaloWatch's); a card's name follows its title
  // (and the screen it opens, while that is empty and named after it: the board shows that name)
  const words = (label, prop) => textField(label, () => l[prop] ?? '', (v, key) => {
    const named = prop === 'text' && l.type === 'card' && l.name === l.text;
    const own = prop === 'text' && TAPS.has(l.type) && l.tap && screenById(l.tap.to);
    const follows = own && !own.layers.length && own.name === (l.text || '').trim();
    change(() => {
      if (named) l.name = v || 'Card';
      if (follows && v.trim()) own.name = v.trim();
      l[prop] = v;
    }, { key: l.id + prop });
    if (named) renderLayers();  // (not the whole panel: the field keeps the focus)
    if (follows && window.popka?.stage) renderScreens(window.popka.stage);
  });
  if (l.type === 'stars') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Sky'),
      slider('Stars', () => l.count, (v, k) => upd('count')(Math.round(v), k), { min: 10, max: 200, key: 'count' }),
      slider('Brightness', () => Math.round(l.scale * 100), (v, k) => upd('scale')(Math.round(v) / 100, k), { min: 20, max: 200, unit: '%', key: 'scale' }),
      slider('Twinkle', () => Math.round(l.twinkle * 100), (v, k) => upd('twinkle')(Math.round(v) / 100, k), { min: 0, max: 300, unit: '%', key: 'twinkle' }),
      slider('Meteors', () => l.meteors, (v, k) => upd('meteors')(Math.round(v), k), { min: 0, max: 20, unit: '/m', key: 'meteors' }),
      color('Color', () => l.color, upd('color'), 'color')));
  } else if (PIXEL_ART.includes(l.type)) {  // (a trail — only a picture that has one: its length is kept as rainbow)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Picture'), scale('Size'),
      slider('Rotation', () => Math.round(l.angle), (v, k) => upd('angle')(Math.round(v), k), { min: -180, max: 180, unit: '°', key: 'angle' }),
      'rainbow' in l ? slider('Rainbow', () => l.rainbow, (v, k) => upd('rainbow')(Math.round(v * 2) / 2, k), { min: 1, max: 5, step: 0.5, unit: '×', key: 'rainbow' }) : null,
      segmented(l.type === 'parrot' ? 'Notes' : 'Sparkles', () => l.sparkles, [['off', 'Off'], ['around', 'Around'], ['screen', 'Screen']], (v) => upd('sparkles')(v))));
  } else if (l.type === 'stchart') {  // (the goal and the accent — the Steps pill's too)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Chart'), scale('Size'),
      num('Goal', () => l.goal, (v, k) => stepsSet('goal')(Math.round(v), k), { step: 500, min: 100, max: 100000, key: 'goal' }),
      color('Accent', () => l.color, stepsSet('accent'), 'color'),
      color('Other days', () => l.color2, upd('color2'), 'color2'),
      color('Letters', () => l.color3, upd('color3'), 'color3')));
  } else if (l.type === 'curve' && !ROUND) {  // (a rectangle: a straight line, the angle picks its place)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Line'),
      choice('Shows', l.what, CURVES.filter(([v]) => !BOARD.curves || BOARD.curves.includes(v)), (v) => change(() => { l.what = v; }, { structure: true })),
      choice('Place', String(l.angle), LINE_PLACES, (v) => upd('angle')(Number(v)))),
      text('Text', color('Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'curve') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Line'),
      choice('Shows', l.what, CURVES, (v) => change(() => { l.what = v; }, { structure: true })),
      turn(),
      slider('Radius', () => l.radius, upd('radius'), { min: 100, max: 230, unit: 'px', key: 'radius' })),
      text('Text', color('Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'stepring') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Ring'), scale('Thickness'),
      slider('Radius', () => l.radius, upd('radius'), { min: 100, max: 230, unit: 'px', key: 'radius' }),
      num('Goal', () => l.goal, (v, k) => stepsSet('goal')(Math.round(v), k), { step: 500, min: 100, max: 100000, key: 'goal' }),
      color('Accent', () => l.color, stepsSet('accent'), 'color'),
      color('Track', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'batring') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Ring'), scale('Thickness'),
      slider('Radius', () => l.radius, upd('radius'), { min: 100, max: 230, unit: 'px', key: 'radius' }),
      color('Accent', () => l.color, upd('color'), 'color'),
      color('Track', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'weekarc') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Week'), ROUND ? turn() : null,
      ROUND ? slider('Radius', () => l.radius, upd('radius'), { min: 100, max: 230, unit: 'px', key: 'radius' }) : null,
      color('Days gone', () => l.color, upd('color'), 'color'),
      color('Days ahead', () => l.color2, upd('color2'), 'color2'),
      color('Today', () => l.color3, upd('color3'), 'color3')), text('Letters'));
  } else if (l.type === 'infoline') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Line'),
      segmented('Format', () => l.format, INFOS, (v) => change(() => { l.format = v; }, { structure: true }))),
      text('Text', color('Color', () => l.color, upd('color'), 'color'),
        l.format === 'icons' ? color(ROUND ? 'Shoe' : 'High arrow', () => l.color3, upd('color3'), 'color3') : null));
  } else if (l.type === 'forecast') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Forecast'), ROUND ? turn() : null, scale('Icons'),
      ROUND ? slider('Radius', () => l.radius, upd('radius'), { min: 100, max: 210, unit: 'px', key: 'radius' }) : null,
      ROUND ? null : color('Line', () => l.color3, upd('color3'), 'color3'),
      color('Degrees', () => l.color, upd('color'), 'color'),
      color('Hours', () => l.color2, upd('color2'), 'color2')), text('Text'));
  } else if (l.type === 'dateframe') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Frame'),
      slider('Gap', () => l.gap, upd('gap'), { min: 40, max: 330, unit: 'px', key: 'gap' }),
      color('Text', () => l.color, upd('color'), 'color'),
      color('Lines', () => l.color2, upd('color2'), 'color2')), text('Letters'));
  } else if (l.type === 'sclock') {  // (its look is its piece's: Layers → Clock; the colors — what the look calls them)
    const [, , , names] = clockLook(l), keys = ['color', 'color2', 'color3'];
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Clock'), scale('Size'),
      ...names.map((name, j) => (name ? color(name, () => l[keys[j]], upd(keys[j]), keys[j]) : null))));
  } else if (l.type === 'wface') {  // a watch face's part (wface.h, wfglyph.h): its size, what of it is shown, its colors
    const [, name, cols] = WFACE_PARTS.find(([k]) => k === l.part) || WFACE_PARTS[0], shows = WFACE_SHOWS[l.part];
    const pick = (prop, none) => (v) => change(() => { if (v === none) delete l[prop]; else l[prop] = v; }, { structure: true });  // (none — by itself: nothing kept)
    // Which end of its line stands still: the picture stays where it is, so the layer's place goes to that end
    const line = (v) => {
      const was = stage.boxes(scr)[scr.layers.indexOf(l)];
      change(() => {
        if (v === 'middle') delete l.walign; else l.walign = v;
        const now = was && stage.boxNow(l);
        if (now) l.dx = Math.round(l.dx + was[0] - now[0]);
      }, { structure: true });
    };
    groups.push(h('div', { class: 'group' }, h('h3', {}, name), scale('Size'),
      shows ? choice('Shows', l.wshow || shows[0][0], shows, pick('wshow', shows[0][0])) : null,
      wfaceCan(l, 'align') ? choice('Align', l.walign || 'middle', WFACE_ALIGN, line) : null,
      wfaceCan(l, 'dots') ? segmented('Dots', () => l.wdots || 'round', [['round', 'Circle'], ['square', 'Square']], pick('wdots', 'round')) : null,
      wfaceCan(l, 'len') ? slider('Length', () => l.wlen || 378, (v, k) => upd('wlen')(Math.round(v), k), { min: 100, max: 460, unit: 'px', key: 'wlen' }) : null,
      wfaceCan(l, 'deg') ? slider('Degrees', () => l.wdeg || 100, (v, k) => upd('wdeg')(Math.round(v), k), { min: 40, max: 250, unit: '%', key: 'wdeg' }) : null,
      cols.includes('i') ? color('Color', () => l.color, upd('color'), 'color') : null,
      cols.includes('d') ? color(WFACE_DIMS[l.part] || 'Dim', () => l.color2, upd('color2'), 'color2') : null,
      cols.includes('a') ? color('Accent', () => l.color3, upd('color3'), 'color3') : null,
      wfaceCan(l, 'plate') ? h('div', { class: 'switch-row' }, h('label', {}, 'Black plate'), toggle(!!l.wplate, (v) => pick('wplate', false)(v), 'Black plate')) : null));
  } else if (l.type === 'gpsmap') {  // the GPS map (gpsmap.h): its zoom, the car's pace; a tap on the board — the next zoom
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'GPS map'),
      mapZoom(l),
      segmented('Pace', () => l.pace, [['normal', '× 1'], ['fast', '× 3']], (v) => change(() => { l.pace = v; })),
      choice('Look', l.look || 'road', [['road', 'Road'], ['tilt', 'Tilt'], ['wide', 'Wide']], (v) => change(() => { l.look = v; }, { structure: true })),
      choice('Theme', mapTheme(l), MAP_THEMES, (v) => change(() => setMapTheme(l, v), { structure: true })),
      // (Interface and Theme on the board: two carousels behind two cards of the gallery — mappick.h)
      hasMapPicks(state.project) ? null : h('button', { class: 'btn', onclick: () => {
        const g = ROUND ? galleryFor(activeScreen()) || addScreen(stage, null, 'gallery', { card: false }) : mainScreen();
        change((p) => addMapPicks(p, g), { structure: true });
      } }, 'Pick them on the board')));
    const gone = mapPartsGone(scr);
    if (gone.length)  // (what was deleted from this look: a click — back, as it was)
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Deleted layers'), h('div', { class: 'gone-parts' }, ...gone.map((q) =>
        h('button', { class: 'ghost small', onclick: () => { change(() => { q.gone = false; }, { structure: true }); select({ type: 'layer', id: q.id }); } }, '+ ', h('span', {}, q.name))))));
  } else if (l.type === 'mpart') {  // a part of the GPS map, in the look it has now: its place (dragged), size, colours (21 Dec 2026, the user's word)
    const [part, name] = mapPartOf(l), q = mapPartSet(l), map = scr.layers.find((k) => k.type === 'gpsmap');
    const metres = part === 'home' && l.look === 'road' && scr.layers.find((k) => k.type === 'mpart' && k.part === 'homedist');
    requestAnimationFrame(() => requestAnimationFrame(() => refreshers.forEach((f) => f())));  // (its place: once the map has drawn it so)
    const reset = h('button', { class: 'ghost small', title: 'Back to how a new map has it', onclick: () => change(() => { mapPartReset(l); }) }, 'Reset');
    const [vl, own, lo, hi, unit] = q.v || [];
    groups.push(h('div', { class: 'group' }, h('h3', {}, name, reset),
      part === 'map' && map ? mapZoom(map) : null,
      q.size ? slider(q.size, () => Math.round(l.scale * 100), (v, k) => upd('scale')(Math.round(v) / 100, k), { min: 20, max: q.max || 300, unit: '%', key: 'scale' }) : null,
      q.v ? slider(vl, () => (l.v >= 0 ? l.v : own), (v, k) => upd('v')(Math.round(v) === own ? -1 : Math.round(v), k), { min: lo, max: hi, unit, key: 'v' }) : null,
      ...(q.cols || []).map((c, i) => {
        const key = ['color', 'color2'][i];
        return c && color(c[0], () => l[key] || c[1], (v, k) => upd(key)(v === c[1] ? '' : v, k), key);
      }),
      // (Road's mark: with the metres or the icon alone — the layer Way home, shown or not: 22 Dec 2026, the user's word)
      metres ? h('div', { class: 'switch-row' }, h('label', {}, 'Metres to home'),
        toggle(!metres.hidden && !metres.gone, (on) => change(() => { metres.hidden = !on; if (on) metres.gone = false; }, { structure: true }), 'Metres to home')) : null));
  } else if (l.type === 'piece') {  // a piece of development/: its fields as its piece.json has them, its folder
    groups.push(...pieceGroups(stage, l, scale));
  } else if (l.type === 'presence') {  // who is home (presence.h): its look, the two people, the demo
    const name = (key) => textField(key === 'text' ? 'First' : 'Second', () => l[key], (v, k) => upd(key)(v.slice(0, 12), k), key);
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Presence'),
      segmented('Look', () => l.look, PRESENCE_LOOKS, (v) => change(() => { l.look = v; }, { structure: true })),
      scale('Size'),
      segmented('Demo', () => (l.demo ? 'on' : 'off'), [['on', 'On'], ['off', 'Off']], (v) => change(() => { l.demo = v === 'on'; }))),
    h('div', { class: 'group' }, h('h3', {}, 'People'),
      name('text'), color('Color', () => l.color, upd('color'), 'color'),
      name('subtitle'), color('Color', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'agent') {  // (its look: Dot face or Dot orb; a mood of that look, or all of them in turn)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Agent'),
      segmented('Look', () => l.look, AGENT_LOOKS, (v) => change(() => {
        if (l.mood !== 'all' && !AGENT_MOODS[v].some(([m]) => m === l.mood)) l.mood = 'idle';  // (a mood the other look hasn't)
        l.look = v;
      }, { structure: true })),
      choice('Mood', l.mood, [...AGENT_MOODS[l.look], ['all', 'All in turn']], (v) => change(() => { l.mood = v; }, { structure: true })),
      scale('Size'),
      color('Dots', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'morph') {  // Dot morph (morph.h): what it shows, how its dots fly, their colors; Send — the text
    const again = () => { l.replay = ((l.replay ?? 0) + 1) % 64; };  // (the same picture: its dots flow again)
    const say = h('input', { type: 'text', spellcheck: 'false', maxlength: '60', 'aria-label': 'Text' });
    say.value = l.text ?? '';
    const send = () => {
      const t = say.value.replace(/\s+/g, ' ').trim().slice(0, 60);
      if (!t) return;
      change(() => { if (t === l.text && l.picture === 'text') again(); l.text = t; l.picture = 'text'; });
    };
    say.addEventListener('keydown', (e) => { e.stopPropagation(); if (e.key === 'Enter') send(); });
    refreshers.push(() => { if (document.activeElement !== say) say.value = l.text ?? ''; });
    const pal = l.palette, face = l.picture === 'face', grid = (el, c) => (el.querySelector('.seg').classList.add(c), el);
    // (Face — Dot watch face: its pages by swipes on the watch; its own weather by taps, its lines in a language)
    const pick = (v) => change(() => { if (v === l.picture) again(); l.picture = v; }, { structure: (v === 'face') !== face });
    groups.push(h('div', { class: 'group' }, h('h3', {}, face ? 'Dot watch face' : 'Dot morph'),
      grid(segmented('Picture', () => l.picture, MORPH_PICS, pick), 'grid3'),
      face ? segmented('Lines', () => l.lang ?? 'ru', MORPH_LANGS, (v) => change(() => { l.lang = v; })) : null,
      face ? null : segmented('Weather', () => l.weather, MORPH_WX, (v) => change(() => { l.weather = v; if (l.picture !== 'tour') l.picture = 'weather'; })),
      face ? null : h('div', { class: 'color' }, h('label', {}, 'Text'),
        h('div', { class: 'say-row' }, h('label', { class: 'field' }, say), h('button', { class: 'say-send', onclick: send }, 'Send'))),
      segmented('Flight', () => l.flight, MORPH_FLY, (v) => change(() => { l.flight = v; })),
      segmented('Density', () => l.density, MORPH_DENS, (v) => change(() => { l.density = v; })),
      slider('Life', () => l.life, (v, k) => upd('life')(Math.round(v), k), { min: 0, max: 100, unit: '%', key: 'life' }),
      slider('Speed', () => l.speed, (v, k) => upd('speed')(Math.round(v), k), { min: 50, max: 200, unit: '%', key: 'speed' }),
      scale('Size')),
    h('div', { class: 'group' }, h('h3', {}, 'Colors'),
      grid(segmented('Palette', () => l.palette, MORPH_PALS, (v) => change(() => { l.palette = v; }, { structure: (v === 'solid' || v === 'gradient' || v === 'meaning') !== (pal === 'solid' || pal === 'gradient' || pal === 'meaning') || (v === 'gradient') !== (pal === 'gradient') })), 'grid3'),
      pal === 'solid' || pal === 'gradient' || pal === 'meaning' ? color(pal === 'gradient' ? 'From' : 'Dots', () => l.color, upd('color'), 'color') : null,
      pal === 'gradient' ? color('To', () => l.color2, upd('color2'), 'color2') : null));
  } else if (l.type === 'flow') {  // Dot flow (flow.h): the stand's buttons — over Live each goes to the board at once
    const grid = (el, c) => (el.querySelector('.seg').classList.add(c), el);
    if (l.face === 'luma') {
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Luma'), scale('Size'),
        choice('Sky', l.wsky, FLOW_WSKIES.filter(([id]) => ['rain','sun','partly','cloud','snow'].includes(id)),
          (v) => change(() => { l.wsky = v; })),
        segmented('Voice', () => l.avoice, FLOW_AVOICES, (v) => change(() => { l.avoice = v; })),
        slider('Speed', () => l.speed, (v, k) => upd('speed')(Math.round(v), k), { min: 50, max: 200, unit: '%', key: 'speed' })));
    } else {
    // (Notes here — the notifications: T's key of their own, the parrot's Notes are music; English shows "Notes")
    const press = (label, word, fn) => h('div', { class: 'color' }, h('label', {}, label), h('button', { class: 'say-send', onclick: fn }, word));
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Dot flow'),
      grid(segmented('Face', () => l.face, FLOW_FACES.slice(0, 3), (v) => change(() => { l.face = v; if (l.parts) setFlowParts(screenOf(l.id), l); },
        { structure: !!l.parts })), 'grid3'),  // (its parts: the new face's own, at their places)
      segmented('Backdrop', () => l.bg, FLOW_BGS, (v) => change(() => { l.bg = v; })),
      scale('Size'),
      press(T('Notes{0}', ''), 'Bring back', () => change(() => { l.refill = ((l.refill ?? 0) + 1) % 16; }))),
    h('div', { class: 'group' }, h('h3', {}, 'Motion'),  // (one flight: Swarm — its spring by these; flow.h fw_motion)
      slider('Speed', () => l.speed ?? 200, (v, k) => upd('speed')(Math.round(v), k), { min: 50, max: 200, unit: '%', key: 'speed' }),
      slider('Start', () => l.ease_in ?? 41, (v, k) => upd('ease_in')(Math.round(v), k), { min: 0, max: 100, unit: '', key: 'ease_in' }),
      slider('End', () => l.ease_out ?? 69, (v, k) => upd('ease_out')(Math.round(v), k), { min: 0, max: 100, unit: '', key: 'ease_out' }),
      slider('Dots', () => l.dots ?? 42, (v, k) => upd('dots')(Math.round(v), k), { min: 30, max: 120, unit: '%', key: 'dots' })),
    h('div', { class: 'group' }, h('h3', {}, 'Pixels'),  // (the letters out of a pixel font, the dot's kind: flow.h fw_pixels)
      choice('Letters', l.pfont ?? 'vector', FLOW_PFONTS, (v) => change(() => { l.pfont = v; })),
      grid(segmented('Dot', () => l.pdot ?? 'smooth', FLOW_PDOTS, (v) => change(() => { l.pdot = v; })), 'grid3'),
      slider('Dot size', () => l.pfill ?? 84, (v, k) => upd('pfill')(Math.round(v), k), { min: 30, max: 100, unit: '%', key: 'pfill' }),
      segmented('Big pixels', () => l.pbig ?? 'grid', FLOW_PBIG, (v) => change(() => { l.pbig = v; }))),
    h('div', { class: 'group' }, h('h3', {}, 'Weather'),  // (from the right edge on the watch; a choice here shows it: flow.h fw_wxset)
      choice('Screen', l.wview ?? 'big', FLOW_WVIEWS, (v) => change(() => { l.wview = v; })),
      choice('Sky', l.wsky ?? 'rain', FLOW_WSKIES, (v) => change(() => { l.wsky = v; }))),
    h('div', { class: 'group' }, h('h3', {}, 'Panel'),  // (quick settings; a look chosen here opens it: flow.h fw_wxset)
      choice('Look', l.plook ?? 'ours', FLOW_PLOOKS, (v) => change(() => { l.plook = v; })),
      segmented('Top edge', () => l.ptop ?? 'notes', FLOW_PTOPS, (v) => change(() => { l.ptop = v; }))),
    h('div', { class: 'group' }, h('h3', {}, 'Agent'),  // (a finger held on the face; a look chosen here shows it: flow.h fw_wxset)
      choice('Look', l.avar ?? 'below', FLOW_AVARS, (v) => change(() => { l.avar = v; })),
      grid(segmented('Words', () => l.atext ?? 'fade', FLOW_ATEXTS, (v) => change(() => { l.atext = v; })), 'grid2'),
      segmented('Voice', () => l.avoice ?? 'mic', FLOW_AVOICES, (v) => change(() => { l.avoice = v; })),
      // (its words' sizes — each its own: a size chosen here shows it, a demo on the face; flow.h FW_AGZ)
      grid(segmented('Question size', () => l.aqsize ?? '100', FLOW_ASIZES, (v) => change(() => { l.aqsize = v; })), 'grid3'),
      grid(segmented('Answer size', () => l.aasize ?? '100', FLOW_ASIZES, (v) => change(() => { l.aasize = v; })), 'grid3')),
    h('div', { class: 'group' }, h('h3', {}, 'Rebuilding'),
      segmented('Pairing', () => l.pairing, FLOW_PAIRS, (v) => change(() => { l.pairing = v; }))));
    }
  } else if (l.type === 'fpart') {  // a part of Dot flow's face: where it stands (the position above, a drag), its size; the
    // weather — its city (the project's first: the same as the other weather's)
    if (l.part === 'weather') groups.push(citiesGroup(stage, null, true));
    groups.push(h('div', { class: 'group' }, h('h3', {}, FLOW_PARTS.find(([k]) => k === l.part)?.[1] || 'Part'), scale('Size')));
  } else if (l.type === 'shift') {  // Liquid / Focus / Glow / Landing (shift.h): over Live each goes to the board at once
    const press = (label, word, fn) => h('div', { class: 'color' }, h('label', {}, label), h('button', { class: 'say-send', onclick: fn }, word));
    const grid = (el, c) => (el.querySelector('.seg').classList.add(c), el);  // (Dot flow's: its buttons in rows)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Flow'),
      grid(segmented('Look', () => l.look, SHIFT_LOOKS, (v) => change(() => { l.look = v; }, { structure: true })), 'grid2'),  // (four: two rows; Glow — its Grain shows)
      segmented('Tempo', () => l.tempo, SHIFT_TEMPOS, (v) => change(() => { l.tempo = v; })),
      l.look === 'glow' ? slider('Grain', () => l.grain ?? 35, (v, k) => upd('grain')(Math.round(v), k), { min: 0, max: 100, key: 'grain' }) : null,
      scale('Size'),
      press(T('Notes{0}', ''), 'Bring back', () => change(() => { l.refill = ((l.refill ?? 0) + 1) % 16; }))));
  } else if (l.type === 'dotclock') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Dots'), scale('Size'),
      color('Lit', () => l.color, upd('color'), 'color'),
      ROUND ? color('Dark', () => l.color2, upd('color2'), 'color2') : null,
      color('Colon', () => l.color3, upd('color3'), 'color3')));
  } else if (WXW.includes(l.type)) {  // the weather widgets (wxwidgets.h): their own colors, the small words' size
    const small = (label) => h('div', { class: 'group' }, h('h3', {}, label),
      slider('Size', () => l.size2, (v, k) => upd('size2')(Math.round(v), k), { min: 8, max: 60, unit: 'px', key: 'size2' }));
    const sw = (label, prop, on) => h('div', { class: 'switch-row' }, h('label', {}, label),
      toggle(on, (v) => change(() => { l[prop] = v; }, { structure: true }), label));
    const looks = wxLooksOf(l.type);  // (the board's layouts: its passport's "wxlooks")
    if (!ROUND && looks.length > 1)  // (a rectangle's layouts; the clock follows: relayClock; the sizes: relaySizes)
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Layout'), segmented('Layout', () => l.look, looks, (v) => {
        const from = l.look;
        change(() => { l.look = v; relayClock(l, scr, from)(); relaySizes(l, from)(); }, { structure: true });
      })));
    if (l.type === 'wxdigits') {
      groups.push(text('Digits'), h('div', { class: 'group' }, h('h3', {}, 'Lines'), sw('Under the digits', 'lines', l.lines !== false),
        color('Sky', () => l.color, upd('color'), 'color'), color('High and low', () => l.color2, upd('color2'), 'color2')), small('Lines'));
    } else if (l.type === 'wxcurve') {
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Curve'), scale('Icons'),
        color('Degrees', () => l.color, upd('color'), 'color'), color('Hours', () => l.color2, upd('color2'), 'color2')),
      text('Degrees'), small('Hours'));
    } else if (l.type === 'wxbaro') {
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Barometer'),
        color('Needle', () => l.color, upd('color'), 'color'), color('Scale', () => l.color2, upd('color2'), 'color2'),
        color('In 3 hours', () => l.color3, upd('color3'), 'color3')), text('Words'), small('Pressure'));
    } else if (l.type === 'wxwear') {
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Picture'), scale('Size'),
        color('Degrees', () => l.color, upd('color'), 'color')), text('Advice'), small('Degrees'));
    } else if (l.type === 'wxbuddy') {
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Buddy'), scale('Size'),
        color('Bubble', () => l.color, upd('color'), 'color'), color('Degrees', () => l.color2, upd('color2'), 'color2')),
      text('Degrees'));
    } else if (l.type === 'wxpixel') {
      const own = ROUND || l.look !== 'band';  // (6B: the big clock is the screen's own)
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Pixels'), scale('Size'), own ? sw('Clock', 'clock', l.clock !== false) : null,
        own && l.clock !== false ? color('Clock', () => l.color3, upd('color3'), 'color3') : null,
        color('Sky word', () => l.color, upd('color'), 'color')), text('Sky word'));
    } else {
      groups.push(h('div', { class: 'group' }, h('h3', {}, 'Week'), scale('Icons'),
        color('Highs', () => l.color, upd('color'), 'color'), color('Lows and days', () => l.color2, upd('color2'), 'color2'),
        color('Today', () => l.color3, upd('color3'), 'color3')), text('Degrees'), small('Days'));
    }
  } else if (l.type === 'stnum' || l.type === 'stcap') {
    groups.push(text('Text', color('Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'stfoot') {
    groups.push(text('Text', color('Accent', () => l.color, stepsSet('accent'), 'color')));
  } else if (l.type === 'steps') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Pill'), scale('Size'),
      num('Goal', () => l.goal, (v, k) => stepsSet('goal')(Math.round(v), k), { step: 500, min: 100, max: 100000, key: 'goal' }),
      h('div', { class: 'switch-row' }, h('label', {}, 'Background'),
        toggle(l.pill !== false, (on) => change(() => { l.pill = on; }, { structure: true }), 'Background')),
      l.pill !== false ? color('Pill', () => l.color, upd('color'), 'color') : null,
      color('Text', () => l.color2, upd('color2'), 'color2'),
      color('Accent', () => l.color3, stepsSet('accent'), 'color3')));
  } else if (l.type === 'hourly' && !ROUND && !WATCH) {  // (a rectangle: the temperature's line, wxscreen_rect.h; a watch's — a pill)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Chart'), scale('Captions'),
      color('Line', () => l.color, upd('color'), 'color'),
      color('Captions', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'weather' || l.type === 'hourly') {
    if (l.type === 'weather') groups.push(citiesGroup(stage, null, true));
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Pill'), scale('Size'),
      !ROUND && l.type === 'weather' ? h('div', { class: 'switch-row' }, h('label', {}, 'Background'),
        toggle(l.pill !== false, (on) => change(() => { l.pill = on; }, { structure: true }), 'Background')) : null,
      ROUND || l.pill !== false ? color('Pill', () => l.color, upd('color'), 'color') : null,
      color('Text', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'wxicon') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Icon'), scale('Size')));
  } else if (l.type === 'dots') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Dots'),
      color('Current', () => l.color, upd('color'), 'color'),
      color('Others', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'wxhilo') {
    groups.push(text('Text', color(ROUND ? 'High' : 'Sky', () => l.color, upd('color'), 'color'), color(ROUND ? 'Low' : 'High / low', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'arc') {
    groups.push(text('Text', !ROUND ? null : slider('Radius', () => l.radius, upd('radius'), { min: 100, max: 240, unit: 'px', key: 'radius' }),
      color('Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'title' || l.type === 'edge') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Text'), words('Text', 'text'),
      color(l.type === 'edge' ? 'Button' : 'Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'rtime') {
    groups.push(text('Text', color('Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'rname' || l.type === 'rsong') {  // (how wide: the name wraps in it, the song runs in it)
    groups.push(text('Text', slider('Box width', () => l.span, (v, k) => upd('span')(Math.round(v), k), { min: 80, max: 440, unit: 'px', key: 'span' }),
      // the name's top line: narrower — a word that doesn't fit there goes down ("BBC / World Service")
      l.type === 'rname' ? slider('Top line', () => l.span2 ?? l.span, (v, k) => upd('span2')(Math.round(v), k), { min: 60, max: 440, unit: 'px', key: 'span2' }) : null,
      color('Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'rbtn') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Button'),
      segmented('Opens', () => l.what, [['stations', 'Stations'], ['volume', 'Volume']], (v) => change(() => {
        l.what = v;
        const to = radioTarget(scr, v);  // (its link follows: the map's arrow, the board's tap)
        l.tap = to ? { to: to.id, fx: 'a16' } : null;
      }, { structure: true })),
      words('Text', 'text'), iconPicker(() => l.icon, (v) => change(() => { l.icon = v; })), scale('Icon size'),
      color('Color', () => l.color, upd('color'), 'color')), text('Text'));
  } else if (l.type === 'rline') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Line'),
      slider('Length', () => l.span, (v, k) => upd('span')(Math.round(v), k), { min: 4, max: 300, unit: 'px', key: 'span' }),
      color('Color', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'rrays') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Equalizer'),
      segmented('Sides', () => l.sides, [['both', 'Both'], ['left', 'Left'], ['right', 'Right']], (v) => change(() => { l.sides = v; }, { structure: true })),
      scale('Length'),
      color('Rays', () => l.color, upd('color'), 'color'),
      color('Loud', () => l.color2, upd('color2'), 'color2'),
      color('Loudest', () => l.color3, upd('color3'), 'color3')));
  } else if (l.type === 'rplay') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Button'),
      color('Button', () => l.color, upd('color'), 'color'),
      color('Text', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'display' || l.type === 'battery' || l.type === 'music' || l.type === 'recorder' || l.type === 'radio' || l.type === 'charge' || KINDS[l.type]?.game
    || l.type === 'rbrowse' || l.type === 'rfolder' || l.type === 'rvolume' || PLAIN_SCREENS.has(l.type)) {
    // (HaloWatch's screen as it is: nothing to set)
  } else if (l.type === 'talk') {  // (talk.h TkCfg: the sizes — its fonts, the rest its numbers; -1 — its own, shown as it is)
    const px = (label, key, min, max) => slider(label, () => talkValue(l, key), (v, k) => upd(key)(Math.round(v), k), { min, max, unit: 'px', key, wide: true });
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Question'),
      px('Size', 'tk_qsize', 16, 60), ROUND ? px('Edge', 'tk_edge', 0, 80) : px('Sides', 'tk_qside', 0, 160)),
    h('div', { class: 'group' }, h('h3', {}, 'Answer'),
      px('Question size', 'tk_tsize', 10, 40), px('Size', 'tk_asize', 14, 48),
      ...(ROUND ? [px('Top', 'tk_top', 0, 160), px('Gap', 'tk_gap', 0, 160)]  // (a round screen: the text follows the glass — talk.h TK_FIT)
        : [px('Left', 'tk_left', 0, 160), px('Right', 'tk_right', 0, 160), px('Top', 'tk_top', 0, 160)]), px('Bottom', 'tk_bottom', 0, 200)));
  } else if (l.type === 'kpart') {  // a part of the Agent's screens: its place (dragged), its size, its colors (21 Dec 2026, the user's word)
    const [part, name, , shape, cols] = kpartOf(l);
    const ag = scr.layers.find((q) => q.type === 'talk');  // (a text's size and margins are the Agent's: its fonts, its numbers)
    const px = (label, key, min, max) => (ag ? slider(label, () => talkValue(ag, key), (v) => change(() => { ag[key] = Math.round(v); }, { key: ag.id + key }), { min, max, unit: 'px', key, wide: true }) : null);
    const reset = h('button', { class: 'ghost small', title: 'Back to the Agent’s own look', onclick: () => change(() => {
      Object.assign(l, { dx: 0, dy: 0, scale: 1 }, kpartColors(part));
    }) }, 'Reset');
    groups.push(h('div', { class: 'group' }, h('h3', {}, name, reset),
      ...(shape === 'glow' ? [scale('Size')]
        : part === 'question' ? [px('Size', 'tk_qsize', 16, 60), ROUND ? px('Edge', 'tk_edge', 0, 80) : px('Sides', 'tk_qside', 0, 160)]
          : part === 'topq' ? [px('Size', 'tk_tsize', 10, 40), px('Top', 'tk_top', 0, 160), ...(ROUND ? [px('Edge', 'tk_edge', 0, 80)] : [])]
            : ROUND ? [px('Size', 'tk_asize', 14, 48), px('Gap', 'tk_gap', 0, 160), px('Bottom', 'tk_bottom', 0, 200), px('Edge', 'tk_edge', 0, 80)]
              : [px('Size', 'tk_asize', 14, 48), px('Left', 'tk_left', 0, 160), px('Right', 'tk_right', 0, 160), px('Bottom', 'tk_bottom', 0, 200)]),
      ...cols.map(([label, def], i) => { const key = ['color', 'color2'][i]; return color(label, () => l[key] || def, upd(key), key); })));
  } else if (l.type === 'pomodoro') {  // the watch's starting settings (pomodoro.h: its Settings change them there)
    const mins = (label, prop, max) => slider(label, () => l[prop], (v, k) => upd(prop)(Math.round(v), k), { min: 1, max, unit: 'min', key: prop, wide: true });
    const sw = (label, prop) => h('div', { class: 'switch-row' }, h('label', {}, label),
      toggle(!!l[prop], (v) => change(() => { l[prop] = v; }, { structure: true }), label));
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Duration'),
      mins('Focus', 'pm_focus', 90), mins('Short break', 'pm_short', 30), mins('Long break', 'pm_long', 60),
      slider('Long break after', () => l.pm_after, (v, k) => upd('pm_after')(Math.round(v), k), { min: 2, max: 8, unit: '', key: 'pm_after', wide: true })),
      // (a board without a speaker — no Speaker in its passport's "has", the WT32: no Sound, the screen flashes)
      h('div', { class: 'group' }, h('h3', {}, 'Notifications'), (BOARD.has || []).includes('Speaker') ? sw('Sound', 'pm_sound') : null, sw('Auto-start', 'pm_auto')));
  } else if (l.type === 'vacuum') {  // (three pages, each element a part layer — the list; here the modes' colors)
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Vacuum'),
      choice('Pages', l.order || VACUUM_ORDERS[0], VACUUM_ORDERS.map((o) => [o, orderName(o)]), (v) => change(() => { l.order = v; }, { structure: true })),
      color('Vacuum', () => l.color || '#FFB547', upd('color'), 'color'),
      color('Mop', () => l.color2 || '#7CC4FF', upd('color2'), 'color2'),
      color('Dock', () => l.color3 || '#6DD58C', upd('color3'), 'color3')));
  } else if (l.type === 'vpart') {  // a part of Vacuum's Pages: its size (a corner too; a text's font with it), its colors
    const [, name, , words, cols] = vpartOf(l);
    groups.push(h('div', { class: 'group' }, h('h3', {}, name), scale('Size'),
      ...cols.map(([label, def], i) => { const key = ['color', 'color2', 'color3'][i]; return color(label, () => l[key] || def, upd(key), key); })));
  } else if (l.type === 'tpart') {  // a part of Timer's screens: its size, stretch, corners, colors (12 Dec 2026, the user's word)
    const [part, name, , shape, cols, corners] = tpartOf(l);
    const pct = (label, key, min = 20, max = 400) => slider(label, () => Math.round((l[key] ?? 1) * 100), (v, k) => upd(key)(Math.round(v) / 100, k), { min, max, unit: '%', key });
    const px = (label, key, n) => slider(label, () => tpartCorners(l)[n], (v, k) => upd(key)(Math.round(v), k), { min: 0, max: 200, unit: 'px', key });
    const reset = h('button', { class: 'ghost small', title: 'Back to Timer’s own look', onclick: () => change(() => {
      Object.assign(l, { dx: 0, dy: 0, scale: 1, sw: 1, sh: 1, ri: -1, ro: -1 });
      ['color', 'color2', 'color3'].forEach((key, i) => { l[key] = cols[i] ? cols[i][1] : '#000000'; });
    }) }, 'Reset');
    const glass = corners && corners[1] === 'g' ? 'At glass' : 'Outer';  // (the corners on the outside: along the glass)
    groups.push(h('div', { class: 'group' }, h('h3', {}, name, reset), scale('Size'),
      ...(shape === 'box' || shape === 'grid' ? [pct('Width', 'sw'), pct('Height', 'sh'), px('Corners', 'ri', 0), px(glass, 'ro', 1)]
        : shape === 'ring' ? [pct('Thickness', 'sh')]
          : shape === 'ticks' ? [pct('Length', 'sh'), pct('Thickness', 'sw')] : []),
      ...cols.map(([label, def], i) => { const key = ['color', 'color2', 'color3'][i]; return color(label, () => l[key] || def, upd(key), key); })));
  } else if (l.type === 'video') {
    groups.push(clipsGroup(h, ICON), streamGroup(h, ICON));
  } else if (l.type === 'shade') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Panel'),
      SHADE_LOOKS.length > 1 && !home().layers.some((q) => q.type === 'gpsmap') ? choice('Look', l.look, SHADE_LOOKS, (v) => change(() => { l.look = v; }, { structure: true })) : null,
      color('Accent', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'devcard') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Card'),
      choice('Shows', l.what, DEVS, (v) => change(() => { l.what = v; }, { structure: true })), words('Label', 'text'),
      iconPicker(() => l.icon, (v) => change(() => { l.icon = v; })),
      color('Accent', () => l.color, upd('color'), 'color'),
      color('Card', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'device') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Screen'),
      choice('Shows', l.what, DEVS.filter(([k]) => k !== 'bat'), (v) => change(() => { l.what = v; }, { structure: true })),
      color('Accent', () => l.color, upd('color'), 'color')));
  } else if (l.type === 'card') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Card'), words('Title', 'text'), l.tap && isDeck(screenById(l.tap.to)) ? null : words('Subtitle', 'subtitle'),  // (Watch faces: the face that is on)
      iconPicker(() => l.icon, (v) => change(() => { l.icon = v; })),
      color('Circle', () => l.color, upd('color'), 'color'),
      color('Card', () => l.color2, upd('color2'), 'color2')));
  } else if (l.type === 'scroll') {
    groups.push(h('div', { class: 'group' }, h('h3', {}, 'Indicator'),
      color('Thumb', () => l.color, upd('color'), 'color'),
      color('Track', () => l.color2, upd('color2'), 'color2')));
  } else {
    groups.push(text('Text', color('Color', () => l.color, upd('color'), 'color')));
  }
  if (TIMED.has(l.type)) groups.push(timeGroup());
  if (WORDY.has(l.type) && !(l.type === 'wface' && wfaceMute(l))) {  // (its words: the project's language, or its own — lang.h)
    groups.push(h('div', { class: 'group' }, segmented('Language', () => l.words || '', WORDS,
      (v) => change(() => { if (v) l.words = v; else delete l.words; }, { structure: true }))));
  }
  return groups;
}

// The time the watch shows — the same for all its clocks and dates: from Wi-Fi (the Wi-Fi function) or from the
// computer (over USB after Flash), the zone, 12 or 24 hours. Wi-Fi picked — the Wi-Fi window (wifi.js): the networks
// the board sees, a password, Save — and only then Wi-Fi is on
const TIMED = new Set(['date', 'clock', 'arc']);
function zoneOptions() {
  const mins = -new Date().getTimezoneOffset();
  const sign = mins >= 0 ? '+' : '-';
  const ah = Math.floor(Math.abs(mins) / 60), am = Math.abs(mins) % 60;
  const utc = am ? `UTC${sign}${ah}:${String(am).padStart(2, '0')}` : `UTC${sign}${ah}`;
  return ZONES.map(([n]) => [n, n === 'Auto' ? T`Auto (${utc})` : n]);  // (Auto: this computer's zone — studio.py resolve_tz)
}
function timeGroup() {
  return h('div', { class: 'group' }, h('h3', {}, 'Time'),
    POPKAWATCH ? null : segmented('From', () => (fnOf('wifi').on ? 'wifi' : 'computer'), [['wifi', 'Wi-Fi'], ['computer', 'Computer']],
      (v) => (v === 'wifi' ? openWifi() : setFn('wifi', { on: false }, { structure: true }))),
    choice('Zone', timeOf().zone, zoneOptions(), (v) => setTime({ zone: v })),
    segmented('Clock', () => (timeOf().h24 ? '24' : '12'), [['12', '12 h'], ['24', '24 h']], (v) => setTime({ h24: v === '24' })));
}

// A title's or a card's place in its list: a step up, a step down
function listOrder(l, s) {
  const items = listed(s), k = items.indexOf(l);
  if (k < 0) return null;
  return h('span', { class: 'order' },
    h('button', { class: 'icon-btn', title: 'Move up', 'aria-label': 'Move up', html: ICON.up, disabled: k === 0, onclick: () => moveInList(l.id, k - 1) }),
    h('button', { class: 'icon-btn', title: 'Move down', 'aria-label': 'Move down', html: ICON.down, disabled: k === items.length - 1, onclick: () => moveInList(l.id, k + 1) }));
}

// A text field (one undo step per field while typing)
function textField(label, get, set, key, { max = 39, only = /[^\x20-\x7e]/g } = {}) {
  const input = h('input', { type: 'text', spellcheck: 'false', maxlength: String(max) });
  input.value = get();
  input.addEventListener('input', () => set(input.value.replace(only, ''), key));
  input.addEventListener('keydown', (e) => e.stopPropagation());
  input.addEventListener('blur', () => { input.value = get(); });
  refreshers.push(() => { if (document.activeElement !== input) input.value = get(); });
  return h('div', { class: 'color' }, h('label', {}, label), h('label', { class: 'field' }, input));
}

// A piece of development/: a row for each of its fields (piece.json), its size; what is wrong with it; the way to its
// code — its folder, or for one that came with PopkaStudio a copy of one's own (an update changes the first, never the copy)
function pieceGroups(stage, l, scale) {
  const p = pieceOf(l.piece), trouble = troubleOf(p);
  const row = (f) => {
    const label = say(p, f.name), get = () => valueOf(l, f);
    const set = (v, key) => change(() => { l.vals = { ...l.vals, [f.key]: v }; }, { key: l.id + '.' + (key || f.key) });
    if (f.kind === 'color') return color(label, get, set, f.key);
    if (f.kind === 'number') return slider(label, get, set, { min: f.min, max: f.max, step: f.step, unit: f.unit, key: f.key });
    if (f.kind === 'switch') return segmented(label, () => (get() ? 'on' : 'off'), [['on', 'On'], ['off', 'Off']], (v) => set(v === 'on'));
    if (f.kind === 'text') return textField(label, get, set, f.key, { max: f.slot ? 39 : 120, only: /[^ -~А-яЁё°«»…–—№]/g });
    const of = f.of.map((v) => [v, say(p, v)]);
    return of.length < 4 && of.every(([, t]) => t.length < 9) ? segmented(label, get, of, set) : choice(label, get(), of, set);
  };
  const button = (text, fn) => h('button', { class: 'btn', onclick: fn }, text);
  return [trouble ? h('div', { class: 'group' }, h('div', { class: 'piece-bad', translate: 'no' }, trouble)) : null,
    h('div', { class: 'group' }, h('h3', {}, pieceName(p)), scale('Size'), ...p.fields.map(row)),
    fromYoutube() ? null : h('div', { class: 'group' }, p.mine ? button('Open its folder', () => openFolder(p.id))
      : button('Make my own copy', async (e) => {
        e.target.disabled = true;
        try {
          const mine = pieceOf(await copyPiece(p.id, T`${p.name} — mine`));
          change(() => { l.piece = mine.id, l.name = mine.name; }, { structure: true });
        } catch (err) { saved.note = T`Not made: ${err.message}`, e.target.disabled = false; }
      }))];
}

// The cards' icons (Font Awesome, as gl_ic24 has them) in a grid
function iconPicker(get, set) {
  const grid = h('div', { class: 'icons' }, ...Object.entries(ICONS).map(([k, code]) => {
    const b = h('button', { class: 'icon-pick', title: k, 'aria-label': k, 'data-k': k }, String.fromCodePoint(code));
    b.addEventListener('click', () => set(k));
    return b;
  }));
  const mark = () => { for (const b of grid.children) b.classList.toggle('on', b.dataset.k === get()); };  // (data-k: the title may be translated)
  mark();
  refreshers.push(mark);
  return h('div', { class: 'color' }, h('label', {}, 'Icon'), grid);
}

// Go to: which screen a tap on this layer opens (a layer of the face — over it, Fade; a card or the button — Android 16)
function onTap(stage, l) {
  const others = targetsFor(l), gallery = TAPS.has(l.type);
  const value = l.tap && others.some((s) => s.id === l.tap.to) ? l.tap.to : '';
  return h('div', { class: 'group' }, choice('Go to', value, [['', 'Nothing'], ...others.map((s) => [s.id, s.name]), ...newChoices(l)], (v) => {
    if (v === NEW) return addScreen(stage, l.id);
    if (v === NEW_LIST) return addScreen(stage, l.id, 'list');
    change(() => { l.tap = v ? { to: v, fx: gallery ? 'a16' : l.tap?.fx || 'fade' } : null; }, { structure: true });
    renderProps(stage, true);
  }));
}

// A link (a line from a layer to a screen): where it goes
function linkProps(stage, l) {
  const to = screenById(l.tap.to), from = screenOf(l.id);
  return [
    head(ICON.link, `${l.name} → ${to.name}`, T`Link · ${from.name}`,
      { title: 'Remove the link', fn: () => { change(() => { l.tap = null; }, { structure: true }); select(null); } }),
    h('div', { class: 'group' }, choice('Go to', to.id, [...targetsFor(l).map((s) => [s.id, s.name]), ...newChoices(l)], (v) => {
      if (v === NEW) return addScreen(stage, l.id);
      if (v === NEW_LIST) return addScreen(stage, l.id, 'list');
      change(() => { l.tap.to = v; }, { structure: true });
      renderProps(stage, true);
    })),
  ];
}

// The gallery: a swipe up on the face opens it
function mainProps(stage, m) {
  return [
    head(ICON.gallery, `${home().name} → ${m.name}`, swipeLabel(),
      { title: 'Remove', fn: () => { change((p) => { p.main = null; }, { structure: true }); select(null); } }),
    h('div', { class: 'group' }, mainChoice(stage), swipeWays(stage)),
  ];
}

const swipeLabel = () => (swipeOf() === 'side' ? 'Swipe left' : 'Swipe up');
// Which screen a swipe up on the face opens (to the left — with the project's swipes sideways)
function mainChoice(stage) {
  const m = mainScreen();
  return choice(swipeLabel(), m ? m.id : '', [['', 'Nothing'], ...screens().slice(1).map((s) => [s.id, s.name])], (v) => {
    change((p) => {
      p.main = v || null;
      for (const l of p.screens[0].layers) if (l.tap && l.tap.to === v) l.tap = null;  // the gallery is not opened by a tap
    }, { structure: true });
    renderProps(stage, true);
  });
}

// The project's swipes (web/mockups/swipe-direction.html, variant D): two tiles, each a picture in this board's own
// shape (round, wide, tall or square) — the home screen with the gallery coming in from the bottom or from the right,
// the arrow the finger's way. Up: as HaloWatch, back down from the top edge; Left: back to the right from the left edge
let waysN = 0;
function swipeWays(stage) {
  const way = swipeOf();
  return h('div', { class: 'swipe-ways', role: 'radiogroup', 'aria-label': 'Swipe' }, ...SWIPES.map(([v, en]) => {
    const label = RU ? { up: 'Вверх', side: 'Влево' }[v] : en;  // ("Left" is also a side: the dictionary has one word for it)
    const b = h('button', { class: 'sway' + (v === way ? ' on' : ''), role: 'radio', 'aria-checked': String(v === way),
      html: swipePicture(v === 'side') });
    b.append(h('b', {}, label));
    b.addEventListener('click', () => { if (v !== swipeOf()) setSwipe(v), renderProps(stage, true); });
    return b;
  }));
}
function swipePicture(side) {
  const k = Math.min(86 / TW, 56 / TH), w = TW * k, h = TH * k, u = Math.min(w, h), id = `way${++waysN}`;
  const f = (n) => Math.round(n * 10) / 10;
  const shape = (x, y, more) => (ROUND ? `<circle cx="${f(x + w / 2)}" cy="${f(y + h / 2)}" r="${f(w / 2)}" ${more}/>`
    : `<rect x="${f(x)}" y="${f(y)}" width="${f(w)}" height="${f(h)}" rx="${f(CORNER ? CORNER * k : u * 0.12)}" ${more}/>`);
  const bar = (x, y, bw, bh, cls) => `<rect class="${cls}" x="${f(x)}" y="${f(y)}" width="${f(bw)}" height="${f(bh)}" rx="${f(bh / 2)}"/>`;
  // The gallery: the same screen 60 % of the way in, its cards along its top (up) or down its left side (left)
  const gx = side ? w * 0.62 : 0, gy = side ? 0 : h * 0.62;
  const cards = side
    ? bar(gx + w * 0.08, h * 0.3, w * 0.5, u * 0.13, 'c') + bar(gx + w * 0.08, h * 0.52, w * 0.4, u * 0.13, 'c2')
    : bar(w * 0.2, gy + h * 0.08, w * 0.6, u * 0.13, 'c') + bar(w * 0.26, gy + h * 0.25, w * 0.48, u * 0.13, 'c2');
  // The home: its clock (and the date over it) in the part that stays
  const hx = side ? w * 0.29 : w / 2, hy = side ? h * 0.5 : h * 0.29, cw = Math.min(side ? w * 0.36 : w * 0.56, u * 0.66);
  const home = bar(hx - cw / 2, hy - u * 0.04, cw, u * 0.15, 'k') + bar(hx - cw * 0.3, hy - u * 0.15, cw * 0.6, u * 0.06, 'k2');
  // The finger: from inside the gallery towards the home
  const arrow = side
    ? `M${f(w * 0.92)} ${f(h / 2)}H${f(w * 0.6)}m${f(u * 0.1)} ${f(-u * 0.1)}-${f(u * 0.1)} ${f(u * 0.1)} ${f(u * 0.1)} ${f(u * 0.1)}`
    : `M${f(w / 2)} ${f(h * 0.92)}V${f(h * 0.6)}m${f(-u * 0.1)} ${f(u * 0.1)} ${f(u * 0.1)}-${f(u * 0.1)} ${f(u * 0.1)} ${f(u * 0.1)}`;
  return `<svg viewBox="-1.5 -1.5 ${f(w + 3)} ${f(h + 3)}" width="${f(w + 3)}" height="${f(h + 3)}" aria-hidden="true">
    <defs><clipPath id="${id}">${shape(0, 0, '')}</clipPath></defs>
    ${shape(0, 0, 'class="scr"')}
    <g clip-path="url(#${id})">${shape(gx, gy, 'class="gal"')}${cards}</g>
    ${home}<path class="fin-bg" d="${arrow}"/><path class="fin" d="${arrow}"/>${shape(0, 0, 'class="rim"')}</svg>`;
}

// A function: its switch in the head; Always On — after how long idle, how bright, out of it on the watch face or where
// it was; a button — what a press does (a lock is Always On with the touch off; a long press of that button unlocks)
const AFTER = [[5, '5 s'], [10, '10 s'], [15, '15 s'], [30, '30 s'], [60, '1 m']];
// Always On's brightness (the panel's 0x51, of 255): four steps and your own. Measured on the 2.06 (30 Nov 2026, pbench:
// boards/amoled206/hardware.md) — the panel ~2.1 mA in Always On, each 10 % ~0.2 mA more on a Dot flow face (7 % of a
// white screen's light; a whole white screen ~2.7 mA): a choice for the eye more than for the battery
// (Normal — the board's own: the LCD 1.83's is 51, its light follows a steep curve; Bright is then halfway to Max)
const aodBright = () => {
  const n = BOARD.aod_bright ?? 24;
  return [[13, 'Dim'], [n, 'Normal'], [n < 51 ? 51 : Math.round((n + 89) / 2), 'Bright'], [89, 'Max']];
};
let aodOwn = false;  // Custom picked: its slider shown, even at one of the steps' values
const aodStep = (v) => aodBright().some(([b]) => b === v);
// Lying still this long — Always On goes dark, moved — Always On again (power.h FN_AOD_STILL; the passport's "still":
// a board whose motion sensor can only note motion while it sleeps — the 2.06; 30 Nov 2026). Not with Steps (its
// pedometer takes the sensor): studio.py writes 0 then
const AOD_STILL = [[0, 'Never'], [2, '2 m'], [5, '5 m'], [15, '15 m']];
// What brings the screen back from Always On or dark (power.h: FN_WAKE_*) — whether the watch went there by itself or
// by a button: a touch, picking it up, a button. At least one stays on (its switch can't be turned off); with a Steps
// layer the motion sensor is the pedometer's — no Raise
const WAKE = [['tap', 'Tap', 'tap'], ['raise', 'Raise', 'raise'], ['btn', 'Buttons', 'buttons']];
function wakeGroup() {
  const f = fnOf('aod'), steps = screens().some((s) => s.layers.some((l) => STEP_FAMILY.has(l.type)));
  const raise = f.raise && !steps && !lacks('raise');
  const on = (k) => (k === 'raise' ? raise : k === 'btn' ? f.btn || !(f.tap || raise) : f[k]);
  const ways = WAKE.filter(([k]) => !lacks(k)), left = ways.filter(([k]) => on(k)).length;
  return h('div', { class: 'group' }, h('h3', {}, 'Wake up'), h('ul', { class: 'layers wake' }, ...ways.map(([k, name, icon]) => {
    const sw = toggle(on(k), (v) => setFn('aod', { [k]: v }, { structure: true }), name);
    if ((k === 'raise' && steps) || (on(k) && left === 1)) sw.disabled = true;  // (the last way; Steps has the sensor)
    if (k === 'raise' && steps) sw.title = 'Steps has the motion sensor';
    return h('li', { class: 'layer fn' + (on(k) ? '' : ' off') }, h('span', { class: 'layer-icon', html: ICON[icon] }),
      h('span', { class: 'layer-name' }, name), h('span'), sw);
  })));
}

// What a button does: nothing, the screen off, Always On (the button again — back), Always On locked (its long press —
// back)
const PRESS = [['none', 'Nothing'], ['off', 'Screen off'], ['aod', 'Always On'], ['lock', 'Lock']];
function pressOf(id) {
  // (a one-button board, its passport's "one_button": BOOT's click turns the screens, this is its long press — never nothing)
  const one = id === 'boot' && !!BOARD.one_button, press = one ? PRESS.filter(([v]) => v !== 'none') : PRESS;
  const now = () => (fnOf(id).on ? fnOf(id).act : one ? 'off' : 'none');
  const buttons = press.map(([v, t]) => {
    const b = h('button', { role: 'radio' }, t);
    b.addEventListener('click', () => setFn(id, v === 'none' ? { on: false } : { on: true, act: v }, { structure: true }));
    return b;
  });
  const mark = () => buttons.forEach((b, i) => {
    const on = press[i][0] === now();
    b.classList.toggle('on', on), b.setAttribute('aria-checked', String(on));
  });
  mark();
  refreshers.push(mark);
  return h('div', { class: 'seg grid2', role: 'radiogroup', 'aria-label': FUNCTIONS[id].name }, ...buttons);
}
// Theme (theme.h): the whole interface in one colour. Its hours — whole ones, as the watch's own screen has them
const hhmm = (m) => `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;
const THEME_HOURS = Array.from({ length: 24 }, (_, k) => [String(k * 60), hhmm(k * 60)]);
// Where a section's screen is, for a note: "Gallery › Settings › Display" (or "gallery")
const galPath = (k) => (SECTION_PATH[k] ? [T('Gallery'), ...SECTION_PATH[k].map((q) => T(q))].join(' › ') : T('gallery'));
const THEME_DAYS = [[1, 'Mo'], [2, 'Tu'], [3, 'We'], [4, 'Th'], [5, 'Fr'], [6, 'Sa'], [0, 'Su']];
function themeProps() {
  const id = 'theme', f = fnOf(id), set = (v) => setFn(id, v, { structure: true });
  // (its screen comes to Gallery › Settings › Display with it, once — as Always On's)
  const turn = (on) => {
    set({ on });
    if (on && PALETTE_STAGE && fits('themeset') && !hasThemeset()) toGallery(PALETTE_STAGE, 'themeset', true);
  };
  const days = h('div', { class: 'seg', role: 'group', 'aria-label': 'Days' }, ...THEME_DAYS.map(([bit, t]) => {
    const b = h('button', { class: f.days >> bit & 1 ? 'on' : '', 'aria-pressed': String(!!(f.days >> bit & 1)) }, t);
    b.addEventListener('click', () => set({ days: (fnOf(id).days ^ (1 << bit)) || 127 }));
    return b;
  }));
  return [head(ICON.theme, 'Theme', 'Function', toggle(f.on, turn, 'Theme')),
    h('div', { class: 'group' + (f.on ? '' : ' dim-off') },
      color('Color', () => fnOf(id).color, (v, key) => setFn(id, { color: v }, { key }), 'theme-color'),
      slider('Brightness', () => fnOf(id).bright, (v, key) => setFn(id, { bright: Math.round(v) }, { key }), { min: 5, max: 100, unit: '%', key: 'theme-bright' })),
    h('div', { class: 'group' + (f.on ? '' : ' dim-off') },
      h('div', { class: 'switch-row' }, h('label', {}, 'Schedule'), toggle(!!f.sched, (v) => set({ sched: v }), 'Schedule')),
      f.sched ? choice('From', String(f.from - f.from % 60), THEME_HOURS, (v) => set({ from: +v })) : null,
      f.sched ? choice('To', String(f.to - f.to % 60), THEME_HOURS, (v) => set({ to: +v })) : null,
      f.sched ? h('div', { class: 'color' }, h('label', {}, 'Days'), days) : null),
    !f.on || !fits('themeset') ? null : hasThemeset()
      ? h('div', { class: 'wifi-note' }, T('The Theme screen is in the watch\'s {0}. For a button in the quick settings pick its action Theme.', galPath('themeset')))
      : h('button', { class: 'btn', onclick: () => PALETTE_STAGE && toGallery(PALETTE_STAGE, 'themeset') }, 'Add the Theme screen')];
}
function fnProps(id) {
  if (id === 'theme') return themeProps();
  if (id === 'lang') {  // (the words on the board: English or Russian; a layer's own Language — in its properties)
    return [head(ICON.lang, 'Language', 'Function'),
      h('div', { class: 'group' }, segmented('Words', () => !!fnOf('lang').on, LANGS, (v) => setFn('lang', { on: v }, { structure: true })))];
  }
  if (id === 'buttons') {
    const f = fnRow(id);
    // as on the board (and on Try's bezel): PWR above, BOOT under it
    return [head(ICON.buttons, 'Buttons', 'Function', toggle(f.on, (on) => setRow(id, on), 'Buttons')),
      lacks('pwr') ? null : h('div', { class: 'group' }, h('h3', {}, 'PWR'), pressOf('pwr')),
      h('div', { class: 'group' }, h('h3', {}, BOARD.one_button ? 'BOOT — long press' : 'BOOT'), pressOf('boot'))];
  }
  const f = fnOf(id), set = (v) => { setFn(id, v, { structure: true }); };
  if (id === 'wx') {  // the weather over Bluetooth: the watch takes it from the station (no Wi-Fi), the station gives it
    const station = BOARD.wxble === 'station';
    const turn = (on) => {
      change((p) => {  // (one step: the radios it needs and the ones it frees)
        p.functions ??= {};
        p.functions.wx = { ...p.functions.wx, on };
        if (on) p.functions.bt = { ...p.functions.bt, on: false }, p.functions.wifi = { ...p.functions.wifi, on: station };
      }, { structure: true });
      // The app's pairing screen comes with it (the user, 2 Dec 2026: "when we add it, a Connections section must
      // appear in the gallery"): its card into the project's gallery, once (no gallery yet — one is made, as a tile's
      // click makes it); taken out by hand, the button below brings it back
      if (on && !station && PALETTE_STAGE && fits('phone') && !hasPhone()) toGallery(PALETTE_STAGE, 'phone', true);
    };
    if (!station) {  // a watch: the app on the iPhone
      const line = (k, v) => h('li', { class: 'app-row' }, h('span', {}, k), h('span', { class: 'tag' }, v));
      return [head(ICON.app, APP_LINK, 'Function', toggle(f.on, turn, APP_LINK)),
        h('div', { class: 'group' + (f.on ? '' : ' dim-off') },
          h('div', { class: 'wifi-note' }, 'The PopkaWatch app on your iPhone is the watch\'s link to the phone, over Bluetooth: the weather of your cities and the time come to the watch, its battery and steps go to the app. Wi-Fi stays off.'),
          segmented('Visits', () => (fnOf('wx').every ? 15 : 0), APP_VISITS, (v) => set({ every: v })),
          h('ul', { class: 'layers app-when' },
            line('Tap, button, raised', 'if 3 min old'),
            line('Always On', fnOf('wx').every ? 'every 15 min' : '—'),
            line('Dark, lying still', fnOf('wx').every ? 'every hour' : '—'),
            line('Phone away', 'waits longer each time')),
          ...(BOARD.beacon ? [segmented('Presence', () => fnOf('wx').beacon || 0, PRESENCE, (v) => set({ beacon: v })),
            h('div', { class: 'wifi-note' }, PRESENCE_NOTE[fnOf('wx').beacon || 0])] : []),
          h('div', { class: 'wifi-note' }, 'To pair: Load the watch, open the app, then on the watch open Phone and tap Pair. Keep the app in the background — a swiped-away app can\'t be reached.'),
          !f.on || !fits('phone') ? null : hasPhone()
            ? h('div', { class: 'wifi-note' }, T('The Phone screen (Pair, Unpair, the link\'s state) is in the watch\'s {0}.', galPath('phone')))
            : h('button', { class: 'btn', onclick: () => PALETTE_STAGE && toGallery(PALETTE_STAGE, 'phone') }, 'Add the Phone screen'))];
    }
    return [head(ICON.wx, 'Weather', 'Function', toggle(f.on, turn, 'Weather')),
      h('div', { class: 'group' + (f.on ? '' : ' dim-off') },
        h('div', { class: 'wifi-note' }, 'This board is the weather station: it keeps your watch\'s weather fresh over Wi-Fi (its cities come from the watch), shares it over Bluetooth and shows it — with the watch\'s battery.'))];
  }
  if (id === 'rx') {
    // The Watch screen comes with it (the user, 9 Dec 2026: "a button on the board itself, in the gallery — Find watch,
    // Connect"): its card into the project's gallery, once; taken out by hand, the button below brings it back
    const turn = (on) => {
      set({ on });
      if (on && PALETTE_STAGE && fits('wlink') && !hasWlink()) toGallery(PALETTE_STAGE, 'wlink', true);
    };
    return [head(ICON.rx, 'Receiver', 'Function', toggle(f.on, turn, 'Receiver')),
      h('div', { class: 'group' + (f.on ? '' : ' dim-off') },
        segmented('Room', () => fnOf('rx').room, RX_ROOMS, (v) => set({ room: v })),
        h('div', { class: 'wifi-note' }, 'This board listens for your PopkaWatch (its Presence set to Saver). While it hears the watch, the first person of the Presence layer is home, in this room; silent for 40 seconds — Away. On the board, Watch › Find watch picks your watch: then only it counts.'),
        !f.on || !fits('wlink') ? null : hasWlink()
          ? h('div', { class: 'wifi-note' }, 'The Watch screen (Find watch, Connect, Forget) is in the board\'s gallery.')
          : h('button', { class: 'btn', onclick: () => PALETTE_STAGE && toGallery(PALETTE_STAGE, 'wlink') }, 'Add the Watch screen'))];
  }
  // Always On turned on: its settings' screen comes to the watch's gallery (the user, 6 Dec 2026: "when I turn Always On
  // on, it adds itself to Gallery › Settings › Display › Always On"), once; taken out by hand, the button brings it back
  const turnOn = (on) => {
    set({ on });
    if (id === 'aod' && on && PALETTE_STAGE && fits('aodset') && !hasAodset()) toGallery(PALETTE_STAGE, 'aodset', true);
  };
  const parts = [head(ICON[id], f.name, 'Function', toggle(f.on, turnOn, f.name))];
  if (id === 'wifi' && f.on) parts.push(wifiBox());
  if (id === 'aod') {
    parts.push(h('div', { class: 'group' + (f.on ? '' : ' dim-off') },
      segmented('After', f.idle, AFTER, (v) => set({ idle: v })),
      ((el) => (el.querySelector('.seg').classList.add('grid3'), el))(  // (its buttons in rows: five don't fit one)
        segmented('Brightness', () => (aodOwn || !aodStep(fnOf(id).bright) ? 'own' : fnOf(id).bright), [...aodBright(), ['own', 'Custom']],
          (v) => { aodOwn = v === 'own'; if (aodOwn) emit('structure'); else set({ bright: v }); })),
      aodOwn || !aodStep(f.bright) ? slider('Custom', () => Math.round(fnOf(id).bright * 100 / 255),
        (v, key) => { aodOwn = true; setFn(id, { bright: Math.max(1, Math.round(v * 255 / 100)) }, { key }); }, { min: 2, max: 50, unit: '%', key: 'aod-bright' }) : null,
      BOARD.still ? segmented('Dark if still', () => fnOf(id).still ?? 5, AOD_STILL, (v) => set({ still: v })) : null,
      h('div', { class: 'switch-row' }, h('label', {}, BOARD.home ? 'Back to home screen' : 'Back to watch face'),
        toggle(f.home, (v) => set({ home: v }), BOARD.home ? 'Back to home screen' : 'Back to watch face')),
      lacks('burnin') ? null : h('div', { class: 'switch-row' }, h('label', {}, 'Burn-in shift'),  // (a few pixels elsewhere every minute: AMOLED)
        toggle(f.shift !== false, (v) => set({ shift: v }), 'Burn-in shift'))),
      // The Dock (the passport's "dock"): Always On with the cable's power — the face in one colour, its own brightness
      BOARD.dock ? h('div', { class: 'group' + (f.on ? '' : ' dim-off') },
        h('div', { class: 'switch-row' }, h('label', {}, 'Dock'), toggle(!!f.dock, (v) => set({ dock: v }), 'Dock')),
        f.dock ? color('Color', () => fnOf(id).dockcolor || '#FF453A', (v, key) => setFn(id, { dockcolor: v }, { key }), 'dock-color') : null,
        f.dock ? slider('Brightness', () => Math.round((fnOf(id).dockbright ?? 60) * 100 / 255),
          (v, key) => setFn(id, { dockbright: Math.max(1, Math.round(v * 255 / 100)) }, { key }), { min: 2, max: 100, unit: '%', key: 'dock-bright' }) : null) : null,
      // A palm over the screen: Always On, or dark with it off — so not dimmed with Always On (the passport's "palm")
      BOARD.palm ? h('div', { class: 'group' }, h('div', { class: 'switch-row' }, h('label', {}, 'Cover to sleep'),
        toggle(f.palm !== false, (v) => set({ palm: v }), 'Cover to sleep'))) : null,
      wakeGroup(),
      !f.on || !fits('aodset') ? null : hasAodset()
        ? h('div', { class: 'wifi-note' }, T('The Always On screen is in the watch\'s {0}.', galPath('aodset')))
        : h('button', { class: 'btn', onclick: () => PALETTE_STAGE && toGallery(PALETTE_STAGE, 'aodset') }, 'Add the Always On screen'));
  }
  return parts;
}

// A screen: its name (typed in its head), the home — what a swipe up opens
function screenProps(stage, s) {
  const face = s === home(), main = s === mainScreen();
  const name = h('input', { class: 'props-title', type: 'text', value: s.name, spellcheck: 'false', 'aria-label': 'Name' });
  name.addEventListener('input', () => { const v = name.value.trim(); if (v) change(() => { s.name = v; }, { key: s.id + 'name' }); });
  name.addEventListener('change', () => emit('structure'));
  name.addEventListener('keydown', (e) => { e.stopPropagation(); if (e.key === 'Enter') name.blur(); });
  return [
    head(face ? ICON.home : isDeck(s) ? ICON.facepick : main ? ICON.gallery : ICON.screen, name, face ? 'Home' : main ? 'Gallery' : s.wf ? 'Watch face' : 'Screen',
      face ? null : { title: 'Delete the screen', fn: () => removeScreen(s.id) }),
    face ? h('div', { class: 'group' }, mainChoice(stage), mainScreen() ? swipeWays(stage) : null) : null,
    // A gallery's look (the rectangular watch: gallery_wide.h; none — the way's own, the first)
    !face && BOARD.gallooks && isGallery(s) && s.layers.some((l) => l.type === 'card')
      ? (() => {
        const looks = galLooks(BOARD.gallooks), own = looks[0][0];
        return h('div', { class: 'group' }, choice('Look', looks.some(([k]) => k === s.look) ? s.look : own, looks, (v) => change(() => { s.look = v === own ? undefined : v; }, { structure: true })));
      })()
      : null,
    !face && !main && !isGallery(s) && !weatherPaged(s) && !s.layers.some((l) => KINDS[l.type]?.group === 'section')  // (Weather: an app, never the home)
      ? h('div', { class: 'group' }, h('button', { class: 'primary', onclick: () => (s.wf ? wearFace(stage, s) : makeHome(stage, s)) }, BOARD.home ? 'Make it the home screen' : 'Make it the watch face')) : null,
    BOARD.wxlooks && weatherPaged(s) ? wxLookGroup(s) : null,
    weatherPaged(s) ? citiesGroup(stage, s) : null,
    s.layers.some((l) => l.type === 'video') ? clipsGroup(h, ICON) : null,
    s.layers.some((l) => l.type === 'video') ? streamGroup(h, ICON) : null,
  ];
}

// The Weather screen's look (the watch held wide: wxscreen_rect.h RW_LOOKS; variant 3 of
// web/mockups/watch206-weather-look.html): a row each — its picture (this screen's own layers, drawn in that look by the
// board's code), its name and a line; a click picks it (the pill — no "wlook", the way's own)
function wxLookGroup(s) {
  const cur = wxLook(s), sig = JSON.stringify(s.layers);
  let hash = 0;
  for (let i = 0; i < sig.length; i++) hash = (hash * 31 + sig.charCodeAt(i)) | 0;  // (the layers changed — a new picture)
  const rows = WX_LOOKS.map(([k, name, sub], i) => {
    const make = () => { const ls = s.layers.map((l) => ({ ...l })); ls.wlook = k; return ls; };
    const row = h('button', { class: 'look-row' + (i === cur ? ' on' : ''), 'aria-pressed': String(i === cur) },
      thumb(`wxlook:${k}:${hash}`, ICON.screen, make, true), h('span', { class: 'look-txt' }, h('b', {}, name), h('span', {}, sub)));
    row.addEventListener('click', () => i !== cur && change(() => { if (i) s.wlook = k; else delete s.wlook; }, { structure: true }));
    return row;
  });
  return h('div', { class: 'group' }, h('h3', {}, 'Look'), h('div', { class: 'look-list' }, ...rows));
}

// ---------- The weather's cities: the Weather screen's pages, one each (the first is the face's pill too). A click on
// a row — its page; the pen — another city in its place, the bin — the page goes (the screen stays: one city at
// least); + — one more page (WX_MAX at most). The search: a city's name or a US ZIP (studio.py /api/geo: Open-Meteo,
// Zippopotam) ----------
const cityEdit = { at: null, q: '', results: [], err: '' };  // at: the row whose city is being picked, -1 — a new one
let cityTimer = 0, citySeq = 0;

function citiesGroup(stage, s, first = false) {
  const cities = citiesOf(), cur = s && s.id === state.screen ? Math.min(state.page, cities.length - 1) : -1;
  // a city is the weather from the internet: Wi-Fi off — the pen and + look off, a click asks for Wi-Fi (wifi.js), then
  // goes on to the search
  const wifi = fnOf('wifi').on, needs = wifi ? '' : ' needs-wifi';
  const open = (k) => needWifi(() => {
    cityEdit.at = cityEdit.at === k ? null : k, cityEdit.q = '', cityEdit.results = [], cityEdit.err = '';
    renderProps(stage, true);
  });
  const cityRows = [];
  const rows = (first ? cities.slice(0, 1) : cities).flatMap((c, k) => {
    const pen = h('button', { class: 'icon-btn' + needs, title: wifi ? 'Another city' : 'Another city — needs Wi-Fi', 'aria-label': 'Another city', html: ICON.pen });
    pen.addEventListener('click', (e) => { e.stopPropagation(); open(k); });
    const bin = cities.length > 1 && !first ? h('button', { class: 'icon-btn', title: 'Remove this city', 'aria-label': 'Remove this city', html: ICON.trash }) : null;
    bin?.addEventListener('click', (e) => {
      e.stopPropagation();
      cityEdit.at = null;
      setWeather((w) => w.cities.splice(k, 1));
    });
    const row = h('li', { class: 'layer city' + (k === cur ? ' sel' : '') + (cityEdit.at === k ? ' editing' : '') },
      h('span', { class: 'layer-icon', html: ICON.city }), h('span', { class: 'layer-name' }, c.name),
      h('span', { class: 'tag', title: c.where }, c.where), h('span', { class: 'acts' }, pen, bin));
    row.addEventListener('click', () => (s ? stage.showPage(s, k) : open(k)));  // (the pill's City: the row is its button)
    cityRows.push(row);
    return cityEdit.at === k ? [row, citySearch(stage, k)] : [row];
  });
  if (!first && cityEdit.at === null) sortable(cityRows, (from, to) => { moveCity(from, to); stage.keepPage(); });
  const add = !first && cities.length < WX_MAX
    ? h('button', { class: 'icon-btn' + needs, title: wifi ? 'Add a city' : 'Add a city — needs Wi-Fi', 'aria-label': 'Add a city', html: ICON.plus, onclick: () => open(-1) }) : null;
  return h('div', { class: 'group' }, h('h3', {}, first ? 'City' : 'Cities', add),
    h('ul', { class: 'layers cities' }, ...rows, cityEdit.at === -1 && !first ? citySearch(stage, -1) : null),
    first ? null : segmented('Units', unitsOf, [['C', '°C'], ['F', '°F']], (v) => setWeather((w) => { w.units = v; })));
}

// The search under a row (or under the list — a new city): results as you type
function citySearch(stage, k) {
  const input = h('input', { type: 'text', value: cityEdit.q, placeholder: 'City or US ZIP', spellcheck: 'false', autocomplete: 'off', 'aria-label': 'City or US ZIP' });
  const list = h('ul', { class: 'layers results' });
  const pick = (r) => {
    const n = citiesOf().length;
    cityEdit.at = null;
    setWeather((w) => {
      const c = { name: r.name, where: r.where, lat: r.lat, lon: r.lon };
      if (k < 0) w.cities.push(c);
      else w.cities[k] = c;
    });
    const s = activeScreen();
    if (k < 0 && paged(s)) stage.showPage(s, n);  // (the new city's page)
  };
  const draw = () => list.replaceChildren(...(cityEdit.err ? [h('li', { class: 'empty' }, cityEdit.err)]
    : cityEdit.results.map((r) => {
      const li = h('li', { class: 'layer' }, h('span', { class: 'layer-icon', html: ICON.city }),
        h('span', { class: 'layer-name' }, r.name), h('span', { class: 'tag', title: r.where }, r.where), h('span'));
      li.addEventListener('click', (e) => { e.stopPropagation(); pick(r); });
      return li;
    })));
  const find = async () => {
    const q = cityEdit.q.trim(), seq = ++citySeq;
    if (q.length < 2) return (cityEdit.results = [], cityEdit.err = ''), draw();
    try {
      const r = await fetch(`/api/geo?q=${encodeURIComponent(q)}`), d = await r.json();
      if (seq !== citySeq) return;  // (a newer search is on its way)
      cityEdit.results = d.results || [], cityEdit.err = !r.ok ? d.error || 'No answer' : cityEdit.results.length ? '' : 'Nothing found';
    } catch (e) {
      cityEdit.results = [], cityEdit.err = 'No answer';
    }
    draw();
  };
  input.addEventListener('input', () => { cityEdit.q = input.value; clearTimeout(cityTimer); cityTimer = setTimeout(find, 300); });
  input.addEventListener('keydown', (e) => {
    e.stopPropagation();
    if (e.key === 'Enter' && cityEdit.results[0]) pick(cityEdit.results[0]);
    if (e.key === 'Escape') cityEdit.at = null, renderProps(stage, true);
  });
  draw();
  setTimeout(() => input.focus());
  return h('li', { class: 'city-search' }, h('label', { class: 'field' }, input), list);
}

export { layers };

// ---------- The watch's own quick settings panel (shade.js, shade_watch.h; web/mockups/watch206-shade.html) ----------
// The right card: the panel itself (add an item, its accent, export, import, back to today's), an item of it (a button:
// what a tap and a hold do, its shape, place, icon, name, colours; a slider: what, its look, place, colours) or its
// status line (where, its pieces, the battery's look, size, colours) — the item is picked on the watch's screen
const QS_FA = (name) => `font-family: ${BRANDS.has(name) ? '"FA Brands"' : '"FA Solid"'}`;
const qsMix = (a, b, t) => {
  const A = parseInt(a.slice(1), 16), B = parseInt(b.slice(1), 16);
  let o = 0;
  for (let s = 0; s < 24; s += 8) o |= Math.round(((A >> s) & 255) + (((B >> s) & 255) - ((A >> s) & 255)) * t) << s;
  return '#' + o.toString(16).padStart(6, '0').toUpperCase();
};
const qsOnAccent = (c) => {  // shade_watch.h sh_on_accent
  const n = parseInt(c.slice(1), 16), r = (n >> 16) & 255, g = (n >> 8) & 255, b = n & 255, m = Math.floor((Math.min(r, g, b) * 7) / 10);
  return '#' + ((Math.floor(((r - m) * 45) / 100) << 16) | (Math.floor(((g - m) * 45) / 100) << 8) | Math.floor(((b - m) * 45) / 100)).toString(16).padStart(6, '0').toUpperCase();
};
// The colours "the accent's" stands for (the firmware's own, shade_watch.h QsPal)
const qsAuto = (acc) => ({ box: qsMix('#0D0D0D', acc, 0.21), ink: qsMix('#FFFFFF', acc, 0.08), on: acc.toUpperCase(), onink: qsOnAccent(acc) });
// Picture cards in a row (as Swipe up's Up and Left): [value, label, svg]
function qsCards(options, get, set, n = options.length) {
  const wrap = h('div', { class: 'swipe-ways', role: 'radiogroup', style: `grid-template-columns: repeat(${n}, minmax(0, 1fr)); gap: 6px` });
  const draw = () => wrap.replaceChildren(...options.map(([v, label, pic]) => {
    const b = h('button', { class: 'sway' + (v === get() ? ' on' : ''), role: 'radio', 'aria-checked': String(v === get()), style: 'grid-template-rows: 40px auto; padding: 6px 2px 5px', html: pic });
    b.append(h('b', { style: 'font-size: 11.5px' }, label));
    b.addEventListener('click', () => set(v));
    return b;
  }));
  draw();
  refreshers.push(draw);
  return wrap;
}
const qsShapePic = (k) => k === 'c' ? '<svg width="40" height="36" viewBox="0 0 40 36"><circle cx="20" cy="18" r="15" fill="#A8C7FA"/></svg>'
  : `<svg width="40" height="36" viewBox="0 0 40 36"><rect x="3" y="4" width="34" height="28" rx="${{ r: 8, p: 14, s: 3 }[k]}" fill="#A8C7FA"/></svg>`;
const qsLookPic = (k) => k === 'arc' ? '<svg width="40" height="36" viewBox="0 0 40 36"><path d="M7 26 A15 15 0 0 1 33 26" fill="none" stroke="#3a3b41" stroke-width="6" stroke-linecap="round"/><path d="M7 26 A15 15 0 0 1 22 12.2" fill="none" stroke="#A8C7FA" stroke-width="6" stroke-linecap="round"/></svg>'
  : k === 'col' ? '<svg width="40" height="36" viewBox="0 0 40 36"><rect x="13" y="2" width="14" height="32" rx="7" fill="#3a3b41"/><rect x="13" y="14" width="14" height="20" rx="7" fill="#A8C7FA"/></svg>'
  : k === 'fill' ? '<svg width="40" height="36" viewBox="0 0 40 36"><rect x="2" y="11" width="36" height="14" rx="7" fill="#3a3b41"/><rect x="2" y="11" width="24" height="14" rx="7" fill="#A8C7FA"/></svg>'
    : '<svg width="40" height="36" viewBox="0 0 40 36"><rect x="2" y="11" width="36" height="14" rx="7" fill="#3a3b41"/>' + [0, 1, 2, 3].map((i) => `<rect x="${9 + i * 6}" y="16" width="4.5" height="4" rx="2" fill="${i < 3 ? '#A8C7FA' : '#5b5c63'}"/>`).join('') + '</svg>';
const qsWherePic = (k) => ROUND ? '<svg width="40" height="36" viewBox="0 0 40 36"><circle cx="20" cy="18" r="15.5" fill="#000" stroke="#44454b" stroke-width="1.5"/>'
  + (k === 'b' ? '<rect x="14" y="26" width="12" height="4" rx="2" fill="#A8C7FA"/>' : k === 't' ? '<path d="M11 10 A12 12 0 0 1 29 10" fill="none" stroke="#A8C7FA" stroke-width="2.2" stroke-linecap="round" stroke-dasharray="4 3"/>' : '') + '</svg>'
  : '<svg width="40" height="36" viewBox="0 0 40 36"><rect x="9" y="2" width="22" height="32" rx="5" fill="#000" stroke="#44454b" stroke-width="1.5"/>'
  + (k === 'b' ? '<rect x="14" y="27" width="12" height="4" rx="2" fill="#A8C7FA"/>' : k === 't' ? '<rect x="12" y="5" width="6" height="2.5" rx="1.2" fill="#A8C7FA"/><rect x="22" y="5" width="6" height="2.5" rx="1.2" fill="#A8C7FA"/>' : '') + '</svg>';
const qsBatPic = (k) => k === 'i' ? `<svg width="40" height="36" viewBox="0 0 40 36"><text x="20" y="24" text-anchor="middle" style="font: 17px 'FA Solid'" fill="#ECECEE">\u{f240}</text></svg>`
  : k === 'd' ? '<svg width="40" height="36" viewBox="0 0 40 36"><rect x="5" y="10" width="27" height="15" rx="4" fill="none" stroke="#9c9da4" stroke-width="1.6"/><rect x="7.5" y="12.5" width="19" height="10" rx="2.5" fill="#6DD58C"/><rect x="33" y="15" width="3" height="5" rx="1.2" fill="#9c9da4"/></svg>'
    : '<svg width="40" height="36" viewBox="0 0 40 36"><circle cx="20" cy="18" r="10" fill="none" stroke="#3a3b41" stroke-width="3.4"/><circle cx="20" cy="18" r="10" fill="none" stroke="#6DD58C" stroke-width="3.4" stroke-linecap="round" stroke-dasharray="52 63" transform="rotate(-90 20 18)"/></svg>';
// A name: any letters but "|" (the board's lines), as many as fit its 23 bytes
function qsText(label, get, set) {
  const input = h('input', { type: 'text', spellcheck: 'false', maxlength: '23' });
  input.value = get();
  input.addEventListener('input', () => set(input.value.replace(/[|\n\r]/g, '')));
  input.addEventListener('keydown', (e) => e.stopPropagation());
  refreshers.push(() => { if (document.activeElement !== input) input.value = get(); });
  return h('div', { class: 'color' }, h('label', {}, label), h('label', { class: 'field' }, input));
}
const qsGroup = (title, ...kids) => h('div', { class: 'group' }, h('h3', {}, title), ...kids);
// What a tap or a hold may do: the actions, and opening a screen of the project (not the home, not the gallery)
// (the map's own actions — with the GPS map in the project)
const QS_MAP = new Set(['nfs', 'mapc', 'roam', 'maphome', 'mapdemo', 'mapgps']);
const qsHasMap = () => screens().some((s) => s.layers.some((l) => l.type === 'gpsmap'));
const qsActions = () => [...QS_ACTIONS.filter(([v]) => !QS_MAP.has(v) || qsHasMap()), ...screens().slice(1).filter((s) => s.id !== state.project.main).map((s) => ['s:' + s.id, T('Open: {0}', s.name)])];
// The vacuum's bar in the shade: the Vacuum app's slider, its size fixed (shade_watch.h QV_BAR)
const VAC_BAR = () => (TW > TH ? [458, 84] : [382, 80]);  // (as wide as the panel's sliders)
const VAC_BOX = (look) => (look === 'b' ? VAC_BAR() : look === 't' ? [TW - (TW > TH ? 44 : 28), 96] : TW > TH ? [146, 100] : [122, 108]);
const qsItemName = (it) => it.k === 'v' ? 'Vacuum' : it.k === 'm' ? 'Music' : it.k === 's' ? (it.what === 'v' ? 'Volume' : 'Brightness')
  : it.text || (QS_ACTIONS.find(([v]) => v && v === it.tap)?.[1].replace(': sync now', '')) || (it.tap?.startsWith('s:') ? screenById(it.tap.slice(2))?.name : '') || 'Button';

function shadeProps(stage, l) {
  const sel = state.sel, scr = screenOf(l.id);
  // every edit: the layer takes today's panel as its own first (shade.js ownItems); key — one undo step while typing
  const edit = (fn, key) => change(() => { ownItems(l); fn(); }, key ? { key: l.id + key } : { structure: true });
  const items = shadeItems(l);
  if (sel?.item != null && items[sel.item]) return shadeItemProps(l, sel.item, edit);
  if (sel?.part === 'status' && ROUND) return shadeStatusProps(l, edit);  // (the 2.06's is the firmware's own: nothing to set)
  const vacBox = (look) => VAC_BOX(look);  // (the vacuum: a cell, the slider, the taffy)
  const addItem = (k, look) => {
    const [w, hgt] = k === 'v' ? vacBox(look) : ROUND ? (k === 's' ? [320, 78] : k === 'm' ? [300, 160] : [122, 102])  // (the round board: inside the glass)
      : k === 's' ? [TW - (TW > TH ? 44 : 28), TW > TH ? 84 : 90] : k === 'm' ? [TW - (TW > TH ? 44 : 28), TW > TH ? 150 : 168]
        : TW > TH ? [146, 100] : [122, 108];
    let at = 0;
    const pg = editPage(l);
    edit(() => {
      const [x, y] = freeSpot(l.items.filter((o) => onPage(o, pg)), w, hgt);
      at = l.items.length;
      l.items.push({ ...(k === 'v' ? { k: 'v', x, y, w, h: hgt, look } : k === 'm' ? { k: 'm', x, y, w, h: hgt } : k === 's' ? { k: 's', x, y, w, h: hgt, look: 'fill', what: 'v' }
        : { k: 'b', x, y, w, h: hgt, shape: 'p', icon: 'star', isize: 30, tsize: 19, label: 'n', text: '', sub: '', tap: '', hold: '', morph: true }),
      ...(pg !== 'main' ? { pg } : {}) });
    });
    select({ type: 'layer', id: l.id, item: at });
  };
  const btn = (label, icon, fn, title = label) => {
    const b = h('button', { class: 'tool', title, style: 'min-height: 0; flex-direction: row; gap: 6px; padding: 7px 8px; font-size: 12px' });
    b.innerHTML = icon || '';
    b.append(label);
    b.addEventListener('click', fn);
    return b;
  };
  const row = (...kids) => h('div', { style: 'display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 6px' }, ...kids);
  return [
    head(ICON.shade, 'Quick settings', T`Quick settings · ${scr.name}`, { title: 'Delete', fn: () => remove(l.id) }),
    qsPagesGroup(stage, l, edit),
    fromYoutube() ? null : qsGroup('Add', row(btn('Button', ICON.plus, () => addItem('b')),  // (the 2.06 since 3 Dec 2026: buttons only)
      ...(ROUND ? [btn('Slider', ICON.plus, () => addItem('s')), btn('Music', ICON.plus, () => addItem('m'))] : []))),
    // the robot vacuum (3 Dec 2026, web/mockups/watch206-shade-vacuum5.html): the board has Vacuum — the project needn't
    ...(!ROUND && !fromYoutube() && allowed('layers', 'vacuum') ? [qsGroup('Vacuum', row(btn('Cell', ICON.plus, () => addItem('v', 'c')), btn('Slider', ICON.plus, () => addItem('v', 'b')), btn('Taffy', ICON.plus, () => addItem('v', 't'))))] : []),
    qsGroup('Panel', color('Accent', () => l.color, (v, key) => change(() => { l.color = v; }, { key: l.id + 'color' }), 'color'),
      ...(shadeItems(l).some((it) => it.tap === 'lock' || it.hold === 'lock') ? [qsUnlock(l)] : [])),
    qsGroup('Preset', row(btn('Export', '', () => qsExport(l), 'Save this panel as a file'), btn('Import', '', () => qsImport(l), 'Open a panel saved as a file'),
      btn('Reset', '', () => edit(() => applyPreset(l, builtinPresets()[0])), 'Back to the default panel'))),
  ];
}

// The pages (2nd round's 1A): their tabs from the left (the main one comes out first), "+" — a new one to the right; the
// picked one is the one on the watch's screen and the one new items go on; its name, its side, away (with its items)
function qsPagesGroup(stage, l, edit) {
  const pages = qsPagesOf(l), now = editPage(l);
  const show = (id) => { setEditPage(id); renderProps(stage, true); stage.sync?.(); };
  const tab = (p) => {
    const b = h('button', { class: 'tool' + (p.id === now ? ' on' : ''), style: 'min-height: 0; padding: 6px 10px; font-size: 12px; flex: none'
      + (p.id === now ? '; border-color: var(--accent); background: var(--accent-soft); color: var(--text)' : '') }, p.name || 'Page');
    b.addEventListener('click', () => show(p.id));
    return b;
  };
  const add = h('button', { class: 'tool', title: 'A new page', style: 'min-height: 0; padding: 6px 9px; flex: none; color: var(--accent)', html: ICON.plus });
  add.addEventListener('click', () => {
    const id = 'p' + Date.now().toString(36);
    edit(() => { l.pages = [...qsPagesOf(l), { id, name: 'Page ' + qsPagesOf(l).length }]; });
    show(id);
  });
  const cur = pages.find((p) => p.id === now);
  const rows = [h('div', { style: 'display: flex; gap: 6px; flex-wrap: wrap; margin-bottom: 10px' }, ...pages.map(tab), pages.length < 6 ? add : null)];
  if (pages.length > 1) {
    rows.push(qsText('Name', () => qsPagesOf(l).find((p) => p.id === editPage(l))?.name || '', (v) => edit(() => {
      l.pages = qsPagesOf(l).map((p) => (p.id === editPage(l) ? { ...p, name: v.slice(0, 15) } : p));
    }, 'qspgname')));
    if (now !== 'main') {
      rows.push(segmented('Side', () => (qsPagesOf(l).findIndex((p) => p.id === editPage(l)) < qsPagesOf(l).findIndex((p) => p.id === 'main') ? 'l' : 'r'),
        [['l', 'Left'], ['r', 'Right']], (v) => edit(() => {  // (to the other side of the main one, next to it)
          const rest = qsPagesOf(l).filter((p) => p.id !== now), m = rest.findIndex((p) => p.id === 'main');
          rest.splice(v === 'l' ? m : m + 1, 0, cur);
          l.pages = rest;
        })));
      const del = h('button', { class: 'tool', style: 'min-height: 0; flex-direction: row; gap: 6px; padding: 6px 8px; font-size: 12px; margin-top: 2px', html: ICON.trash });
      del.append('Delete the page');
      del.addEventListener('click', () => {
        edit(() => { l.items = l.items.filter((it) => !onPage(it, now)); l.pages = qsPagesOf(l).filter((p) => p.id !== now); if (l.pages.length < 2) delete l.pages; });
        show('main');
      });
      rows.push(del);
    }
    if (!ROUND) {  // (the 2.06: where the dots and the name are, their sizes — dragged on the screen too)
      const get = (part, k) => () => marksOf(l)[part][k];
      const set = (part, k) => (v) => edit(() => { l.marks = { ...(l.marks || {}), [part]: { ...(l.marks?.[part] || {}), [k]: Math.round(v) } }; }, 'qsmk' + part + k);
      const mark = (part, title, unit) => [
        h('div', { style: 'color: var(--dim); font-size: 12px; margin: 12px 0 6px' }, title),
        h('div', { class: 'row' }, num('X', get(part, 'x'), set(part, 'x'), { min: 0, max: TW, key: 'qm' + part + 'x' }),
          num('Y', get(part, 'y'), set(part, 'y'), { min: 0, max: TH, key: 'qm' + part + 'y' })),
        slider('Size', get(part, 's'), set(part, 's'), { min: MARK_SIZE[part][0], max: MARK_SIZE[part][1], unit, key: 'qm' + part + 's' })];
      rows.push(...mark('name', 'Title', 'px'), ...mark('dots', 'Dots', '%'));
    }
  }
  return qsGroup('Pages', ...rows);
}

// Locked (a button's Lock): a finger held on the glass this long unlocks — the panel's own (shade_watch.h qs lk N)
const qsUnlock = (l) => slider('Unlock', () => l.unlock ?? 6, (v) => change(() => { l.unlock = Math.round(v); }, { key: l.id + 'unlock' }), { min: 2, max: 10, unit: 's', key: 'qunlock' });

function shadeItemProps(l, i, edit) {
  const it = () => shadeItems(l)[i];
  const set = (k, typing) => (v) => edit(() => { l.items[i][k] = v; }, typing ? `qs${i}${k}` : null);
  const delItem = () => { select({ type: 'layer', id: l.id }); edit(() => { l.items.splice(i, 1); }); };  // (its panel goes first: it reads the item)
  const place = qsGroup('Place', h('div', { class: 'row' },
    num('X', () => it().x, (v) => set('x', true)(Math.round(v)), { key: 'qx' }), num('Y', () => it().y, (v) => set('y', true)(Math.round(v)), { key: 'qy' })),
  h('div', { class: 'row', style: 'margin-top: 6px' },
    num('W', () => it().w, (v) => set('w', true)(Math.round(v)), { min: 24, max: TW, key: 'qw' }), num('H', () => it().h, (v) => set('h', true)(Math.round(v)), { min: 24, max: TH, key: 'qh' })));
  if (qsPagesOf(l).length > 1)  // (another page: it goes there, the editor with it)
    place.append(choice('Page', it().pg || 'main', qsPagesOf(l).map((p) => [p.id, p.name || 'Page']), (v) => {
      set('pg')(v === 'main' ? undefined : v);
      setEditPage(v), renderPropsAgain(), propsStage?.sync?.();
    }));
  const auto = () => qsAuto(l.color || '#A8C7FA');
  const col = (label, key, dflt) => color(label, () => it()[key] || dflt(), (v) => set(key, true)(v), 'q' + key);
  const icon = (name) => h('span', { style: `${QS_FA(name)}; font-size: 15px; line-height: 1` }, glyph(name));
  if (it().k === 'v') {  // the robot vacuum: the cell or the bar (the other look takes its size)
    return [
      head(icon('robot').outerHTML, 'Vacuum', 'Vacuum · Quick settings', { title: 'Delete', fn: delItem }),
      qsGroup('Vacuum', segmented('Look', () => it().look || 'c', [['c', 'Cell'], ['b', 'Slider'], ['t', 'Taffy']], (v) => edit(() => {
        const o = l.items[i];
        if ((o.look || 'c') === v) return;
        const [w, hgt] = VAC_BOX(v);
        Object.assign(o, { look: v, w, h: hgt, x: Math.min(o.x, TW - w) });
      }))),
      (it().look || 'c') === 'b' ? (place.children[2].remove(), place) : place,  // (the bar: the app's slider — its size fixed)
      // its ground (6 Dec 2026): the bar's — the Vacuum app's track (vacuum.h VC_TRACK), the cell's and the taffy's — the panel's box
      qsGroup('Colors', col('Base', 'color', () => ((it().look || 'c') === 'b' ? '#191B1E' : auto().box))),
    ];
  }
  if (it().k === 'm') {  // the player (2nd round's 2A): what plays — the radio while it plays, else the watch's music
    return [
      head(icon('music').outerHTML, 'Music', 'Player · Quick settings', { title: 'Delete', fn: delItem }),
      place,
      qsGroup('Colors', col('Card', 'color', () => auto().box), col('Play', 'on', () => auto().on), col('Text', 'ink', () => auto().ink)),
    ];
  }
  if (it().k === 's') {
    return [
      head(icon(it().what === 'v' ? 'volume-high' : 'sun').outerHTML, qsItemName(it()), 'Slider · Quick settings', { title: 'Delete', fn: delItem }),
      qsGroup('Slider', segmented('What', () => it().what || 'b', [['b', 'Brightness'], ['v', 'Volume']], (v) => set('what')(v)),
        qsCards(SLIDER_LOOKS.map(([k, n]) => [k, n, qsLookPic(k)]), () => it().look || 'seg', (v) => edit(() => {
          // (to an arc and back the box changes with it: an arc's is its frame along the glass — at the top or the bottom,
          // where it was; back — a lying bar inside the glass where the arc was)
          const o = l.items[i], was = o.look || 'seg', bottom = o.y + o.h / 2 > CY;
          o.look = v;
          if (v === 'arc' && was !== 'arc') Object.assign(o, arcBox(bottom));
          else if (v !== 'arc' && was === 'arc') Object.assign(o, intoGlass({ ...o, x: 73, y: bottom ? 300 : 80, w: 320, h: 78 }));
        }))),
      place,
      qsGroup('Colors', col('Bar', 'color', () => auto().box), col('Fill', 'on', () => auto().on), col('Icon', 'ink', () => auto().ink)),
    ];
  }
  const lineOf = () => (!it().sub ? '' : it().sub === '~' ? '~' : 'own');
  // Own icons (2nd round's 4A): "Mine" under the built-in ones — "+" brings a picture (PNG, SVG), one colour, 48 px
  const mine = h('div', { class: 'icons', style: 'margin-bottom: 10px' });
  const drawMine = () => mine.replaceChildren(...(l.own || []).map((o) => {
    const b = h('button', { class: 'icon-pick' + (it().icon === 'own:' + o.id ? ' on' : ''), title: 'Own icon', style: 'display: grid; place-items: center' });
    b.append(ownPicture(o, 15));
    b.addEventListener('click', () => set('icon')('own:' + o.id));
    return b;
  }), (() => {
    const b = h('button', { class: 'icon-pick', title: 'Bring a picture (PNG, SVG): one colour, as the others', style: 'color: var(--accent); font: 15px/1 system-ui' }, '+');
    b.addEventListener('click', () => {
      const input = h('input', { type: 'file', accept: 'image/png,image/svg+xml,image/jpeg,image/webp', style: 'display: none' });
      input.addEventListener('change', async () => {
        try {
          const o = await iconFromFile(input.files[0]);
          edit(() => { l.own = [...(l.own || []), o].slice(-12); l.items[i].icon = 'own:' + o.id; });
          renderPropsAgain();
        } catch (e) { saved.note = 'Not a picture'; }
        input.remove();
      });
      document.body.append(input), input.click();
    });
    return b;
  })());
  drawMine();
  refreshers.push(drawMine);
  const iconGrid = h('div', { class: 'icons', style: 'margin-bottom: 10px' }, ...QS_ICONS.map(([name]) => {
    const b = h('button', { class: 'icon-pick', title: name, 'aria-label': name, style: QS_FA(name) }, glyph(name));
    b.addEventListener('click', () => set('icon')(name));
    refreshers.push(() => b.classList.toggle('on', it().icon === name));
    b.classList.toggle('on', it().icon === name);
    return b;
  }));
  return [
    head(icon(it().icon).outerHTML, qsItemName(it()), 'Button · Quick settings', { title: 'Delete', fn: delItem }),
    qsGroup('Action', choice('Tap', it().tap || '', qsActions(), (v) => { set('tap')(v); renderPropsAgain(); }), choice('Hold', it().hold || '', qsActions(), (v) => { set('hold')(v); renderPropsAgain(); }),
      ...(it().tap === 'lock' || it().hold === 'lock' ? [qsUnlock(l)] : [])),
    qsGroup('Shape', qsCards(SHAPES.map(([k, n]) => [k, n, qsShapePic(k)]), () => it().shape || 'p', (v) => set('shape')(v))),
    place,
    qsGroup('Icon', iconGrid, h('div', { style: 'color: var(--dim); font-size: 12px; margin: 2px 0 6px' }, 'Mine'), mine, slider('Size', () => it().isize || 30, (v) => set('isize', true)(Math.round(v)), { min: 14, max: 64, unit: 'px', key: 'qis' })),
    qsGroup('Text', qsText('Name', () => it().text || '', (v) => set('text', true)(v)),
      segmented('Place', () => it().label || 'n', [['n', 'None'], ['i', 'Inside'], ['u', 'Under']], (v) => set('label')(v)),
      choice('Line', lineOf(), [['', 'None'], ['~', 'On / Off'], ['own', 'Own text']], (v) => { set('sub')(v === 'own' ? 'Text' : v); renderPropsAgain(); }),
      lineOf() === 'own' ? qsText('Text', () => it().sub || '', (v) => set('sub', true)(v || ' ')) : null,
      slider('Size', () => it().tsize || 19, (v) => set('tsize', true)(Math.round(v)), { min: 12, max: 32, unit: 'px', key: 'qts' })),
    qsGroup('Colors', col('Off', 'color', () => auto().box), col('On', 'on', () => auto().on), col('Icon', 'ink', () => auto().ink), col('Icon on', 'onink', () => auto().onink)),
  ];
}

function shadeStatusProps(l, edit) {
  const st = () => shadeStatus(l);
  const set = (k, typing) => (v) => edit(() => { l.status[k] = v; }, typing ? 'qst' + k : null);
  const list = (side, title) => {
    const ks = () => st()[side] || [];
    const rows = h('ul', { class: 'layers' });
    const draw = () => rows.replaceChildren(...ks().map((k, n) => {
      const name = QS_PIECES.find(([v]) => v === k)?.[1] || k;
      const up = h('button', { class: 'icon-btn', title: 'Earlier', html: '<svg viewBox="0 0 16 16"><path d="M8 12V4M4.5 7.5 8 4l3.5 3.5"/></svg>' });
      const del = h('button', { class: 'icon-btn', title: 'Remove', html: ICON.trash });
      up.addEventListener('click', () => n && edit(() => { const a = l.status[side]; [a[n - 1], a[n]] = [a[n], a[n - 1]]; }));
      del.addEventListener('click', () => edit(() => { l.status[side] = ks().filter((_, j) => j !== n); }));
      return h('li', { class: 'layer', style: 'padding-left: 6px; grid-template-columns: 20px minmax(0, 1fr) auto auto' },
        h('span', { class: 'layer-icon', style: `${QS_FA(PIECE_ICON[k])}; font-size: 12px; display: grid; place-items: center` }, k === 'pct' ? '%' : glyph(PIECE_ICON[k])),
        h('span', { class: 'layer-name' }, name), n ? up : h('span'), del);
    }));
    draw();
    refreshers.push(draw);
    const add = choice('Add', '', [['', '…'], ...QS_PIECES.filter(([k]) => !ks().includes(k))], (v) => v && edit(() => { l.status[side] = [...ks(), v]; }));
    return h('div', {}, title ? h('div', { style: 'color: var(--dim); font-size: 12px; margin: 2px 0 6px' }, title) : null, rows, fromYoutube() ? null : h('div', { style: 'margin-top: 8px' }, add));
  };
  const auto = qsAuto(l.color || '#A8C7FA');
  return [
    head(h('span', { style: `${QS_FA('battery-full')}; font-size: 14px` }, glyph('battery-full')).outerHTML, 'Status line', T`Quick settings · ${screenOf(l.id).name}`),
    qsGroup('Place', qsCards([['t', 'Top', qsWherePic('t')], ['b', 'Bottom', qsWherePic('b')], ['n', 'None', qsWherePic('n')]], () => st().where || 'b',
      (v) => { set('where')(v); renderPropsAgain(); })),
    st().where === 'n' ? null : qsGroup('Pieces', ...(st().where === 't' ? [list('left', 'Left'), h('div', { style: 'height: 10px' }), list('right', 'Right')] : [list('left')])),
    st().where === 'n' ? null : qsGroup('Battery', qsCards([['i', 'Icon', qsBatPic('i')], ['d', 'Drawn', qsBatPic('d')], ['r', 'Ring', qsBatPic('r')]], () => st().bat || 'i', (v) => set('bat')(v))),
    st().where === 'n' ? null : qsGroup('Look', slider('Size', () => st().size || 18, (v) => set('size', true)(Math.round(v)), { min: 12, max: 28, unit: 'px', key: 'qss' }),
      color('Text', () => st().ink || auto.ink, (v) => set('ink', true)(v), 'qsi'),
      st().where === 'b' ? color('Chip', () => st().chip || auto.box, (v) => set('chip', true)(v), 'qsc') : null),
  ];
}
// (a choice that changes which fields there are: the card again)
let propsStage = null;
const renderPropsAgain = () => setTimeout(() => renderProps(propsStage, true));

// Export: the panel as a .json file; Import: one back (onto this panel, and among the saved ones)
function qsExport(l) {
  const p = { format: 'popkastudio-shade/1', board: BOARD.id, ...presetOf(l, 'Shade') };
  const a = h('a', { href: URL.createObjectURL(new Blob([JSON.stringify(p, null, 1)], { type: 'application/json' })), download: `shade-${BOARD.id}.json` });
  document.body.append(a), a.click(), a.remove();
}
function qsImport(l) {
  const input = h('input', { type: 'file', accept: '.json,application/json', style: 'display: none' });
  input.addEventListener('change', async () => {
    try {
      const p = JSON.parse(await input.files[0].text());
      if (!Array.isArray(p.items)) throw new Error('not a panel');
      change(() => applyPreset(l, p), { structure: true });
      if (await qsSaveMine({ add: { ...p, id: 'sh' + Date.now().toString(36), name: p.name || 'Imported' } })) saved.note = T`${p.name || 'The panel'}: imported`;
    } catch (e) {
      saved.note = 'Not a panel saved by PopkaStudio';
    }
    input.remove();
  });
  document.body.append(input), input.click();
}

// ---------- App → Shade on the watch: the presets (built-in, the repository's, saved) and Add ----------
const qsShelf = { mine: [], builtin: [], asked: false };
function qsLoadShelf(stage) {
  if (qsShelf.asked) return;
  qsShelf.asked = true;
  fetch(`/api/shades?board=${encodeURIComponent(BOARD.id)}`, { cache: 'no-store' }).then((r) => r.json()).then((d) => {
    qsShelf.mine = d.mine || [], qsShelf.builtin = d.builtin || [];
    renderPalette(stage);
  }).catch(() => {});
}
// One preset saved ({ add }) or deleted ({ del }): the server's list is the one — it comes back whole
const qsSaveMine = (what) => fetch('/api/shades', { method: 'PUT', body: JSON.stringify({ board: BOARD.id, ...what }) })
  .then(async (r) => { const d = await r.json(); if (!r.ok) throw new Error(d.error); qsShelf.mine = d.mine; return true; })
  .catch((e) => { saved.note = T`Not saved: ${e.message}`; return false; });
const qsPresets = () => [...builtinPresets(), ...qsShelf.builtin.map((p) => ({ ...p, builtin: true })), ...qsShelf.mine];
// The home's panel (made if there is none) as a preset says
function qsApply(stage, p) {
  const s = home();
  let l = s.layers.find((o) => o.type === 'shade');
  change(() => {
    if (!l) l = newLayer('shade', {}, s), s.layers.push(l);
    applyPreset(l, p);
  }, { structure: true });
  select({ type: 'layer', id: l.id });
  stage.focus(s);
  saved.note = T`${p.name}: the quick settings panel now`;
}
function qsTile(stage, p) {
  const layer = { id: 'qsp', type: 'shade', name: '', hidden: false, dx: 0, dy: 0, tap: null, look: 'full', color: p.color, items: convertItems(p.items, p.side, sideNow()), status: p.status, side: sideNow() };
  const key = 'qsp:' + JSON.stringify([p.color, layer.items, p.status]).length + ':' + p.id + ':' + JSON.stringify(layer.items).slice(0, 400);
  const b = h('button', { class: 'tool', title: T`${p.name}. Click: the quick settings panel becomes this one` }, thumb(key, ICON.shade, () => [layer], true), p.name);
  b.addEventListener('click', () => qsApply(stage, p));
  if (!p.builtin) {  // a saved one: to the release (into the repository's built-in ones), or away
    const rel = h('span', { class: 'tool-del', title: 'To the release: a built-in preset in the repository', role: 'button', style: 'right: 26px',
      html: '<svg viewBox="0 0 16 16"><path d="M8 12V3.5M4.5 7 8 3.5 11.5 7M3.5 13.5h9"/></svg>' });
    rel.addEventListener('click', (e) => {
      e.stopPropagation();
      fetch('/api/shades/release', { method: 'PUT', body: JSON.stringify({ board: BOARD.id, preset: p }) }).then((r) => {
        if (!r.ok) throw new Error();
        qsShelf.mine = qsShelf.mine.filter((q) => q.id !== p.id), qsShelf.builtin = [...qsShelf.builtin.filter((q) => q.id !== p.id), p];
        saved.note = T`${p.name}: built-in now (studio/presets/shades.json) — it goes out with the next release`;
        renderPalette(stage);
      }).catch(() => { saved.note = T`${p.name}: could not be moved`; });
    });
    const del = h('span', { class: 'tool-del', title: 'Delete this preset', role: 'button', html: ICON.trash });
    del.addEventListener('click', async (e) => {
      e.stopPropagation();
      if (await qsSaveMine({ del: p.id })) saved.note = T`${p.name}: deleted from the presets`;
      renderPalette(stage);
    });
    b.append(rel, del);
  }
  return b;
}
// Add: the home's panel now saved as a preset — first its name (one is offered); Enter saves, Esc or a click away — not
function qsAddTile(stage) {
  const b = h('button', { class: 'tool', title: 'Save the quick settings panel as a preset' }, h('span', { class: 'tool-pic', html: ICON.plus }), 'Add');
  b.addEventListener('click', () => {
    const l = home().layers.find((o) => o.type === 'shade');
    if (!l) return void (saved.note = 'No quick settings panel on the home screen yet');
    const taken = (n) => qsPresets().some((p) => p.name === n);
    let name = 'My shade';
    for (let k = 2; taken(name); k++) name = `My shade ${k}`;
    const input = h('input', { class: 'tool-name', type: 'text', value: name, spellcheck: 'false', 'aria-label': 'Name' });
    const edit = h('div', { class: 'tool editing' }, h('span', { class: 'tool-pic', html: ICON.plus }), input);
    b.replaceWith(edit);
    input.focus(), input.select();
    let over = false;  // (Enter, then the field's blur as it goes: once)
    const done = async (ok) => {
      if (over) return;
      over = true;
      const v = input.value.trim();
      if (ok && v && await qsSaveMine({ add: { id: 'sh' + Date.now().toString(36), ...presetOf(l, v) } })) saved.note = T`${v}: saved in Shade`;
      renderPalette(stage);
    };
    input.addEventListener('keydown', (e) => {
      e.stopPropagation();
      if (e.key === 'Enter') done(true);
      if (e.key === 'Escape') done(false);
    });
    input.addEventListener('blur', () => setTimeout(() => { if (document.contains(input)) done(false); }));
  });
  return b;
}

// The panel taken from the watch (board.js: changed on it — 2nd round's 3.1A): onto the home's panel, one undo step
window.addEventListener('qs-pulled', (e) => {
  const l = home().layers.find((o) => o.type === 'shade');
  if (!l) return;
  const got = fromLines(e.detail, screens(), l.own || []);
  change(() => {
    l.items = got.items, l.status = got.status, l.side = sideNow();
    if (got.pages) l.pages = got.pages;
    else delete l.pages;
    if (got.marks) l.marks = got.marks;
    else delete l.marks;
    if (got.unlock !== undefined) l.unlock = got.unlock;
    else delete l.unlock;
  }, { structure: true });
  setEditPage('main');
  saved.note = 'The quick settings panel: taken from the watch';
});

