// scenes.h — every scene, in the order the show plays them. Each lives in its own scene_<name>.h (SCENES.md).
// -DRAVE_SOLO=<its id> builds that scene alone (a quick check of one; tools/rave_build.sh --solo NAME, tools/rave_sim.py).
#pragma once
#include "rave.h"

#define RAVE_ID_CROSS 1
#define RAVE_ID_CADUCEUS 2
#define RAVE_ID_ECG 3
#define RAVE_ID_DNA 4
#define RAVE_ID_PILLS 5
#define RAVE_ID_HEART 6
#define RAVE_ID_MOLECULES 7
#define RAVE_ID_MARQUEE 8
#define RAVE_ID_VITALS 9
#define RAVE_ID_KALEIDO 10
#define RAVE_ID_XRAY 11

#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_CROSS
#include "scene_cross.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_DNA
#include "scene_dna.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_ECG
#include "scene_ecg.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_PILLS
#include "scene_pills.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_CADUCEUS
#include "scene_caduceus.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_MARQUEE
#include "scene_marquee.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_HEART
#include "scene_heart.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_KALEIDO
#include "scene_kaleido.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_VITALS
#include "scene_vitals.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_MOLECULES
#include "scene_molecules.h"
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_XRAY
#include "scene_xray.h"
#endif

static const Scene SCENES[] = {
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_CROSS
    scene_cross,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_DNA
    scene_dna,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_ECG
    scene_ecg,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_PILLS
    scene_pills,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_CADUCEUS
    scene_caduceus,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_MARQUEE
    scene_marquee,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_HEART
    scene_heart,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_KALEIDO
    scene_kaleido,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_VITALS
    scene_vitals,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_MOLECULES
    scene_molecules,
#endif
#if !defined(RAVE_SOLO) || RAVE_SOLO == RAVE_ID_XRAY
    scene_xray,
#endif
};
#define SCENE_N (int)(sizeof(SCENES) / sizeof(SCENES[0]))
