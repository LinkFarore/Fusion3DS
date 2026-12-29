// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Lantern Isle: a small scene for the Nintendo 3DS that shows what the enhancements of Fusion3DS
// do. It draws the way many games do: 30 pictures a second, a few hundred models, each with its own
// matrix in the vertex shader's uniforms, the sky and its clouds first, then what is solid, then water
// and smoke.
// Nothing in it depends on the clock, so the same picture number is always the same picture.

#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <string.h>
#include <tex3ds.h>

#include "isle_bin.h"
#include "isle_names.h"
#include "scene_shbin.h"

#include "bricks_t3x.h"
#include "dirt_t3x.h"
#include "fall_t3x.h"
#include "fox_t3x.h"
#include "grass_t3x.h"
#include "ground_t3x.h"
#include "leaves_t3x.h"
#include "panel_t3x.h"
#include "planks_t3x.h"
#include "plaster_t3x.h"
#include "puff_t3x.h"
#include "rock_t3x.h"
#include "tiles_t3x.h"
#include "water_t3x.h"
#include "white_t3x.h"

#define TRANSFER_FLAGS                                                                              \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |                \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |  \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

#define TAU 6.2831853f
#define RADIANS(degrees) ((degrees) * TAU / 360.0f)

// --- the models, as tools/scene.py writes them -----------------------------------------------------
typedef struct {
    char name[4];
    u32 models, vertices, indices, places, unused;
} Header;

typedef struct {
    u32 first_vertex, vertices, first_index, indices, material, both_sides;
} ModelInfo;

typedef struct {
    u32 model;
    float rows[12];
} Placed;

typedef struct {
    float position[3];
    float texture[2];
    s8 normal[4];
    u8 color[4];
} Vertex;

static const ModelInfo* models;
static const Placed* places;
static u32 place_count;
static C3D_BufInfo buffers[MODEL_COUNT];
static u16* indices;

static C3D_Tex textures[MATERIAL_COUNT];
static C3D_Tex grass, dirt, panel;

static DVLB_s* shader_file;
static shaderProgram_s program;
static struct {
    int projection, view, model, sun_way, sun_color, sky_color, tint, tex_move;
} at;

static u32 picture; // How many pictures of the scene there were

// --- small helpers --------------------------------------------------------------------------------
static float Mix(float a, float b, float t) {
    return a + (b - a) * t;
}

static float Smooth(float t) {
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}

static C3D_Mtx FromRows(const float* rows) {
    C3D_Mtx m;
    Mtx_Identity(&m);
    for (int i = 0; i < 3; ++i) {
        m.r[i] = FVec4_New(rows[i * 4], rows[i * 4 + 1], rows[i * 4 + 2], rows[i * 4 + 3]);
    }
    return m;
}

static C3D_Mtx MovedTo(float x, float y, float z) {
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, x, y, z, true);
    return m;
}

// --- drawing --------------------------------------------------------------------------------------
static void LoadTexture(C3D_Tex* texture, const void* data, size_t size, bool repeats) {
    Tex3DS_Texture file = Tex3DS_TextureImport(data, size, texture, NULL, false);
    if (!file) {
        svcBreak(USERBREAK_PANIC);
    }
    Tex3DS_TextureFree(file);
    C3D_TexSetFilter(texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilterMipmap(texture, GPU_LINEAR);
    const GPU_TEXTURE_WRAP_PARAM wrap = repeats ? GPU_REPEAT : GPU_CLAMP_TO_EDGE;
    C3D_TexSetWrap(texture, wrap, wrap);
}

#define LOAD(texture, name, repeats) LoadTexture(texture, name##_t3x, name##_t3x_size, repeats)

static void LoadScene(void) {
    const Header* header = (const Header*)isle_bin;
    models = (const ModelInfo*)(header + 1);
    places = (const Placed*)(models + header->models);
    place_count = header->places;
    const Vertex* vertices = (const Vertex*)(places + header->places);
    const u16* all_indices = (const u16*)(vertices + header->vertices);

    // The GPU reads both from memory of its own kind.
    Vertex* own_vertices = linearAlloc(header->vertices * sizeof(Vertex));
    indices = linearAlloc(header->indices * sizeof(u16));
    memcpy(own_vertices, vertices, header->vertices * sizeof(Vertex));
    memcpy(indices, all_indices, header->indices * sizeof(u16));
    for (u32 i = 0; i < MODEL_COUNT; ++i) {
        BufInfo_Init(&buffers[i]);
        BufInfo_Add(&buffers[i], own_vertices + models[i].first_vertex, sizeof(Vertex), 4, 0x3210);
    }

    LOAD(&textures[MATERIAL_GROUND], ground, false);
    LOAD(&textures[MATERIAL_TILES], tiles, true);
    LOAD(&textures[MATERIAL_PLANKS], planks, true);
    LOAD(&textures[MATERIAL_BRICKS], bricks, true);
    LOAD(&textures[MATERIAL_PLASTER], plaster, true);
    LOAD(&textures[MATERIAL_ROCK], rock, true);
    LOAD(&textures[MATERIAL_LEAVES], leaves, true);
    LOAD(&textures[MATERIAL_WHITE], white, true);
    LOAD(&textures[MATERIAL_FOX], fox, false);
    LOAD(&textures[MATERIAL_WATER], water, true);
    LOAD(&textures[MATERIAL_FALL], fall, true);
    LOAD(&textures[MATERIAL_PUFF], puff, false);
    LOAD(&grass, grass, true);
    LOAD(&dirt, dirt, true);
    LOAD(&panel, panel, false);
}

static void UseMaterial(u32 material) {
    C3D_TexBind(0, &textures[material]);
    C3D_TexEnv* first = C3D_GetTexEnv(0);
    C3D_TexEnv* second = C3D_GetTexEnv(1);
    C3D_TexEnv* third = C3D_GetTexEnv(2);
    C3D_TexEnvInit(first);
    C3D_TexEnvInit(second);
    C3D_TexEnvInit(third);
    if (material == MATERIAL_GROUND) {
        // Grass or path, as the large texture tells, then its colors and the light
        C3D_TexBind(1, &grass);
        C3D_TexBind(2, &dirt);
        C3D_TexEnvSrc(first, C3D_RGB, GPU_TEXTURE2, GPU_TEXTURE1, GPU_TEXTURE0);
        C3D_TexEnvOpRgb(first, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR,
                        GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(first, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvSrc(first, C3D_Alpha, GPU_PRIMARY_COLOR, 0, 0);
        C3D_TexEnvFunc(first, C3D_Alpha, GPU_REPLACE);
        C3D_TexEnvSrc(second, C3D_RGB, GPU_PREVIOUS, GPU_TEXTURE0, 0);
        C3D_TexEnvFunc(second, C3D_RGB, GPU_MODULATE);
        C3D_TexEnvSrc(third, C3D_RGB, GPU_PREVIOUS, GPU_PRIMARY_COLOR, 0);
        C3D_TexEnvFunc(third, C3D_RGB, GPU_MODULATE);
    } else {
        C3D_TexEnvSrc(first, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
        C3D_TexEnvFunc(first, C3D_Both, GPU_MODULATE);
    }
}

static u32 bound = MATERIAL_COUNT;

static void DrawModel(u32 model, const C3D_Mtx* place) {
    const ModelInfo* info = &models[model];
    if (bound != info->material) {
        bound = info->material;
        UseMaterial(bound);
    }
    C3D_CullFace(info->both_sides ? GPU_CULL_NONE : GPU_CULL_BACK_CCW);
    C3D_SetBufInfo(&buffers[model]);
    C3D_FVUnifMtx3x4(GPU_VERTEX_SHADER, at.model, place);
    C3D_DrawElements(GPU_TRIANGLES, info->indices, C3D_UNSIGNED_SHORT, indices + info->first_index);
}

static void SetTint(float r, float g, float b, float a) {
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.tint, r, g, b, a);
}

// Towards the sun. Sun Shadows puts its sun behind the first camera, 60 degrees to its left. As the
// program starts with a camera that is 18 degrees to the left of the isle's front, both agree.
#define SUN_X -0.5578f
#define SUN_Y 0.8213f
#define SUN_Z 0.1195f

/// The sun, how bright it is, and the light of the sky
typedef enum { LIGHT_NONE, LIGHT_ISLE, LIGHT_CLOUDS } Light;

static void SetLight(Light light) {
    static const float sun[3][4] = {
        {0.0f, 0.0f, 0.0f, 1.0f}, {0.30f, 0.28f, 0.23f, 0.70f}, {0.10f, 0.10f, 0.08f, 0.90f}};
    static const float sky[3][3] = {
        {0.0f, 0.0f, 0.0f}, {0.10f, 0.11f, 0.15f}, {0.06f, 0.06f, 0.08f}};
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.sun_way, SUN_X, SUN_Y, SUN_Z, 0.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.sun_color, sun[light][0], sun[light][1], sun[light][2],
                  sun[light][3]);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.sky_color, sky[light][0], sky[light][1], sky[light][2], 0.0f);
}

// --- the sky --------------------------------------------------------------------------------------
#define SKY_ROWS 6
static Vertex* flat; // The sky, then the picture of the lower screen, then what clears the depth

static void MakeFlat(void) {
    static const u8 colors[SKY_ROWS][3] = {{255, 236, 214}, {214, 240, 250}, {168, 224, 250},
                                           {112, 196, 246}, {66, 160, 236},  {40, 126, 214}};
    static const float heights[SKY_ROWS] = {-1.0f, -0.55f, -0.1f, 0.3f, 0.7f, 1.0f};
    flat = linearAlloc(sizeof(Vertex) * (SKY_ROWS * 2 + 8));
    memset(flat, 0, sizeof(Vertex) * (SKY_ROWS * 2 + 8));
    for (int i = 0; i < SKY_ROWS * 2; ++i) {
        // The picture stands on its side: x is up in it.
        flat[i].position[0] = heights[i / 2];
        flat[i].position[1] = i % 2 ? 1.0f : -1.0f;
        flat[i].position[2] = -0.5f;
        flat[i].normal[1] = 127;
        memcpy(flat[i].color, colors[i / 2], 3);
        flat[i].color[3] = 255;
    }
    Vertex* corner = flat + SKY_ROWS * 2;
    for (int i = 0; i < 4; ++i) {
        corner[i].position[0] = i < 2 ? -1.0f : 1.0f;
        corner[i].position[1] = i % 2 ? -1.0f : 1.0f;
        corner[i].position[2] = -0.5f;
        corner[i].texture[0] = i % 2 ? 320.0f / 512.0f : 0.0f;
        corner[i].texture[1] = i < 2 ? 16.0f / 256.0f : 1.0f;
        corner[i].normal[1] = 127;
        memset(corner[i].color, 255, 4);
        // As far away as can be
        corner[4 + i] = corner[i];
        corner[4 + i].position[2] = 0.0f;
    }
}

static void DrawFlat(int first, int count, bool clears_depth) {
    C3D_Mtx one;
    Mtx_Identity(&one);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, at.projection, &one);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, at.view, &one);
    C3D_FVUnifMtx3x4(GPU_VERTEX_SHADER, at.model, &one);
    SetLight(LIGHT_NONE);
    SetTint(1.0f, 1.0f, 1.0f, 1.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.tex_move, 0.0f, 0.0f, 0.0f, 0.0f);
    C3D_BufInfo buffer;
    BufInfo_Init(&buffer);
    BufInfo_Add(&buffer, flat, sizeof(Vertex), 4, 0x3210);
    C3D_SetBufInfo(&buffer);
    C3D_CullFace(GPU_CULL_NONE);
    if (clears_depth) {
        // It is behind everything, and only what is nearer is written over. (With GPU_ALWAYS, Fusion3DS
        // would take it for a menu that lies over the scene.)
        C3D_DepthTest(true, GPU_LESS, GPU_WRITE_DEPTH);
    } else {
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    }
    C3D_DrawArrays(GPU_TRIANGLE_STRIP, first, count);
}

// --- the camera -----------------------------------------------------------------------------------
/// Where the fox stands and which way it looks in a still view, while it waves
typedef struct {
    float x, y, z, heading;
} Pose;

typedef struct {
    float target[3];
    float turn, tilt; // In degrees: 0 is in front of the isle, and more is to its right
    float distance;
    float lens; // From the picture's lower edge to its upper one, in degrees
    const Pose* pose; // NULL lets the fox walk.
} View;

static const Pose at_door = {0.85f, 0.02f, 1.85f, 3.0f};
static const Pose at_house = {0.95f, 0.02f, 1.95f, -14.0f};
static const Pose at_ruin = {-18.68f, -2.225f, -10.78f, 16.0f};

static const View views[] = {
    {{0.35f, 2.35f, 0.0f}, -3.0f, 23.0f, 27.0f, 27.0f, NULL},         // The isle
    {{1.12f, 1.28f, 1.85f}, 4.0f, 4.0f, 2.5f, 32.0f, &at_door},       // The fox
    {{1.9f, 1.55f, -0.6f}, -20.0f, 17.0f, 13.5f, 27.0f, &at_house},   // The house
    {{-4.0f, 4.15f, -2.2f}, 18.0f, 6.0f, 13.2f, 30.0f, NULL},         // The windmill
    {{0.17f, 0.42f, -0.42f}, -12.0f, 31.0f, 1.80f, 30.0f, NULL},      // The fruit stand
    {{-18.72f, -1.28f, -10.78f}, 22.0f, 3.0f, 3.5f, 32.0f, &at_ruin}, // The ruin
    {{4.2f, 0.6f, 2.4f}, 36.0f, 21.0f, 12.0f, 28.0f, NULL},           // The pond
};
#define HOUSE_VIEW 2
#define STAND_VIEW 4
#define VIEWS ((int)(sizeof(views) / sizeof(views[0])))

#define FIRST_TURN -18.0f

static int view = -1; // -1 is the camera's trip
static u32 trip;

/// The camera's trip around the front of the isle, which takes 40 seconds.
static View Trip(void) {
    const float t = (float)(trip % 1200) / 1200.0f;
    View v = views[0];
    v.turn = FIRST_TURN + 24.0f * (0.5f - 0.5f * cosf(t * TAU)) * 1.7f;
    v.tilt = 23.0f - 5.0f * sinf(t * TAU * 2.0f + 0.6f) + 5.0f * 0.5646f;
    v.distance = 30.0f - 5.0f * (0.5f - 0.5f * cosf(t * TAU));
    return v;
}

// --- the fox --------------------------------------------------------------------------------------
typedef struct {
    float x, y, z, heading;
    float step;  // How far its legs are, in turns
    float moves; // From 0, when it stands, to 1
    float waves; // From 0 to 1, when its arm is up
} Fox;

static float walk_length;
static float walk_at[WALK_COUNT];

static void MeasureWalk(void) {
    for (int i = 1; i < WALK_COUNT; ++i) {
        const float dx = WALK[i][0] - WALK[i - 1][0];
        const float dz = WALK[i][1] - WALK[i - 1][1];
        walk_length += sqrtf(dx * dx + dz * dz);
        walk_at[i] = walk_length;
    }
}

static void PlaceOnWalk(float way, float* x, float* z, float* heading) {
    int i = 1;
    while (i < WALK_COUNT - 1 && walk_at[i] < way) {
        ++i;
    }
    const float t = (way - walk_at[i - 1]) / (walk_at[i] - walk_at[i - 1]);
    *x = Mix(WALK[i - 1][0], WALK[i][0], t);
    *z = Mix(WALK[i - 1][1], WALK[i][1], t);
    *heading = atan2f(WALK[i][0] - WALK[i - 1][0], WALK[i][1] - WALK[i - 1][1]);
}

/// The fox walks to the end of the path and back. In the middle of the way there it stops, turns to
/// the camera and waves.
static Fox FindFox(u32 now, const View* v) {
    const float speed = 0.042f;
    const u32 pause = 24;
    const u32 greets = 96;     // How long it stands in the middle, and
    const float turning = 14.0f; // how many pictures of that it takes to turn
    const float stop = 2.35f;    // Where on the way
    const u32 way = (u32)(walk_length / speed);
    const u32 first = (u32)(stop / speed);
    u32 round = now % (2 * (way + pause) + greets);
    float moves = 1.0f;
    float waves = 0.0f;
    if (round >= first + greets) {
        round -= greets;
    } else if (round >= first) {
        const float since = (float)(round - first);
        waves = Smooth(since / turning) * Smooth(((float)greets - since) / turning);
        moves = 1.0f - waves;
        round = first;
    }
    const bool goes_back = round >= way + pause;
    const u32 part = goes_back ? round - way - pause : round;
    const float along = part < way ? (float)part * speed : walk_length;
    const float here = goes_back ? walk_length - along : along;
    Fox fox = {.y = 0.02f, .step = (float)now / 17.0f, .moves = moves, .waves = waves};
    PlaceOnWalk(here, &fox.x, &fox.z, &fox.heading);
    // The heading of the straight pieces, made smooth
    float ahead_x, ahead_z, behind_x, behind_z, unused;
    PlaceOnWalk(fminf(here + 0.35f, walk_length), &ahead_x, &ahead_z, &unused);
    PlaceOnWalk(fmaxf(here - 0.35f, 0.0f), &behind_x, &behind_z, &unused);
    fox.heading = atan2f(ahead_x - behind_x, ahead_z - behind_z);
    if (goes_back) {
        fox.heading += TAU / 2.0f;
    }
    if (part >= way) {
        fox.heading += TAU / 2.0f * Smooth((float)(part - way) / (float)pause);
        fox.moves = 0.35f;
    }
    if (waves > 0.0f) {
        const float to_camera = RADIANS(v->turn - 14.0f);
        fox.heading = Mix(fox.heading, to_camera, waves);
    }
    return fox;
}

static Fox PosedFox(const Pose* pose) {
    return (Fox){.x = pose->x, .y = pose->y, .z = pose->z, .heading = RADIANS(pose->heading),
                 .step = (float)picture / 17.0f, .moves = 0.0f, .waves = 1.0f};
}

static void DrawPart(u32 model, const C3D_Mtx* base, float x, float y, float z, float turn_x,
                     float turn_y, float turn_z, float scale_x) {
    C3D_Mtx m = *base;
    Mtx_Translate(&m, x, y, z, true);
    Mtx_RotateY(&m, turn_y, true);
    Mtx_RotateX(&m, turn_x, true);
    Mtx_RotateZ(&m, turn_z, true);
    if (scale_x != 1.0f) {
        Mtx_Scale(&m, scale_x, 1.0f, 1.0f);
    }
    DrawModel(model, &m);
}

static void DrawFox(const Fox* fox) {
    const float swing = sinf(fox->step * TAU);
    const float hop = fabsf(cosf(fox->step * TAU)) * fox->moves;
    const float calm = 1.0f - fox->moves;
    const float waves = fox->waves;
    const float breath = sinf(fox->step * TAU / 3.0f);

    C3D_Mtx base = MovedTo(fox->x, fox->y, fox->z);
    Mtx_RotateY(&base, fox->heading, true);
    Mtx_Scale(&base, 0.90f, 0.90f, 0.90f);
    for (int side = -1; side <= 1; side += 2) {
        DrawPart(MODEL_FOX_LEG, &base, side * 0.155f, 0.345f + hop * 0.03f, 0.0f,
                 side * swing * 0.62f * fox->moves, waves * side * 0.16f, 0.0f, 1.0f);
    }
    C3D_Mtx body = base;
    Mtx_Translate(&body, 0.0f, 0.66f + hop * 0.055f + calm * breath * 0.008f, 0.0f, true);
    Mtx_RotateX(&body, 0.07f * fox->moves, true);
    Mtx_RotateZ(&body, swing * 0.05f * fox->moves + waves * 0.03f, true);
    DrawModel(MODEL_FOX_BODY, &body);
    DrawPart(MODEL_FOX_TAIL, &body, 0.0f, -0.16f, -0.24f, -0.12f - 0.24f * waves + breath * 0.05f,
             TAU / 2.0f + Mix(swing * 0.24f, 0.74f + breath * 0.16f, waves), 0.0f, 1.0f);
    // It waves with its left arm.
    DrawPart(MODEL_FOX_ARM, &body, -0.27f, 0.20f, 0.02f, swing * 0.75f * fox->moves, 0.0f, -0.42f,
             1.0f);
    DrawPart(MODEL_FOX_ARM, &body, 0.27f, 0.20f, 0.02f, -swing * 0.75f * fox->moves, 0.0f,
             Mix(0.42f, 2.15f + 0.30f * sinf(fox->step * TAU * 4.0f / 3.0f), waves), 1.0f);
    DrawPart(MODEL_FOX_SCARF, &body, 0.0f, 0.315f, 0.0f, 0.10f, 0.0f, 0.0f, 1.0f);
    // The scarf's ends hang down over its back, and blow out behind it when it walks.
    for (int side = -1; side <= 1; side += 2) {
        const float wave = sinf(fox->step * TAU + side * 0.9f);
        DrawPart(side < 0 ? MODEL_FOX_END_RED : MODEL_FOX_END_BLUE, &body, side * 0.12f, 0.29f, -0.27f,
                 0.95f - 0.55f * fox->moves + 0.12f * wave,
                 TAU / 2.0f - side * (0.22f + 0.30f * calm) + 0.08f * wave, 0.0f, 1.0f);
    }

    C3D_Mtx head = body;
    Mtx_Translate(&head, 0.0f, 0.70f, 0.02f, true);
    Mtx_RotateX(&head, -0.05f * fox->moves + calm * breath * 0.02f, true);
    Mtx_RotateZ(&head, Mix(-swing * 0.04f, 0.10f + breath * 0.02f, waves), true);
    DrawModel(MODEL_FOX_HEAD, &head);
    for (int side = -1; side <= 1; side += 2) {
        DrawPart(MODEL_FOX_EAR, &head, side * 0.265f, 0.265f, -0.02f, -0.10f, side * 0.30f,
                 -side * 0.36f, 1.0f);
    }
    DrawModel(MODEL_FOX_FACE, &head);
}

// --- the rest that moves --------------------------------------------------------------------------
typedef struct {
    float x, y, z, size;
    u32 model;
} Cloud;

static const Cloud clouds[] = {
    {-9.0f, -9.6f, -4.0f, 1.9f, MODEL_CLOUD_A},  {3.5f, -10.6f, -2.0f, 2.1f, MODEL_CLOUD_A},
    {13.5f, -9.4f, -6.0f, 2.0f, MODEL_CLOUD_B},  {-20.5f, -9.2f, -21.0f, 2.6f, MODEL_CLOUD_A},
    {21.5f, -7.5f, -15.0f, 2.4f, MODEL_CLOUD_A}, {-3.0f, -8.0f, -20.0f, 2.8f, MODEL_CLOUD_A},
    {10.0f, -7.0f, -25.0f, 2.9f, MODEL_CLOUD_B}, {-20.0f, -13.0f, -40.0f, 2.0f, MODEL_CLOUD_A},
    {5.5f, 7.0f, -44.0f, 1.8f, MODEL_CLOUD_B},   {23.0f, 6.0f, -38.0f, 2.2f, MODEL_CLOUD_A},
    {-29.0f, 8.0f, -40.0f, 2.1f, MODEL_CLOUD_B}, {-21.0f, -9.0f, 2.0f, 1.7f, MODEL_CLOUD_B},
    {20.0f, -10.5f, 1.0f, 1.9f, MODEL_CLOUD_A},
};

/// The clouds are a part of the sky: everything else is drawn over them, and as nothing is left of
/// their depth, no effect that goes by it puts shade or edges on them.
static void DrawClouds(void) {
    const float seconds = (float)picture / 30.0f;

    SetLight(LIGHT_CLOUDS);
    for (u32 i = 0; i < sizeof(clouds) / sizeof(clouds[0]); ++i) {
        const Cloud* cloud = &clouds[i];
        C3D_Mtx m = MovedTo(cloud->x + 0.35f * sinf(seconds * 0.12f + i), cloud->y, cloud->z);
        Mtx_RotateY(&m, (float)i * 1.3f * (i % 2 ? 0.2f : -0.15f), true);
        Mtx_Scale(&m, cloud->size, cloud->size, cloud->size);
        DrawModel(cloud->model, &m);
    }
    DrawFlat(SKY_ROWS * 2 + 4, 4, true);
}

static void DrawMovers(void) {
    const float seconds = (float)picture / 30.0f;

    // The windmill makes a turn in 2.4 seconds.
    C3D_Mtx sails = FromRows(HUB);
    Mtx_RotateZ(&sails, -RADIANS(5.0f * (float)(picture % 72) + 18.0f), true);
    DrawModel(MODEL_SAILS_WOOD, &sails);
    DrawModel(MODEL_SAILS_CLOTH, &sails);

    C3D_Mtx flag = MovedTo(FLAG[0], FLAG[1], FLAG[2]);
    Mtx_RotateY(&flag, 0.25f * sinf(seconds * 3.1f) - 0.3f, true);
    DrawModel(MODEL_FLAG, &flag);

    static const float balloons[][4] = {{11.7f, 2.8f, -7.6f, 0.95f}, {18.95f, 4.3f, -8.8f, 1.15f},
                                        {-15.3f, 4.6f, -5.0f, 0.95f},
                                        {23.0f, 3.6f, 0.6f, 1.15f}};
    // In the view of the house the first one would hang right behind the tower.
    for (int i = view == HOUSE_VIEW ? 1 : 0; i < 4; ++i) {
        C3D_Mtx m = MovedTo(balloons[i][0], balloons[i][1] + 0.18f * sinf(seconds * 0.7f + i),
                            balloons[i][2]);
        Mtx_RotateY(&m, seconds * 0.12f + (float)i, true);
        Mtx_Scale(&m, balloons[i][3], balloons[i][3], balloons[i][3]);
        DrawModel(MODEL_BALLOON, &m);
        DrawModel(MODEL_BASKET, &m);
    }

    for (int i = 0; i < 4; ++i) {
        const float turn = seconds * 0.55f + (float)i * 0.42f;
        const float flap = 0.55f * sinf(seconds * 7.0f + (float)i * 1.7f);
        C3D_Mtx m = MovedTo(-1.0f + 7.0f * sinf(turn), 6.1f + 0.35f * (float)i, -5.0f + 4.0f * cosf(turn));
        Mtx_RotateY(&m, turn + TAU / 4.0f, true);
        DrawModel(MODEL_BIRD, &m);
        C3D_Mtx right = m;
        Mtx_RotateZ(&right, flap, true);
        DrawModel(MODEL_WING, &right);
        C3D_Mtx left = m;
        Mtx_RotateZ(&left, -flap, true);
        Mtx_Scale(&left, -1.0f, 1.0f, 1.0f);
        DrawModel(MODEL_WING, &left);
    }
}

/// What can be seen through comes last, and does not hide what is behind it.
static void DrawWater(const C3D_Mtx* camera) {
    const float seconds = (float)picture / 30.0f;
    C3D_Mtx one;
    Mtx_Identity(&one);
    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.tex_move, 0.02f * sinf(seconds * 0.8f), seconds * 0.03f, 0.0f,
                  0.0f);
    DrawModel(MODEL_POND, &one);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.tex_move, 0.0f, fmodf(seconds * 0.55f, 1.0f), 0.0f, 0.0f);
    DrawModel(MODEL_FALL, &one);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.tex_move, 0.0f, 0.0f, 0.0f, 0.0f);

    // Smoke and spray always face the camera: its rows are the way to the right and up.
    for (int i = 0; i < 12; ++i) {
        const bool is_smoke = i < 6;
        const float age = fmodf(seconds * (is_smoke ? 0.22f : 0.5f) + (float)i / 6.0f, 1.0f);
        const float size = is_smoke ? 0.35f + 0.95f * age : 0.5f + 0.7f * age;
        const float* from = is_smoke ? CHIMNEY : FALL_EDGE;
        const float side = sinf((float)i * 2.1f);
        const float x = from[0] + (is_smoke ? 0.9f * age * age + 0.10f * side : 0.45f * side);
        const float y = from[1] + (is_smoke ? 1.9f * age + 0.1f : -0.30f - 1.1f * age);
        const float z = from[2] + (is_smoke ? 0.0f : 0.2f * cosf((float)i * 4.0f));
        C3D_Mtx m = MovedTo(x, y, z);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                m.r[row].c[3 - column] = camera->r[column].c[3 - row] * size;
            }
        }
        const float seen = (is_smoke ? 0.55f : 0.34f) * Smooth(age * 5.0f) * (1.0f - age);
        SetTint(1.0f, 1.0f, 1.0f, seen);
        DrawModel(MODEL_PUFF, &m);
    }
    SetTint(1.0f, 1.0f, 1.0f, 1.0f);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
}

static void DrawScene(const View* v, const Fox* fox, float eye) {
    bound = MATERIAL_WHITE;
    UseMaterial(bound);
    DrawFlat(0, SKY_ROWS * 2, false);

    const C3D_FVec target = FVec3_New(v->target[0], v->target[1], v->target[2]);
    const float turn = RADIANS(v->turn);
    const float tilt = RADIANS(v->tilt);
    const C3D_FVec place = FVec3_New(target.x + v->distance * sinf(turn) * cosf(tilt),
                                     target.y + v->distance * sinf(tilt),
                                     target.z + v->distance * cosf(turn) * cosf(tilt));
    C3D_Mtx camera;
    Mtx_LookAt(&camera, place, target, FVec3_New(0.0f, 1.0f, 0.0f), false);
    // The sky has a camera of its own that sees farther, as in many games.
    for (int part = 0; part < 2; ++part) {
        const float nearest = part ? 1.0f : 6.0f;
        const float farthest = part ? 160.0f : 400.0f;
        C3D_Mtx projection;
        if (eye == 0.0f) {
            Mtx_PerspTilt(&projection, RADIANS(v->lens), C3D_AspectRatioTop, nearest, farthest, false);
        } else {
            Mtx_PerspStereoTilt(&projection, RADIANS(v->lens), C3D_AspectRatioTop, nearest, farthest,
                                eye, v->distance, false);
        }
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, at.projection, &projection);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, at.view, &camera);
        if (part == 0) {
            C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
            DrawClouds();
        }
    }
    // How often the grass and the path repeat
    C3D_FVUnifSet(GPU_VERTEX_SHADER, at.tex_move, 0.0f, 0.0f, 0.42f, -0.42f);
    SetLight(LIGHT_ISLE);
    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);

    for (u32 i = 0; i < place_count; ++i) {
        const C3D_Mtx m = FromRows(places[i].rows);
        // Fruit is drawn with fewer triangles where it is small.
        const u32 model = places[i].model;
        const bool is_fruit = model >= MODEL_PEACH && model <= MODEL_LEMON_FAR;
        DrawModel(is_fruit && view != STAND_VIEW ? model + 1 : model, &m);
    }
    DrawFox(fox);
    DrawMovers();
    DrawWater(&camera);
}

int main(void) {
    gfxInitDefault();
    gfxSet3D(true);
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 4);
    C3D_RenderTarget* eyes[2];
    for (int i = 0; i < 2; ++i) {
        eyes[i] = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
        C3D_RenderTargetSetOutput(eyes[i], GFX_TOP, i ? GFX_RIGHT : GFX_LEFT, TRANSFER_FLAGS);
    }
    C3D_RenderTarget* lower = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, -1);
    C3D_RenderTargetSetOutput(lower, GFX_BOTTOM, GFX_LEFT, TRANSFER_FLAGS);

    shader_file = DVLB_ParseFile((u32*)scene_shbin, scene_shbin_size);
    shaderProgramInit(&program);
    shaderProgramSetVsh(&program, &shader_file->DVLE[0]);
    C3D_BindProgram(&program);
    at.projection = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
    at.view = shaderInstanceGetUniformLocation(program.vertexShader, "view");
    at.model = shaderInstanceGetUniformLocation(program.vertexShader, "model");
    at.sun_way = shaderInstanceGetUniformLocation(program.vertexShader, "sunWay");
    at.sun_color = shaderInstanceGetUniformLocation(program.vertexShader, "sunColor");
    at.sky_color = shaderInstanceGetUniformLocation(program.vertexShader, "skyColor");
    at.tint = shaderInstanceGetUniformLocation(program.vertexShader, "tint");
    at.tex_move = shaderInstanceGetUniformLocation(program.vertexShader, "texMove");

    C3D_AttrInfo* attributes = C3D_GetAttrInfo();
    AttrInfo_Init(attributes);
    AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(attributes, 2, GPU_BYTE, 4);
    AttrInfo_AddLoader(attributes, 3, GPU_UNSIGNED_BYTE, 4);

    LoadScene();
    MakeFlat();
    MeasureWalk();

    // Every second refresh, like many games
    C3D_FrameRate(30.0f);
    bool runs = true;
    while (aptMainLoop()) {
        hidScanInput();
        const u32 pressed = hidKeysDown();
        if (pressed & KEY_START) {
            break;
        }
        if (pressed & KEY_DRIGHT) {
            view = (view + 1) % VIEWS;
        }
        if (pressed & KEY_DLEFT) {
            view = view <= 0 ? VIEWS - 1 : view - 1;
        }
        if (pressed & KEY_DUP) {
            view = -1;
        }
        if (pressed & KEY_A) {
            runs = !runs;
        }

        const View v = view < 0 ? Trip() : views[view];
        const Fox fox = v.pose ? PosedFox(v.pose) : FindFox(picture + 40, &v);
        const float slider = osGet3DSliderState();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        for (int i = 0; i < (slider > 0.0f ? 2 : 1); ++i) {
            C3D_RenderTargetClear(eyes[i], C3D_CLEAR_ALL, 0xA8E0FAFF, 0);
            C3D_FrameDrawOn(eyes[i]);
            DrawScene(&v, &fox, slider * v.distance * 0.012f * (i ? 1.0f : -1.0f));
        }
        C3D_FrameDrawOn(lower);
        bound = MATERIAL_WHITE;
        UseMaterial(bound);
        C3D_TexBind(0, &panel);
        DrawFlat(SKY_ROWS * 2, 4, false);
        C3D_FrameEnd(0);
        if (runs) {
            ++picture;
            ++trip;
        }
    }

    C3D_Fini();
    gfxExit();
    return 0;
}
