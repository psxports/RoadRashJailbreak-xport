#include "hd.h"
#include "psx_gpu.h"
#include "camera.h"
#include "model.h"
#include "animation.h"
#include "rider_body.h"
#include "ambient_actors.h"
#include "rider.h"
#include "traffic.h"
#include "passing_actors.h"
#include "geometry.h"
#include "environment.h"
#include "effects.h"
#include "scene_resources.h"
#include "scene_render.h"
#include "render.h"
#include "race.h"
#include "session.h"
#include "vid.h"
#include "vid_psx_sampling.h"
#include "vid_shadow.h"
#include "hd_flares.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static struct
{
    uint32 *pixels;
    size_t capacity;
    sint32 width, height;
} og_image;

static struct
{
    HD_POSE previous, current;
    CAMERA_TARGET tracked;
    const sint32 *director_target;
    uint32 valid, mode, mode_ticks;
} camera_history[CAMERA_COUNT];

enum
{
    HD_PASS_OPAQUE,
    HD_PASS_CUTOUT,
    HD_PASS_HALF,
    HD_PASS_ADD,
    HD_PASS_SUBTRACT,
    HD_PASS_QUARTER,
    HD_PASS_STP_OPAQUE,
    HD_PASS_COUNT
};

static const char world_vertex_source[] = "layout(location=0) in vec4 aPos;layout(location=1) in vec2 aUV;"
                                          "layout(location=2) in vec4 aColor;layout(location=5) in uvec4 aTexture;"
                                          "layout(location=6) in uvec2 aRect;layout(location=4) in vec4 aExtra;uniform vec4 uDraw[8];"
                                          "out vec2 vUV;out vec4 vColor;out float vDepth;out vec2 vFog;"
                                          "flat out uvec4 vTexture;flat out uint vWindow;out vec3 vShadowPoint;"
                                          "void main(){vec4 p=vec4(aPos.xyz+aExtra.xyz,1.0);"
                                          "vec3 view=vec3(dot(uDraw[0],p),dot(uDraw[1],p),dot(uDraw[2],p));"
                                          "float nearZ=uDraw[3].z,farZ=uDraw[3].w;"
                                          "gl_Position=vec4(view.x*uDraw[3].x+view.z*uDraw[4].x,"
                                          "-view.y*uDraw[3].y+view.z*uDraw[4].y,"
                                          "view.z*(farZ+nearZ)/(farZ-nearZ)-2.0*farZ*nearZ/(farZ-nearZ),view.z);"
                                          "vShadowPoint=p.xyz+uDraw[5].xyz;vUV=aUV+vec2(aExtra.w,0.0);vColor=aColor/255.0;vDepth=view.z;vFog=vec2(0.0);"
                                          "vTexture=aTexture;vTexture.z|=256u;if((aTexture.z&32u)!=0u)vTexture.y=uint(uDraw[4].z);vWindow=aTexture.w|(aRect.x<<16)|(aRect.y<<20);}";

static const char effect_vertex_source[] = "layout(location=0) in vec4 aPos;layout(location=1) in vec2 aUV;"
                                           "layout(location=2) in vec4 aColor;layout(location=4) in vec4 aExtra;"
                                           "uniform vec4 uDraw[8];"
                                           "out vec2 vUV;out vec4 vColor;out float vDepth;out vec2 vFog;"
                                           "flat out uvec4 vTexture;flat out uint vWindow;out vec3 vShadowPoint;"
                                           "void main(){vec4 p=vec4(aPos.xyz,1.0);"
                                           "vec3 view=vec3(dot(uDraw[0],p),dot(uDraw[1],p),dot(uDraw[2],p));"
                                           "float nearZ=uDraw[3].z,farZ=uDraw[3].w;"
                                           "gl_Position=vec4(view.x*uDraw[3].x+view.z*uDraw[4].x,"
                                           "-view.y*uDraw[3].y+view.z*uDraw[4].y,"
                                           "view.z*(farZ+nearZ)/(farZ-nearZ)-2.0*farZ*nearZ/(farZ-nearZ),view.z);"
                                           "vShadowPoint=p.xyz;vUV=aUV;vColor=aColor/255.0;vDepth=view.z;vFog=vec2(0.0);"
                                           "vTexture=uvec4(aExtra.xyz,0.0);vWindow=uint(aExtra.w);}";

static const char model_vertex_source[] = "layout(location=0) in vec4 aPos;layout(location=1) in vec2 aUV;"
                                          "layout(location=2) in vec4 aColor;layout(location=5) in uvec4 aTexture;"
                                          "layout(location=6) in uvec2 aRect;uniform vec4 uDraw[8];"
                                          "layout(location=4) in vec4 aExtra;uniform sampler2D uAux0;"
                                          "out vec2 vUV;out vec4 vColor;out float vDepth;out vec2 vFog;"
                                          "flat out uvec4 vTexture;flat out uint vWindow;out vec3 vShadowPoint;"
                                          "void main(){vec4 p=vec4(aPos.xyz,1.0);"
                                          "int bone=int(aExtra.x);vec4 world=vec4(dot(texelFetch(uAux0,ivec2(0,bone),0),p),"
                                          "dot(texelFetch(uAux0,ivec2(1,bone),0),p),dot(texelFetch(uAux0,ivec2(2,bone),0),p),1.0);"
                                          "vec3 view=vec3(dot(uDraw[0],world),dot(uDraw[1],world),dot(uDraw[2],world));"
                                          "float nearZ=uDraw[3].z,farZ=uDraw[3].w;"
                                          "gl_Position=vec4(view.x*uDraw[3].x+view.z*uDraw[4].x,"
                                          "-view.y*uDraw[3].y+view.z*uDraw[4].y,"
                                          "view.z*(farZ+nearZ)/(farZ-nearZ)-2.0*farZ*nearZ/(farZ-nearZ),view.z);"
                                          "vShadowPoint=world.xyz;vUV=aUV;vColor=aColor/255.0;vDepth=view.z;vFog=vec2(0.0);"
                                          "vTexture=aTexture;vWindow=aTexture.w|(aRect.x<<16);}";

static const char ui_vertex_source[] = "layout(location=0) in vec4 aPos;layout(location=1) in vec2 aUV;"
                                       "layout(location=2) in vec4 aColor;layout(location=4) in float aAlpha;"
                                       "layout(location=5) in uvec4 aTexture;layout(location=6) in uvec2 aRect;"
                                       "uniform vec4 uDraw[8];out vec2 vUV;out vec4 vColor;out float vDepth;out vec2 vFog;"
                                       "flat out uvec4 vTexture;flat out uint vWindow;out vec3 vShadowPoint;"
                                       "void main(){gl_Position=vec4(aPos.xy*uDraw[0].xy+aPos.ww*uDraw[0].zw,aPos.zw);vUV=aUV;vColor=vec4(aColor.rgb/255.0,aAlpha);"
                                       "vShadowPoint=vec3(0.0);vDepth=0.0;vFog=vec2(0.0);vTexture=aTexture;vWindow=aTexture.w|(aRect.x<<16);}";

static const char actor_shadow_vertex_source[] = "layout(location=0)in vec4 aPos;layout(location=1)in vec2 aUV;layout(location=2)in vec4 aColor;"
                                                 "layout(location=4)in vec4 aExtra;layout(location=5)in uvec4 aTexture;layout(location=6)in uvec2 aRect;"
                                                 "uniform sampler2D uAux0;uniform vec4 uDraw[8];out vec2 vUV;out vec4 vColor;out float vDepth;out vec2 vFog;"
                                                 "flat out uvec4 vTexture;flat out uint vWindow;out vec3 vShadowPoint;"
                                                 "void main(){int bone=int(aExtra.x);vec4 p=vec4(aPos.xyz,1.0);vec4 world=vec4("
                                                 "dot(texelFetch(uAux0,ivec2(0,bone),0),p),dot(texelFetch(uAux0,ivec2(1,bone),0),p),dot(texelFetch(uAux0,ivec2(2,bone),0),p),1.0);"
                                                 "gl_Position=vec4(dot(uDraw[0],world),dot(uDraw[1],world),dot(uDraw[2],world),1.0);"
                                                 "vUV=aUV;vColor=aColor/255.0;vDepth=0.0;vFog=vec2(0.0);vTexture=aTexture;vTexture.z=(vTexture.z|4u)&~128u;vWindow=aTexture.w|(aRect.x<<16);vShadowPoint=world.xyz;}";

/* Receiver-plane bias covers the bilinear footprint inside each comparison tap */
#define HD_ACTOR_SHADOW_FRAGMENT \
    "uniform highp sampler2DArrayShadow uAux1;uniform sampler2D uAux2;uniform vec4 uDraw[8];in vec3 vShadowPoint;" VID_SHADOW_SAMPLING_GLSL "vec3 hdShadowCoord(int layer,vec4 world){return vec3(dot(texelFetch(uAux2,ivec2(0,layer),0),world),dot(texelFetch(uAux2,ivec2(1,layer),0),world),dot(texelFetch(uAux2,ivec2(2,layer),0),world))*0.5+0.5;}" \
    "float hdShadowEdge(vec3 p){return min(min(p.x,p.y),min(1.0-p.x,1.0-p.y));}" \
    "float hdShadowSample(vec3 p,vec2 gradient,int layer,vec2 texel){float edge=hdShadowEdge(p);" \
    "if(p.z<=0.0||p.z>=1.0||edge<=2.0*texel.x)return 1.0;" \
    "p.z-=0.125*texel.x+dot(abs(gradient),texel);float visibility=vidShadowTent3Array(uAux1,p,float(layer),texel,gradient);return mix(1.0,visibility,smoothstep(2.0*texel.x,16.0*texel.x,edge));}" \
    "vec3 hdActorShadow(vec3 color,vec3 light){if(uParams[0].w==0.0||uDraw[6].y==0.0)return color*light;int layer=int(uDraw[6].x);vec4 world=vec4(vShadowPoint,1.0);vec2 texel=1.0/vec2(textureSize(uAux1,0).xy);" \
    "vec3 nearPoint=hdShadowCoord(layer,world),farPoint=hdShadowCoord(layer+1,world);" \
    "vec2 nearGradient=vidShadowGradient(dFdx(nearPoint),dFdy(nearPoint)),farGradient=vidShadowGradient(dFdx(farPoint),dFdy(farPoint));" \
    "float nearWeight=(nearPoint.z>0.0&&nearPoint.z<1.0)?smoothstep(2.0*texel.x,0.12,hdShadowEdge(nearPoint)):0.0;float nearVisibility=1.0,farVisibility=1.0;" \
    "if(nearWeight>0.0)nearVisibility=hdShadowSample(nearPoint,nearGradient,layer,texel);" \
    "if(nearWeight<1.0&&uDraw[6].y>1.0)farVisibility=hdShadowSample(farPoint,farGradient,layer+1,texel);" \
    "float coverage=1.0-mix(farVisibility,nearVisibility,nearWeight);if((vTexture.z&256u)!=0u){float scale=(vTexture.z&3u)==1u?255.0/128.0:1.0;return color*mix(light,min(light,uDraw[7].rgb*scale),coverage);}return max(color*light-uDraw[7].rgb*coverage,vec3(0.0));}"

static const char psx_fragment_source[] = "flat in uvec4 vTexture;flat in uint vWindow;"
                                          "uniform sampler2D uAux0;uint vidPsxWord(ivec2 address){vec4 sampleColor;"
                                          "if((vTexture.z&64u)!=0u){uint slot=(vWindow>>20)-1u;"
                                          "sampleColor=texelFetch(uAux0,address+ivec2((slot&31u)*64u,(slot>>5)*256u),0);}"
                                          "else sampleColor=texelFetch(uTex,address,0);uvec4 c=uvec4(round(sampleColor*vec4(31.0,31.0,31.0,1.0)));"
                                          "return c.r|(c.g<<5)|(c.b<<10)|(c.a<<15);}"
                                          "ivec2 hdTextureAddress(ivec2 p,ivec4 region,uint repeatAxes){"
                                          "uvec2 mask=uvec2(vWindow&31u,(vWindow>>5)&31u)*8u;"
                                          "uvec2 offset=uvec2((vWindow>>10)&31u,(vWindow>>15)&31u)*8u;"
                                          "return ivec2(((uvec2(p)&~mask)|(offset&mask))&uvec2(255u));}"
                                          "\n#define VID_PSX_ADDRESS hdTextureAddress\n" VID_PSX_SAMPLING_GLSL HD_ACTOR_SHADOW_FRAGMENT "void main(){if((vTexture.z&4u)==0u&&gl_FrontFacing)discard;vec3 color=vec3(1.0),light=vColor.rgb;"
                                          "if((vTexture.z&8u)!=0u){vec4 image=texelFetch(uTex,ivec2(floor(vUV)),0);"
                                          "if((vTexture.z&16u)!=0u&&((uParams[0].x==1.0&&image.a>=0.5)||(uParams[0].x==2.0&&image.a<0.5)))discard;color=image.rgb;light=vec3(1.0);}"
                                          "else if((vTexture.z&1u)!=0u){uint word;"
                                          "vec4 texel=vidPsxSample(vUV,vTexture.x,vTexture.y,ivec4(0,0,256,256),3u,uint(uParams[0].x),(vTexture.z&128u)!=0u,false,word);"
                                          "if(texel.a==0.0)discard;color=texel.rgb;light=vec3(1.0);"
                                          "if((vTexture.z&2u)==0u)light=vColor.rgb*(255.0/128.0);}"
                                          "outColor=vec4(hdActorShadow(color,light)*uParams[0].z,vColor.a*uParams[0].y);}";

static const char flare_resolve_source[] = "uniform vec4 uDraw[3];void main(){float count=0.0;"
                                           "for(int i=0;i<25;++i){vec2 uv=(uDraw[0].xy+vec2(float(i%5),float(i/5))-1.5)/uDraw[0].zw;"
                                           "if(all(greaterThanEqual(uv,vec2(0.0)))&&all(lessThan(uv,vec2(1.0)))){"
                                           "ivec2 p=ivec2(uDraw[1].xy)+ivec2(uv*uDraw[1].zw);p.y=int(uDraw[2].y)-p.y-1;"
                                           "uvec3 color=uvec3(round(texelFetch(uTex,p,0).rgb*255.0));"
                                           "if(all(greaterThanEqual(color,uvec3(248u))))count+=1.0;}}"
                                           "outColor=vec4(count/255.0,0.0,0.0,1.0);}";

static const char flare_vertex_source[] = "layout(location=0)in vec4 aPos;layout(location=1)in vec2 aUV;"
                                          "layout(location=2)in vec4 aColor;layout(location=4)in float aAlpha;"
                                          "layout(location=5)in uvec4 aTexture;layout(location=6)in uvec2 aRect;"
                                          "uniform vec4 uDraw[8];uniform sampler2D uAux0;out vec2 vUV;out vec4 vColor;"
                                          "out float vDepth;out vec2 vFog;flat out uvec4 vTexture;flat out uint vWindow;out vec3 vShadowPoint;"
                                          "void main(){float count=round(texelFetch(uAux0,ivec2(0),0).r*255.0);vec2 p=aPos.xy;"
                                          "if(aPos.z==1.0)p=uDraw[1].xy+(p-uDraw[1].xy)*count;"
                                          "gl_Position=vec4(p*uDraw[0].xy+aPos.ww*uDraw[0].zw,0.0,aPos.w);"
                                          "if(count<0.5)gl_Position=vec4(2.0,2.0,2.0,1.0);"
                                          "vec3 color=aPos.z>0.0?aColor.rgb:floor(aColor.rgb*count/25.0+0.0001);"
                                          "vColor=vec4(color/255.0,aAlpha);vUV=aUV;vDepth=0.0;vFog=vec2(0.0);vShadowPoint=vec3(0.0);"
                                          "vTexture=aTexture;vWindow=aTexture.w|(aRect.x<<16);}";

enum
{
    HD_ACTOR_SHADOW_SIZE = 1024,
    HD_ACTOR_SHADOW_CASCADES = 2
};

static struct
{
    VID_TARGET *depth;
    VID_TEXTURE *records;
    VID_SHADER *shader;
    uint32 count[CAMERA_COUNT], ready;
} actor_shadows;

static struct
{
    VID_TEXTURE *vram, *source_atlas;
    VID_SHADER *world_shader, *ui_shader, *model_shader, *effect_shader;
    VID_SHADER *flare_resolve_shader, *flare_shader;
    VID_TARGET *world_target;
    VID_MATERIAL *world[HD_PASS_COUNT], *ui[HD_PASS_COUNT], *road_marks;
    uint32 uploaded_version, uploaded;
} render_resources;

enum
{
    HD_SCENE_COUNT = 24,
    HD_VIEW_SCENES = 12
};

_Static_assert(sizeof(scene_state.resources) / sizeof(scene_state.resources[0]) == HD_SCENE_COUNT, "Scene cache follows native owner slots");

typedef struct HD_SCENE_RANGE
{
    uint32 first, count;
} HD_SCENE_RANGE;

typedef struct HD_ROAD_PATCH
{
    uint32 row, quad;
    uint16 vertices[4];
    HD_SCENE_RANGE surface, marks, checker;
} HD_ROAD_PATCH;

typedef struct HD_SCENE_CACHE
{
    VID_GEOMETRY *mesh;
    VID_INDEX *indices;
    uint32 count, ready, decal_first;
    uint32 *topology;
    HD_SCENE_RANGE *high, *low;
    HD_ROAD_PATCH *patches;
    uint32 groups, road_count, patch_count, has_low;
    uint16 road_page, road_cluts[17];
    VECTORF origin;
} HD_SCENE_CACHE;

static HD_SCENE_CACHE scene_cache[HD_SCENE_COUNT];

static struct
{
    uint32 indices[HD_VIEW_SCENES], loaded_ids[HD_VIEW_SCENES], count;
    float focal, far_depth, width, height, offset[2];
    PSX_RECT clip;
    uint32 frame_width, frame_height;
    uint16 road_page, road_cluts[17];
    RACE_CHECKER checker;
    uint32 checker_valid;
} scene_views[CAMERA_COUNT];

static struct
{
    VID_TARGET *target;
    uint32 active_mode, build_mode, scene_world, next_world, views;
    uint32 scene_pending, og_warmup, hold, seeded, failed;
    sint32 drawable_width, drawable_height;
} complete_frame;

enum
{
    HD_SOURCE_PAGES = 256,
    HD_SOURCE_WIDTH = 2048,
    HD_SOURCE_HEIGHT = 2048
};

typedef struct HD_SOURCE_FACE
{
    uint32 flags;
    uint16 page, valid;
    UV uv[4];
} HD_SOURCE_FACE;

static struct
{
    HD_SOURCE_FACE *faces[2];
    uint32 capacity[2];
} scene_sources[HD_SCENE_COUNT];

static struct
{
    uint16 *pixels;
    uint32 ids[HD_SOURCE_PAGES], present[HD_SOURCE_PAGES], used[HD_SOURCE_PAGES];
    uint32 dirty;
} source_pages;

static sint32 hd_source_page_find(uint32 id)
{
    for (uint32 slot = 0; slot < HD_SOURCE_PAGES; ++slot)
    {
        if (source_pages.used[slot] && source_pages.ids[slot] == id)
            return (sint32)slot;
    }
    return -1;
}

static uint32 hd_source_page_pinned(uint32 id)
{
    for (uint32 slot = 0; slot < HD_SCENE_COUNT; ++slot)
    {
        const SCENE_RESOURCE *resource = &scene_state.resources[slot];
        if (!resource->model || resource->loaded_id == UINT32_MAX)
            continue;
        for (uint32 kind = 0; kind < 2; ++kind)
        {
            for (uint32 page = 0; page < 2; ++page)
            {
                if (resource->page_ids[kind][page] == id)
                    return 1;
            }
        }
    }
    for (uint32 slot = 0; slot < 48; ++slot)
    {
        if (resource_page_state.records[slot].resource_id == id)
            return 1;
    }
    return 0;
}

void hd_source_page_capture(uint32 id, const uint32 *pixels, uint32 kind, uint32 lower_half)
{
    XASSERT(id <= UINT16_MAX && pixels && kind <= 1 && lower_half <= 1);
    if (!pixels || id > UINT16_MAX || kind > 1 || lower_half > 1)
        return;
    sint32 found = hd_source_page_find(id);
    if (found < 0)
    {
        for (uint32 slot = 0; slot < HD_SOURCE_PAGES; ++slot)
        {
            if (!source_pages.used[slot] || !hd_source_page_pinned(source_pages.ids[slot]))
            {
                found = (sint32)slot;
                source_pages.ids[slot] = id;
                source_pages.present[slot] = 0;
                source_pages.used[slot] = 1;
                break;
            }
        }
    }
    XASSERT(found >= 0);
    if (found < 0)
        return;
    if (!source_pages.pixels)
    {
        source_pages.pixels = calloc(HD_SOURCE_WIDTH * HD_SOURCE_HEIGHT, sizeof(*source_pages.pixels));
        XASSERT(source_pages.pixels);
    }
    uint32 slot = (uint32)found;
    uint32 base_x = (slot & 31u) * 64u;
    uint32 base_y = (slot >> 5) * 256u + (!kind && lower_half ? 128u : 0u);
    const uint16 *words = (const uint16 *)pixels;
    for (uint32 y = 0; y < 128; ++y)
    {
        for (uint32 x = 0; x < 64; ++x)
        {
            uint32 word = words[y * 64 + x];
            source_pages.pixels[(base_y + y) * HD_SOURCE_WIDTH + base_x + x] = (uint16)((word & 31u) << 11 | (word & 992u) << 1 | (word >> 10 & 31u) << 1 | word >> 15);
        }
    }
    source_pages.present[slot] |= 1u << (!kind && lower_half ? 1 : 0);
    source_pages.dirty = 1;
}

void hd_scene_source_capture(const SCENE_RESOURCE *resource, uint32 kind)
{
    XASSERT(kind < 2);
    uint32 slot = (uint32)(resource - scene_state.resources);
    XASSERT(slot < HD_SCENE_COUNT);
    const SCENE_FACE_PAYLOAD *payload = kind ? &resource->high_faces : &resource->low_faces;
    if (!resource->model || !payload->allocation || scene_sources[slot].faces[kind])
        return;
    /* Capture semantic material inputs before OG replaces source IDs with VRAM placements */
    XASSERT(!(resource->flags & (kind ? 8u : 4u)));
    uint32 groups = resource->model->base_group_count_le + resource->model->road_group_count_le;
    uint32 begin = kind ? 0 : groups;
    uint32 end = kind ? groups : groups + resource->model->road_group_count_le;
    uint32 capacity = 0;
    for (uint32 group = begin; group < end; ++group)
    {
        const SCENE_FACE_GROUP *faces = scene_face_group(&resource->face_groups, group);
        uint32 extent = faces->packet_offset_le + faces->triangle_count_le * sizeof(SCENE_TRIANGLE) + faces->quad_count_le * sizeof(SCENE_QUAD);
        if (extent > capacity)
            capacity = extent;
    }
    capacity = (capacity + 3u) / 4u;
    HD_SOURCE_FACE *captured = calloc(capacity ? capacity : 1, sizeof(*captured));
    XASSERT(captured);
    for (uint32 group = begin; group < end; ++group)
    {
        const SCENE_FACE_GROUP *faces = scene_face_group(&resource->face_groups, group);
        uint32 offset = faces->packet_offset_le;
        for (uint32 quad = 0; quad < 2; ++quad)
        {
            uint32 count = quad ? faces->quad_count_le : faces->triangle_count_le;
            for (uint32 face = 0; face < count; ++face)
            {
                const SCENE_FACE_HEADER *source = scene_face_record(payload, offset, quad);
                captured[offset / 4u] = (HD_SOURCE_FACE){
                    source->flags_le, source->attribute1_le, 1, {source->uv0, source->uv1, quad ? ((const SCENE_QUAD *)source)->uv2 : ((const SCENE_TRIANGLE *)source)->uv2, quad ? ((const SCENE_QUAD *)source)->uv3 : (UV){0}}
                };
                offset += quad ? sizeof(SCENE_QUAD) : sizeof(SCENE_TRIANGLE);
            }
        }
    }
    scene_sources[slot].faces[kind] = captured;
    scene_sources[slot].capacity[kind] = capacity;
}

static void hd_scene_sources_release(uint32 slot)
{
    for (uint32 kind = 0; kind < 2; ++kind)
    {
        free(scene_sources[slot].faces[kind]);
        scene_sources[slot].faces[kind] = NULL;
        scene_sources[slot].capacity[kind] = 0;
    }
}

void hd_scene_low_source_release(const SCENE_RESOURCE *resource)
{
    uint32 slot = (uint32)(resource - scene_state.resources);
    XASSERT(slot < HD_SCENE_COUNT);
    free(scene_sources[slot].faces[0]);
    scene_sources[slot].faces[0] = NULL;
    scene_sources[slot].capacity[0] = 0;
}

static uint32 hd_scene_source_id(const SCENE_RESOURCE *resource, uint32 kind, uint32 source)
{
    uint32 first = resource->page_ids[kind][0], second = resource->page_ids[kind][1];
    if (source == first || source == second)
        return source;
    /* Match the original descending-ID material fallback, including absent second pages */
    return (sint32)first > (sint32)second ? first : second;
}

static uint32 hd_source_pages_ready(void)
{
    for (uint32 player = 0; player < complete_frame.views; ++player)
    {
        for (uint32 entry = 0; entry < scene_views[player].count; ++entry)
        {
            uint32 slot = scene_views[player].indices[entry];
            if (slot == UINT32_MAX)
                continue;
            const SCENE_RESOURCE *resource = &scene_state.resources[slot];
            if (!resource->model || !(resource->flags & 8u))
                continue;
            for (uint32 kind = 0; kind < 2; ++kind)
            {
                if (!kind && !resource->low_faces.allocation)
                    continue;
                const HD_SOURCE_FACE *faces = scene_sources[slot].faces[kind];
                if (!faces)
                    return 0;
                for (uint32 face = 0; face < scene_sources[slot].capacity[kind]; ++face)
                {
                    if (!faces[face].valid || (faces[face].page >> 10 & 31u) == 30u)
                        continue;
                    uint32 id = hd_scene_source_id(resource, kind, faces[face].page);
                    sint32 page = hd_source_page_find(id);
                    uint32 required = kind ? 1u : 3u;
                    if (page < 0 || (source_pages.present[page] & required) != required)
                        return 0;
                }
            }
        }
    }
    return 1;
}

void hd_scene_invalidate(const SCENE_RESOURCE *resource)
{
    uintptr offset = (uintptr)resource - (uintptr)scene_state.resources;
    XASSERT(offset < sizeof(scene_state.resources) && offset % sizeof(*resource) == 0);
    uint32 slot = (uint32)(offset / sizeof(*resource));
    vid_mesh_free(scene_cache[slot].mesh);
    vid_index_free(scene_cache[slot].indices);
    free(scene_cache[slot].topology);
    free(scene_cache[slot].high);
    free(scene_cache[slot].low);
    free(scene_cache[slot].patches);
    scene_cache[slot] = (HD_SCENE_CACHE){0};
}

void hd_scene_invalidate_all(void)
{
    for (uint32 slot = 0; slot < HD_SCENE_COUNT; ++slot)
    {
        hd_scene_invalidate(&scene_state.resources[slot]);
    }
}

void hd_scene_reset(void)
{
    hd_scene_invalidate_all();
    for (uint32 slot = 0; slot < HD_SCENE_COUNT; ++slot)
    {
        hd_scene_sources_release(slot);
    }
    memset(source_pages.used, 0, sizeof(source_pages.used));
    memset(source_pages.present, 0, sizeof(source_pages.present));
    free(source_pages.pixels);
    source_pages.pixels = NULL;
    source_pages.dirty = 1;
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        scene_views[player].count = 0;
    }
}

void hd_scene_retire(const SCENE_RESOURCE *resource)
{
    uintptr offset = (uintptr)resource - (uintptr)scene_state.resources;
    hd_scene_invalidate(resource);
    uint32 slot = (uint32)(offset / sizeof(*resource));
    hd_scene_sources_release(slot);
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        for (uint32 entry = 0; entry < scene_views[player].count; ++entry)
        {
            if (scene_views[player].indices[entry] == slot)
                scene_views[player].indices[entry] = UINT32_MAX;
        }
    }
}

static void hd_resources_init(void)
{
    uint32 pass, ui;
    if (render_resources.vram)
        return;
    render_resources.source_atlas = vid_tex_create_fmt(HD_SOURCE_WIDTH, HD_SOURCE_HEIGHT, VID_RGBA5551);
    source_pages.dirty = 1;
    actor_shadows.depth = vid_target_create_depth_array(HD_ACTOR_SHADOW_SIZE, HD_ACTOR_SHADOW_CASCADES * CAMERA_COUNT);
    actor_shadows.records = vid_tex_create_fmt(4, HD_ACTOR_SHADOW_CASCADES * CAMERA_COUNT, VID_RGBA32F);
    XASSERT(actor_shadows.depth && actor_shadows.records);
    render_resources.vram = vid_tex_create_fmt(GPU_VRAM_WIDTH, GPU_VRAM_HEIGHT, VID_RGBA5551);
    render_resources.world_shader = vid_shader_create(world_vertex_source, psx_fragment_source);
    render_resources.ui_shader = vid_shader_create(ui_vertex_source, psx_fragment_source);
    render_resources.model_shader = vid_shader_create(model_vertex_source, psx_fragment_source);
    render_resources.flare_resolve_shader = vid_shader_create(hd_flares_vertex_shader(), flare_resolve_source);
    render_resources.flare_shader = vid_shader_create(flare_vertex_source, psx_fragment_source);
    render_resources.world_target = vid_target_create_masked();
    XASSERT(render_resources.flare_resolve_shader && render_resources.flare_shader && render_resources.world_target);
    render_resources.effect_shader = vid_shader_create(effect_vertex_source, psx_fragment_source);
    XASSERT(render_resources.vram && render_resources.world_shader && render_resources.ui_shader && render_resources.model_shader);
    for (ui = 0; ui < 2; ++ui)
    {
        for (pass = 0; pass < HD_PASS_COUNT; ++pass)
        {
            VID_MATERIAL *material = vid_mat_create();
            VID_MATERIAL_DATA *data = vid_mat_data(material);
            XASSERT(material && data);
            data->texture = render_resources.vram;
            if (!ui)
            {
                data->aux[0] = render_resources.source_atlas;
                data->aux[1] = vid_target_texture(actor_shadows.depth);
                data->aux[2] = actor_shadows.records;
                data->params[3] = 1;
            }
            data->shader = ui ? render_resources.ui_shader : render_resources.world_shader;
            data->depth_test = !ui;
            data->depth_write = !ui && (pass < HD_PASS_HALF || pass == HD_PASS_STP_OPAQUE);
            data->filter = VID_FILTER_NEAREST;
            data->params[0] = pass == HD_PASS_CUTOUT ? 1.0f : (pass >= HD_PASS_HALF ? 2.0f : 0.0f);
            data->params[1] = pass == HD_PASS_HALF ? 0.5f : 1.0f;
            data->params[2] = pass == HD_PASS_QUARTER ? 0.25f : 1.0f;
            data->blend = pass == HD_PASS_HALF ? VID_BLEND_ALPHA : (pass == HD_PASS_SUBTRACT ? VID_BLEND_SUBTRACT : (pass == HD_PASS_ADD || pass == HD_PASS_QUARTER ? VID_BLEND_ADD : VID_BLEND_NONE));
            vid_mat_commit(material);
            if (ui)
                render_resources.ui[pass] = material;
            else
                render_resources.world[pass] = material;
        }
    }
    render_resources.road_marks = vid_mat_create();
    XASSERT(render_resources.road_marks);
    VID_MATERIAL_DATA *marks = vid_mat_data(render_resources.road_marks);
    *marks = *vid_mat_read(render_resources.world[HD_PASS_OPAQUE]);
    marks->depth_write = 0;
    marks->depth_bias_slope = -1.0f;
    marks->depth_bias_units = -1.0f;
    vid_mat_commit(render_resources.road_marks);
}

static void hd_vram_copy(uint16 *pixels)
{
    uint32 index;
    XASSERT(pixels);
    for (index = 0; index < GPU_VRAM_WIDTH * GPU_VRAM_HEIGHT; ++index)
    {
        uint32 word = VRAM[index];
        pixels[index] = (uint16)((word & 31u) << 11 | (word & 992u) << 1 | (word >> 10 & 31u) << 1 | word >> 15);
    }
}

static void hd_source_pages_update(void)
{
    if (!source_pages.dirty || !source_pages.pixels)
        return;
    memcpy(vid_tex_data(render_resources.source_atlas), source_pages.pixels, HD_SOURCE_WIDTH * HD_SOURCE_HEIGHT * sizeof(*source_pages.pixels));
    vid_tex_commit(render_resources.source_atlas);
    source_pages.dirty = 0;
}

static void hd_vram_update(void)
{
    uint32 version = gpu_vram_version();
    if (render_resources.uploaded && render_resources.uploaded_version == version)
        return;
    hd_vram_copy((uint16 *)vid_tex_data(render_resources.vram));
    vid_tex_commit(render_resources.vram);
    render_resources.uploaded_version = version;
    render_resources.uploaded = 1;
}

static void hd_resources_free(void)
{
    uint32 pass;
    vid_cancel();
    hd_scene_invalidate_all();
    for (pass = 0; pass < HD_PASS_COUNT; ++pass)
    {
        vid_mat_free(render_resources.world[pass]);
        vid_mat_free(render_resources.ui[pass]);
        render_resources.world[pass] = render_resources.ui[pass] = NULL;
    }
    vid_mat_free(render_resources.road_marks);
    render_resources.road_marks = NULL;
    vid_target_free(actor_shadows.depth);
    vid_tex_free(actor_shadows.records);
    vid_shader_free(actor_shadows.shader);
    actor_shadows.depth = NULL;
    actor_shadows.records = NULL;
    actor_shadows.shader = NULL;
    actor_shadows.ready = 0;
    memset(actor_shadows.count, 0, sizeof(actor_shadows.count));
    vid_target_free(render_resources.world_target);
    render_resources.world_target = NULL;
    vid_shader_free(render_resources.flare_resolve_shader);
    vid_shader_free(render_resources.flare_shader);
    render_resources.flare_resolve_shader = render_resources.flare_shader = NULL;
    vid_shader_free(render_resources.effect_shader);
    render_resources.effect_shader = NULL;
    vid_shader_free(render_resources.model_shader);
    render_resources.model_shader = NULL;
    vid_shader_free(render_resources.world_shader);
    vid_shader_free(render_resources.ui_shader);
    vid_tex_free(render_resources.source_atlas);
    render_resources.source_atlas = NULL;
    vid_tex_free(render_resources.vram);
    render_resources.world_shader = render_resources.ui_shader = NULL;
    render_resources.vram = NULL;
    render_resources.uploaded = 0;
}

typedef struct HD_UI_IMAGE
{
    VID_TEXTURE *texture;
    VID_MATERIAL *materials[4][HD_PASS_COUNT];
    uint32 revision, vram;
} HD_UI_IMAGE;

typedef struct HD_UI_PRIMITIVE
{
    GpuDrawPrimitive draw;
    uint32 image, first, count;
    float width, height, offset_x;
    HD_UI_ANCHOR anchor;
    PSX_RECT view;
} HD_UI_PRIMITIVE;

static struct
{
    HD_UI_PRIMITIVE *primitives;
    HD_UI_IMAGE *images;
    HD_UI_IMAGE colors;
    uint32 count, capacity, image_count, image_capacity;
    uint32 capturing, observing, dirty, vertices;
    sint32 page_x, page_y;
    float width, height;
    VID_GEOMETRY *mesh;
} ui_frame;

typedef struct HD_UI_REGION
{
    uintptr first, last;
    HD_UI_ANCHOR anchor;
    PSX_RECT view;
    float offset_x;
} HD_UI_REGION;

static HD_UI_REGION *ui_regions;
static uint32 ui_region_count, ui_region_capacity;

void hd_ui_hud_region(const void *packet, size_t bytes, HD_UI_ANCHOR anchor, uint32 player)
{
    if (!ui_frame.capturing || !bytes)
        return;
    XASSERT(packet && bytes <= UINTPTR_MAX - (uintptr)packet && player < CAMERA_COUNT && anchor > HD_UI_MENU && anchor <= HD_UI_CANVAS_STRETCH);
    if (ui_region_count == ui_region_capacity)
    {
        uint32 capacity = ui_region_capacity ? ui_region_capacity * 2 : 32;
        XASSERT(capacity > ui_region_capacity && capacity <= SIZE_MAX / sizeof(*ui_regions));
        HD_UI_REGION *regions = realloc(ui_regions, (size_t)capacity * sizeof(*regions));
        XASSERT(regions);
        ui_regions = regions;
        ui_region_capacity = capacity;
    }
    PSX_RECT view = {0, 0, (sint16)render_context.width, (sint16)render_context.height};
    if (cur_session->player_count == 2 && anchor != HD_UI_FRAME_STRETCH)
        view = render_context.active_view->clip[player];
    if (anchor >= HD_UI_CANVAS_LEFT)
    {
        view.x = 0;
        view.w = (sint16)render_context.width;
        anchor = anchor == HD_UI_CANVAS_LEFT ? HD_UI_LEFT : (anchor == HD_UI_CANVAS_RIGHT ? HD_UI_RIGHT : HD_UI_STRETCH);
    }
    ui_regions[ui_region_count++] = (HD_UI_REGION){(uintptr)packet, (uintptr)packet + bytes, anchor, view};
}

void hd_ui_hud_span(const void *first, const void *last, HD_UI_ANCHOR anchor, uint32 player)
{
    uintptr begin = (uintptr)first, end = (uintptr)last;
    if (!ui_frame.capturing || begin == end)
        return;
    if (end >= begin)
        hd_ui_hud_region(first, end - begin, anchor, player);
    else
    {
        uintptr storage = (uintptr)cur_render_context->packet_storage;
        uint32 bytes = cur_render_context->packet_bytes;
        XASSERT(begin >= storage && begin - storage <= bytes && end >= storage && end - storage <= bytes);
        hd_ui_hud_region(first, storage + bytes - begin, anchor, player);
        hd_ui_hud_region((const void *)storage, end - storage, anchor, player);
    }
}

void hd_ui_hud_centered_span(const void *first, const void *last, float center_x, uint32 player)
{
    uint32 begin = ui_region_count;
    hd_ui_hud_span(first, last, HD_UI_CENTER, player);
    for (uint32 region = begin; region < ui_region_count; ++region)
    {
        HD_UI_REGION *layout = &ui_regions[region];
        layout->offset_x = layout->view.x + layout->view.w * 0.5f - center_x;
    }
}

static void hd_ui_image_free(HD_UI_IMAGE *image)
{
    uint32 mask, pass;
    for (mask = 0; mask < 4; ++mask)
    {
        for (pass = 0; pass < HD_PASS_COUNT; ++pass)
        {
            vid_mat_free(image->materials[mask][pass]);
        }
    }
    vid_tex_free(image->texture);
    *image = (HD_UI_IMAGE){0};
}

static void hd_ui_free(void)
{
    uint32 image;
    if (ui_frame.observing)
        gpu_set_draw_observer(NULL, NULL);
    for (image = 0; image < ui_frame.image_count; ++image)
    {
        hd_ui_image_free(&ui_frame.images[image]);
    }
    hd_ui_image_free(&ui_frame.colors);
    vid_mesh_free(ui_frame.mesh);
    free(ui_frame.primitives);
    free(ui_frame.images);
    free(ui_regions);
    ui_regions = NULL;
    ui_region_count = ui_region_capacity = 0;
    ui_frame.primitives = NULL;
    ui_frame.images = NULL;
    ui_frame.mesh = NULL;
    ui_frame.count = ui_frame.capacity = ui_frame.image_count = ui_frame.image_capacity = 0;
    ui_frame.capturing = ui_frame.observing = ui_frame.dirty = ui_frame.vertices = 0;
}

void hd_ui_capture_begin(void)
{
    HD_UI_IMAGE retained = {0};
    uint32 image, revision = gpu_vram_version();
    XASSERT(!ui_frame.capturing && !ui_frame.observing);
    for (image = 0; image < ui_frame.image_count; ++image)
    {
        HD_UI_IMAGE *source = &ui_frame.images[image];
        if (source->vram && source->revision == revision)
        {
            retained = *source;
            *source = (HD_UI_IMAGE){0};
        }
        hd_ui_image_free(source);
    }
    ui_frame.image_count = 0;
    if (retained.texture)
    {
        ui_frame.images[0] = retained;
        ui_frame.image_count = 1;
    }
    ui_frame.count = 0;
    ui_region_count = 0;
    ui_frame.dirty = ui_frame.capturing = 1;
}

static uint32 hd_ui_image_create(uint32 width, uint32 height, uint32 format)
{
    uint32 image = ui_frame.image_count;
    if (image == ui_frame.image_capacity)
    {
        uint32 capacity = ui_frame.image_capacity ? ui_frame.image_capacity * 2 : 8;
        HD_UI_IMAGE *storage;
        XASSERT(capacity > ui_frame.image_capacity && capacity <= SIZE_MAX / sizeof(*storage));
        storage = (HD_UI_IMAGE *)realloc(ui_frame.images, (size_t)capacity * sizeof(*storage));
        XASSERT(storage);
        ui_frame.images = storage;
        ui_frame.image_capacity = capacity;
    }
    ui_frame.images[image] = (HD_UI_IMAGE){0};
    ui_frame.images[image].texture = vid_tex_create_fmt(width, height, format);
    XASSERT(ui_frame.images[image].texture);
    ++ui_frame.image_count;
    return image;
}

static uint32 hd_ui_vram_image(void)
{
    uint32 image, revision = gpu_vram_version();
    for (image = 0; image < ui_frame.image_count; ++image)
    {
        if (ui_frame.images[image].vram && ui_frame.images[image].revision == revision)
            return image;
    }
    image = hd_ui_image_create(GPU_VRAM_WIDTH, GPU_VRAM_HEIGHT, VID_RGBA5551);
    hd_vram_copy((uint16 *)vid_tex_data(ui_frame.images[image].texture));
    vid_tex_commit(ui_frame.images[image].texture);
    vid_tex_static(ui_frame.images[image].texture);
    ui_frame.images[image].vram = 1;
    ui_frame.images[image].revision = revision;
    return image;
}

static void hd_ui_record(const GpuDrawPrimitive *draw, uint32 image, float width, float height)
{
    HD_UI_PRIMITIVE *primitive;
    if (ui_frame.count == ui_frame.capacity)
    {
        uint32 capacity = ui_frame.capacity ? ui_frame.capacity * 2 : 256;
        HD_UI_PRIMITIVE *storage;
        XASSERT(capacity > ui_frame.capacity && capacity <= SIZE_MAX / sizeof(*storage));
        storage = (HD_UI_PRIMITIVE *)realloc(ui_frame.primitives, (size_t)capacity * sizeof(*storage));
        XASSERT(storage);
        ui_frame.primitives = storage;
        ui_frame.capacity = capacity;
    }
    primitive = &ui_frame.primitives[ui_frame.count++];
    *primitive = (HD_UI_PRIMITIVE){.draw = *draw, .image = image, .width = width, .height = height};
}

static struct
{
    GpuRenderList **lists;
    GpuRenderList *collecting;
    uint32 count, capacity, capturing, valid, ui_active;
    uint64 step;
    const uint32 *ui_first;
    uint8 pages[128], textures[GPU_VRAM_WIDTH / GPU_RENDER_TEXTURE_BLOCK * GPU_VRAM_HEIGHT / GPU_RENDER_TEXTURE_BLOCK];
    PSX_RECT page;
} pause_frame;

static uint64 model_step;

static void hd_pause_preserve(const GpuDrawPrimitive *draw)
{
    if (!pause_frame.collecting || !(draw->flags & GPU_DRAW_TEXTURE))
        return;
    uint32 depth = draw->page >> 7 & 3u;
    uint32 left = (draw->page & 15u) * 64u;
    uint32 top = (draw->page & 16u) * 16u;
    uint32 width = depth == 0 ? 64 : depth == 1 ? 128 : 256;
    uint32 page = (draw->page & 31u) | depth << 5;
    if (!pause_frame.pages[page])
    {
        pause_frame.pages[page] = 1;
        for (uint32 y = 0; y < 256; y += GPU_RENDER_TEXTURE_BLOCK)
        {
            for (uint32 x = 0; x < width; x += GPU_RENDER_TEXTURE_BLOCK)
            {
                uint32 block_x = ((left + x) % GPU_VRAM_WIDTH) / GPU_RENDER_TEXTURE_BLOCK;
                uint32 block_y = ((top + y) % GPU_VRAM_HEIGHT) / GPU_RENDER_TEXTURE_BLOCK;
                pause_frame.textures[block_y * (GPU_VRAM_WIDTH / GPU_RENDER_TEXTURE_BLOCK) + block_x] = 1;
            }
        }
    }
    if (depth < 2)
    {
        left = (draw->clut & 63u) * 16u;
        top = draw->clut >> 6 & 511u;
        for (uint32 x = 0; x < (depth ? 256u : 16u); x += GPU_RENDER_TEXTURE_BLOCK)
        {
            uint32 block_x = ((left + x) % GPU_VRAM_WIDTH) / GPU_RENDER_TEXTURE_BLOCK;
            uint32 block_y = top / GPU_RENDER_TEXTURE_BLOCK;
            pause_frame.textures[block_y * (GPU_VRAM_WIDTH / GPU_RENDER_TEXTURE_BLOCK) + block_x] = 1;
        }
    }
}

static void hd_ui_observe_primitive(void *context, const GpuDrawPrimitive *source)
{
    GpuDrawPrimitive draw;
    uint32 vertex, image;
    if (!source)
        return;
    XASSERT(source->count >= 2 && source->count <= 4);
    draw = *source;
    for (vertex = 0; vertex < draw.count; ++vertex)
    {
        draw.vertex[vertex].x -= ui_frame.page_x;
        draw.vertex[vertex].y -= ui_frame.page_y;
    }
    draw.clip[0] -= ui_frame.page_x;
    draw.clip[2] -= ui_frame.page_x;
    draw.clip[1] -= ui_frame.page_y;
    draw.clip[3] -= ui_frame.page_y;
    image = draw.flags & GPU_DRAW_TEXTURE ? hd_ui_vram_image() : UINT32_MAX;
    hd_ui_record(&draw, image, ui_frame.width, ui_frame.height);
    uintptr packet = (uintptr)gpu_draw_observer_source(NULL);
    for (uint32 region = ui_region_count; region > 0; --region)
    {
        const HD_UI_REGION *layout = &ui_regions[region - 1];
        if (packet >= layout->first && packet < layout->last)
        {
            HD_UI_PRIMITIVE *primitive = &ui_frame.primitives[ui_frame.count - 1];
            primitive->anchor = layout->anchor;
            primitive->view = layout->view;
            primitive->offset_x = layout->offset_x;
            break;
        }
    }
}

static void hd_pause_observe_primitive(void *context, const GpuDrawPrimitive *draw)
{
    hd_pause_preserve(draw);
    if (pause_frame.ui_active)
        hd_ui_observe_primitive(context, draw);
}

static void hd_pause_seal(void)
{
    GpuRenderList *list = pause_frame.collecting;
    sint32 sealed = gpu_render_list_end(list);
    pause_frame.collecting = NULL;
    XASSERT(sealed);
    if (!sealed)
    {
        pause_frame.valid = 0;
        return;
    }
    /* Seal before retaining texture blocks; no upload occurs inside this OT */
    for (uint32 block = 0; block < sizeof(pause_frame.textures); ++block)
    {
        if (pause_frame.textures[block])
        {
            uint32 x = block % (GPU_VRAM_WIDTH / GPU_RENDER_TEXTURE_BLOCK) * GPU_RENDER_TEXTURE_BLOCK;
            uint32 y = block / (GPU_VRAM_WIDTH / GPU_RENDER_TEXTURE_BLOCK) * GPU_RENDER_TEXTURE_BLOCK;
            sint32 retained = gpu_render_list_preserve_texture(list, x, y);
            XASSERT(retained);
            if (!retained)
                pause_frame.valid = 0;
        }
    }
}

static void hd_pause_observe_tag(void *context, const uint32 *tag)
{
    if (tag == pause_frame.ui_first)
        pause_frame.ui_active = 1;
    if (pause_frame.collecting && tag == &render_context.fixed_packets->barrier_copy.tag)
    {
        /* The native fence still executes once, outside the retained drawing list */
        hd_pause_seal();
    }
}

void hd_pause_capture_begin(void)
{
    XASSERT(!pause_frame.collecting && !pause_frame.capturing);
    pause_frame.count = pause_frame.valid = 0;
    pause_frame.ui_first = NULL;
    pause_frame.capturing = cur_session->mode == 3 || cur_session->mode == 4;
    pause_frame.valid = pause_frame.capturing;
}

void hd_og_submit(uint32 *ordering)
{
    if (!pause_frame.capturing)
    {
        DrawOTag(ordering);
        return;
    }
    uint32 slot = pause_frame.count++;
    if (slot == pause_frame.capacity)
    {
        uint32 capacity = pause_frame.capacity ? pause_frame.capacity * 2 : 8;
        XASSERT(capacity > pause_frame.capacity && capacity <= SIZE_MAX / sizeof(*pause_frame.lists));
        GpuRenderList **lists = (GpuRenderList **)realloc(pause_frame.lists, (size_t)capacity * sizeof(*lists));
        XASSERT(lists);
        memset(lists + pause_frame.capacity, 0, (size_t)(capacity - pause_frame.capacity) * sizeof(*lists));
        pause_frame.lists = lists;
        pause_frame.capacity = capacity;
    }
    if (!pause_frame.lists[slot])
        pause_frame.lists[slot] = gpu_render_list_create();
    XASSERT(pause_frame.lists[slot]);
    GpuRasterState raster;
    DRAWENV environment = {0};
    gpu_export_raster(&raster);
    environment.clip = (PSX_RECT){(sint16)raster.area[0], (sint16)raster.area[1], (sint16)(raster.area[2] - raster.area[0] + 1), (sint16)(raster.area[3] - raster.area[1] + 1)};
    environment.ofs[0] = (sint16)raster.offset[0];
    environment.ofs[1] = (sint16)raster.offset[1];
    environment.tpage = (uint16)raster.draw_mode;
    environment.dtd = (uint8)(raster.draw_flags >> 9 & 1u);
    environment.dfe = (uint8)(raster.draw_flags >> 10 & 1u);
    environment.tw = (PSX_RECT){(sint16)((raster.texture_window >> 10 & 31u) * 8), (sint16)((raster.texture_window >> 15 & 31u) * 8), (sint16)(-(sint32)(raster.texture_window & 31u) * 8), (sint16)(-(sint32)(raster.texture_window >> 5 & 31u) * 8)};
    sint32 begun = gpu_render_list_begin(pause_frame.lists[slot], &environment);
    XASSERT(begun);
    if (!begun)
        pause_frame.valid = 0;
    pause_frame.collecting = begun ? pause_frame.lists[slot] : NULL;
    pause_frame.ui_active = 0;
    memset(pause_frame.pages, 0, sizeof(pause_frame.pages));
    memset(pause_frame.textures, 0, sizeof(pause_frame.textures));
    gpu_set_draw_observer(hd_pause_observe_primitive, NULL);
    gpu_set_linked_tag_observer(hd_pause_observe_tag, NULL);
    DrawOTag(ordering);
    if (pause_frame.collecting)
    {
        hd_pause_seal();
    }
    gpu_set_linked_tag_observer(NULL, NULL);
    gpu_set_draw_observer(NULL, NULL);
}

void hd_pause_capture_end(void)
{
    XASSERT(!pause_frame.collecting);
    if (pause_frame.capturing)
    {
        XASSERT(pause_frame.valid && pause_frame.count);
        if (!pause_frame.valid || !pause_frame.count)
            complete_frame.failed = 1;
        pause_frame.page = render_context.active_draw->clip;
        pause_frame.step = model_step;
    }
    pause_frame.capturing = 0;
}

static uint32 hd_pause_ready(void)
{
    return !pause_frame.capturing && pause_frame.valid && pause_frame.count && (cur_session->mode == 3 || cur_session->mode == 4);
}

static sint32 hd_pause_og_redraw(void)
{
    for (uint32 slot = 0; slot < pause_frame.count; ++slot)
    {
        if (!gpu_render_list_replay(pause_frame.lists[slot]))
            return 0;
    }
    DISPENV display;
    if (!gpu_get_display_env(&display))
        return 0;
    DISPENV rendered = display;
    rendered.disp.x = pause_frame.page.x;
    rendered.disp.y = pause_frame.page.y;
    PutDispEnv(&rendered);
    hd_og_capture();
    PutDispEnv(&display);
    return hd_og_present();
}

static void hd_pause_free(void)
{
    for (uint32 slot = 0; slot < pause_frame.capacity; ++slot)
    {
        gpu_render_list_free(pause_frame.lists[slot]);
    }
    free(pause_frame.lists);
    memset(&pause_frame, 0, sizeof(pause_frame));
}

void hd_ui_observe(const uint32 *first_tag)
{
    DRAWENV draw;
    if (!ui_frame.capturing)
        return;
    GetDrawEnv(&draw);
    ui_frame.page_x = draw.clip.x;
    ui_frame.page_y = draw.clip.y;
    ui_frame.width = (float)render_context.width;
    ui_frame.height = (float)render_context.height;
    gpu_set_draw_observer(hd_ui_observe_primitive, NULL);
    gpu_set_draw_observer_section(first_tag, NULL);
    pause_frame.ui_first = first_tag;
    ui_frame.observing = 1;
}

void hd_ui_capture_end(void)
{
    if (ui_frame.observing)
        gpu_set_draw_observer(NULL, NULL);
    ui_frame.observing = ui_frame.capturing = 0;
}

static void hd_ui_image_quad(uint32 image, uint32 width, uint32 height, sint32 x, sint32 y)
{
    GpuDrawPrimitive draw = {0};
    uint32 corner;
    XASSERT(width <= INT32_MAX && height <= INT32_MAX && x <= INT32_MAX - (sint32)width && y <= INT32_MAX - (sint32)height);
    draw.count = 4;
    draw.flags = GPU_DRAW_RAW | GPU_DRAW_TEXTURE;
    draw.clip[2] = (sint32)render_context.width;
    draw.clip[3] = (sint32)render_context.height;
    for (corner = 0; corner < 4; ++corner)
    {
        uint32 right = corner & 1u, bottom = corner >> 1;
        draw.vertex[corner] = (GpuDrawVertex){x + (sint32)(right * width), y + (sint32)(bottom * height), (sint32)(right * width), (sint32)(bottom * height), 0xFFFFFF};
    }
    hd_ui_record(&draw, image, (float)render_context.width, (float)render_context.height);
}

void hd_ui_image_vram(const PSX_RECT *source, uint32 pixel_bytes, uint32 width, uint32 height, sint32 x, sint32 y)
{
    uint32 image, row, column;
    uint8 *pixels;
    if (!ui_frame.capturing)
        return;
    XASSERT(source && width && height && (pixel_bytes == 2 || pixel_bytes == 3));
    XASSERT(source->x >= 0 && source->y >= 0 && source->w > 0 && source->h > 0);
    XASSERT(source->x + source->w <= GPU_VRAM_WIDTH && source->y + source->h <= GPU_VRAM_HEIGHT);
    XASSERT((uint64)width * pixel_bytes <= (uint32)source->w * 2u && height <= (uint32)source->h);
    image = hd_ui_image_create(width, height, VID_RGBA8);
    pixels = vid_tex_data(ui_frame.images[image].texture);
    for (row = 0; row < height; ++row)
    {
        const uint8 *input = (const uint8 *)(VRAM + ((uint32)source->y + row) * GPU_VRAM_WIDTH + source->x);
        for (column = 0; column < width; ++column)
        {
            uint8 *output = pixels + ((size_t)row * width + column) * 4;
            if (pixel_bytes == 2)
            {
                uint32 word = ((const uint16 *)input)[column];
                output[0] = (uint8)((word & 31u) << 3 | (word & 31u) >> 2);
                output[1] = (uint8)((word >> 5 & 31u) << 3 | (word >> 5 & 31u) >> 2);
                output[2] = (uint8)((word >> 10 & 31u) << 3 | (word >> 10 & 31u) >> 2);
            }
            else
            {
                output[0] = input[column * 3];
                output[1] = input[column * 3 + 1];
                output[2] = input[column * 3 + 2];
            }
            output[3] = 255;
        }
    }
    vid_tex_commit(ui_frame.images[image].texture);
    vid_tex_static(ui_frame.images[image].texture);
    hd_ui_image_quad(image, width, height, x, y);
}

void hd_ui_image_rgb(const uint8 *source, uint32 bytes, uint32 width, uint32 height, sint32 x, sint32 y)
{
    uint32 image;
    uint64 pixel;
    uint8 *pixels;
    if (!ui_frame.capturing)
        return;
    XASSERT(source && width && height && (uint64)width * height * 3 <= bytes && (uint64)width * height <= SIZE_MAX / 4);
    image = hd_ui_image_create(width, height, VID_RGBA8);
    pixels = vid_tex_data(ui_frame.images[image].texture);
    for (pixel = 0; pixel < (uint64)width * height; ++pixel)
    {
        pixels[pixel * 4] = source[pixel * 3];
        pixels[pixel * 4 + 1] = source[pixel * 3 + 1];
        pixels[pixel * 4 + 2] = source[pixel * 3 + 2];
        pixels[pixel * 4 + 3] = 255;
    }
    vid_tex_commit(ui_frame.images[image].texture);
    vid_tex_static(ui_frame.images[image].texture);
    hd_ui_image_quad(image, width, height, x, y);
}

static VID_VERTEX2D hd_ui_vertex(const HD_UI_PRIMITIVE *primitive, uint32 corner)
{
    const GpuDrawPrimitive *draw = &primitive->draw;
    const GpuDrawVertex *source = &draw->vertex[corner];
    VID_VERTEX2D vertex = {0};
    vertex.pos[0] = (float)source->x + primitive->offset_x;
    vertex.pos[1] = (float)source->y;
    vertex.pos[3] = 1.0f;
    vertex.uv[0] = (float)source->u;
    vertex.uv[1] = (float)source->v;
    vertex.alpha = 1.0f;
    /* The shared observer reports expanded RGB, unlike file-face RGBC words */
    vertex.color[0] = (uint8)(source->rgb >> 16);
    vertex.color[1] = (uint8)(source->rgb >> 8);
    vertex.color[2] = (uint8)source->rgb;
    vertex.color[3] = 255;
    vertex.tex[0] = draw->page;
    vertex.tex[1] = draw->clut;
    vertex.tex[2] = (uint16)(4u | (draw->flags & GPU_DRAW_TEXTURE ? 1u : 0u) | (draw->flags & GPU_DRAW_RAW ? 2u : 0u));
    if (primitive->image != UINT32_MAX && !ui_frame.images[primitive->image].vram)
        vertex.tex[2] |= 8u;
    vertex.tex[3] = (uint16)draw->texture_window;
    vertex.rect[0] = (uint16)(draw->texture_window >> 16);
    return vertex;
}

static void hd_ui_mesh_update(void)
{
    static const uint32 quad_indices[6] = {0, 1, 2, 1, 3, 2};
    uint32 primitive_index, cursor = 0;
    uint64 vertices = 0;
    VID_VERTEX2D *vertices_out;
    if (!ui_frame.dirty)
        return;
    for (primitive_index = 0; primitive_index < ui_frame.count; ++primitive_index)
    {
        vertices += ui_frame.primitives[primitive_index].draw.count == 3 ? 3 : 6;
    }
    XASSERT(vertices <= UINT32_MAX && vertices <= SIZE_MAX / sizeof(*vertices_out));
    if (vertices > ui_frame.vertices)
    {
        vid_mesh_free(ui_frame.mesh);
        ui_frame.mesh = vid_mesh_create_2d((uint32)vertices);
        ui_frame.vertices = (uint32)vertices;
        XASSERT(ui_frame.mesh);
    }
    if (!vertices)
    {
        ui_frame.dirty = 0;
        return;
    }
    vertices_out = vid_mesh_data_2d(ui_frame.mesh);
    for (primitive_index = 0; primitive_index < ui_frame.count; ++primitive_index)
    {
        HD_UI_PRIMITIVE *primitive = &ui_frame.primitives[primitive_index];
        VID_VERTEX2D corners[4];
        uint32 corner, vertex;
        for (corner = 0; corner < primitive->draw.count; ++corner)
        {
            corners[corner] = hd_ui_vertex(primitive, corner);
        }
        if (primitive->draw.count == 2)
        {
            float delta_x = corners[1].pos[0] - corners[0].pos[0];
            float delta_y = corners[1].pos[1] - corners[0].pos[1];
            float length = sqrtf(delta_x * delta_x + delta_y * delta_y);
            float direction_x = length > 0.0f ? delta_x / length : 1.0f;
            float direction_y = length > 0.0f ? delta_y / length : 0.0f;
            float start_cap = primitive->draw.flags & GPU_DRAW_JOINED ? 0.5f : -0.5f;
            VID_VERTEX2D start = corners[0], end = corners[1];
            for (corner = 0; corner < 4; ++corner)
            {
                uint32 at_end = corner & 1u;
                float cap = at_end ? 0.5f : start_cap;
                float side = corner & 2u ? 0.5f : -0.5f;
                corners[corner] = at_end ? end : start;
                corners[corner].pos[0] += 0.5f + direction_x * cap - direction_y * side;
                corners[corner].pos[1] += 0.5f + direction_y * cap + direction_x * side;
            }
        }
        primitive->first = cursor;
        primitive->count = primitive->draw.count == 3 ? 3 : 6;
        for (vertex = 0; vertex < primitive->count; ++vertex)
        {
            vertices_out[cursor++] = corners[primitive->count == 3 ? vertex : quad_indices[vertex]];
        }
    }
    XASSERT(cursor == vertices);
    vid_mesh_commit(ui_frame.mesh);
    ui_frame.dirty = 0;
}

static VID_MATERIAL *hd_ui_material(HD_UI_IMAGE *image, uint32 mask, uint32 pass)
{
    VID_MATERIAL *material;
    XASSERT(mask < 4 && pass < HD_PASS_COUNT);
    material = image->materials[mask][pass];
    if (!material)
    {
        VID_MATERIAL_DATA *data;
        material = vid_mat_create();
        data = vid_mat_data(material);
        XASSERT(material && data);
        data->texture = image->texture;
        data->shader = render_resources.ui_shader;
        data->filter = VID_FILTER_NEAREST;
        data->params[0] = pass == HD_PASS_CUTOUT ? 1.0f : (pass >= HD_PASS_HALF ? 2.0f : 0.0f);
        data->params[1] = pass == HD_PASS_HALF ? 0.5f : 1.0f;
        data->params[2] = pass == HD_PASS_QUARTER ? 0.25f : 1.0f;
        data->blend = pass == HD_PASS_HALF ? VID_BLEND_ALPHA : (pass == HD_PASS_SUBTRACT ? VID_BLEND_SUBTRACT : (pass == HD_PASS_ADD || pass == HD_PASS_QUARTER ? VID_BLEND_ADD : VID_BLEND_NONE));
        data->mask = (mask & 1u ? VID_MASK_WRITE_SET : VID_MASK_WRITE_CLEAR) | (mask & 2u ? VID_MASK_TEST_CLEAR : 0u);
        vid_mat_commit(material);
        image->materials[mask][pass] = material;
    }
    return material;
}

sint32 hd_ui_draw(sint32 width, sint32 height)
{
    uint32 primitive_index;
    float layout_height = (float)height;
    if (!ui_frame.count || width <= 0 || height <= 0)
        return 1;
    hd_resources_init();
    hd_ui_mesh_update();
    if (layout_height > width * 0.75f)
        layout_height = width * 0.75f;
    for (primitive_index = 0; primitive_index < ui_frame.count; ++primitive_index)
    {
        const HD_UI_PRIMITIVE *primitive = &ui_frame.primitives[primitive_index];
        const GpuDrawPrimitive *draw = &primitive->draw;
        HD_UI_IMAGE *image = primitive->image == UINT32_MAX ? &ui_frame.colors : &ui_frame.images[primitive->image];
        float scale_x = layout_height * (4.0f / 3.0f) / primitive->width;
        float scale_y = layout_height / primitive->height;
        float left = ((float)width - layout_height * (4.0f / 3.0f)) * 0.5f;
        float top = ((float)height - layout_height) * 0.5f;
        sint32 view_left = 0, view_top = 0, view_right = width, view_bottom = height;
        if (primitive->anchor != HD_UI_MENU)
        {
            const PSX_RECT *view = &primitive->view;
            view_left = (sint32)((sint64)width * view->x / (sint32)primitive->width);
            view_right = (sint32)((sint64)width * (view->x + view->w) / (sint32)primitive->width);
            view_top = (sint32)((sint64)height * view->y / (sint32)primitive->height);
            view_bottom = (sint32)((sint64)height * (view->y + view->h) / (sint32)primitive->height);
            top = view_top + ((view_bottom - view_top) - view->h * scale_y) * 0.5f - view->y * scale_y;
            if (primitive->anchor == HD_UI_STRETCH || primitive->anchor == HD_UI_FRAME_STRETCH)
            {
                scale_x = (float)(view_right - view_left) / view->w;
                left = view_left - view->x * scale_x;
            }
            else if (primitive->anchor == HD_UI_LEFT)
                left = view_left - view->x * scale_x;
            else if (primitive->anchor == HD_UI_RIGHT)
                left = view_right - (view->x + view->w) * scale_x;
            else
                left = view_left + ((view_right - view_left) - view->w * scale_x) * 0.5f - view->x * scale_x;
        }
        sint32 clip_left = (sint32)floorf(left + draw->clip[0] * scale_x);
        sint32 clip_top = (sint32)floorf(top + draw->clip[1] * scale_y);
        sint32 clip_right = (sint32)ceilf(left + draw->clip[2] * scale_x);
        sint32 clip_bottom = (sint32)ceilf(top + draw->clip[3] * scale_y);
        if (clip_left < view_left)
            clip_left = view_left;
        if (clip_right > view_right)
            clip_right = view_right;
        if (clip_top < view_top)
            clip_top = view_top;
        if (clip_bottom > view_bottom)
            clip_bottom = view_bottom;
        uint32 pass, mask = draw->mask & 3u;
        float uniforms[4];
        if (clip_left < 0)
            clip_left = 0;
        if (clip_top < 0)
            clip_top = 0;
        if (clip_right > width)
            clip_right = width;
        if (clip_bottom > height)
            clip_bottom = height;
        if (clip_right <= clip_left || clip_bottom <= clip_top)
            continue;
        uniforms[0] = 2.0f * scale_x / (clip_right - clip_left);
        uniforms[1] = -2.0f * scale_y / (clip_bottom - clip_top);
        uniforms[2] = 2.0f * (left - clip_left) / (clip_right - clip_left) - 1.0f;
        uniforms[3] = 1.0f - 2.0f * (top - clip_top) / (clip_bottom - clip_top);
        vid_viewport((VID_RECT){clip_left, clip_top, clip_right - clip_left, clip_bottom - clip_top});
        vid_uniforms(uniforms, 1);
        if ((draw->flags & GPU_DRAW_TEXTURE) && image->vram)
        {
            vid_pass(hd_ui_material(image, mask, HD_PASS_CUTOUT));
            if (!vid_submit(ui_frame.mesh, NULL, primitive->first, primitive->count))
                return 0;
            pass = draw->flags & GPU_DRAW_BLEND ? HD_PASS_HALF + (draw->page >> 5 & 3u) : HD_PASS_STP_OPAQUE;
            mask |= 1u;
        }
        else
        {
            pass = draw->flags & GPU_DRAW_BLEND ? HD_PASS_HALF + (draw->page >> 5 & 3u) : HD_PASS_OPAQUE;
        }
        vid_pass(hd_ui_material(image, mask, pass));
        if (!vid_submit(ui_frame.mesh, NULL, primitive->first, primitive->count))
            return 0;
    }
    return 1;
}

static struct
{
    HD_UI_IMAGE image;
    VID_GEOMETRY *mesh;
    VID_TARGET *target;
    PSX_RECT image_rect, fill;
    uint32 mode, width, mask, blend, dirty, image_vertices, vertices;
} loading_frame;

void hd_loading_begin(uint32 mode, const PSX_RECT *source, sint32 display_y)
{
    hd_ui_image_free(&loading_frame.image);
    loading_frame.mode = complete_frame.active_mode ? mode : 0;
    loading_frame.width = loading_frame.vertices = 0;
    loading_frame.fill = (PSX_RECT){0};
    loading_frame.dirty = 1;
    if (!loading_frame.mode || mode == 1)
        return;
    XASSERT(source->x >= 0 && source->y >= 0 && source->w > 0 && source->h > 0);
    XASSERT(source->x + source->w <= GPU_VRAM_WIDTH && source->y + source->h <= GPU_VRAM_HEIGHT);
    loading_frame.image_rect = *source;
    loading_frame.image_rect.y -= (sint16)display_y;
    loading_frame.image.texture = vid_tex_create_fmt(source->w, source->h, VID_RGBA8);
    XASSERT(loading_frame.image.texture);
    uint8 *pixels = vid_tex_data(loading_frame.image.texture);
    for (uint32 row = 0; row < (uint32)source->h; ++row)
    {
        for (uint32 column = 0; column < (uint32)source->w; ++column)
        {
            uint32 word = VRAM[(source->y + row) * GPU_VRAM_WIDTH + source->x + column];
            uint8 *output = pixels + (row * source->w + column) * 4;
            output[0] = (uint8)((word & 31u) << 3 | (word & 31u) >> 2);
            output[1] = (uint8)((word >> 5 & 31u) << 3 | (word >> 5 & 31u) >> 2);
            output[2] = (uint8)((word >> 10 & 31u) << 3 | (word >> 10 & 31u) >> 2);
            output[3] = word & 0x8000u ? 255 : 0;
        }
    }
    vid_tex_commit(loading_frame.image.texture);
    vid_tex_static(loading_frame.image.texture);
}

void hd_loading_progress(const PSX_RECT *fill, uint32 width)
{
    if (!loading_frame.mode)
        return;
    GpuRasterState raster;
    gpu_export_raster(&raster);
    XASSERT(fill->w >= 0 && width <= (uint32)fill->w);
    loading_frame.fill = *fill;
    loading_frame.width = width;
    loading_frame.mask = raster.draw_flags >> 11 & 3u;
    loading_frame.blend = raster.draw_mode >> 5 & 3u;
    loading_frame.dirty = 1;
}

void hd_loading_end(void)
{
    loading_frame.mode = 0;
}

static void hd_loading_quad(VID_VERTEX2D vertices[6], PSX_RECT rectangle, uint32 width, uint32 textured)
{
    static const uint32 corners[6] = {0, 1, 2, 1, 3, 2};
    for (uint32 index = 0; index < 6; ++index)
    {
        uint32 corner = corners[index];
        VID_VERTEX2D vertex = {0};
        vertex.pos[0] = (float)rectangle.x + (corner & 1u ? (float)width : 0.0f);
        vertex.pos[1] = (float)rectangle.y + (corner & 2u ? (float)rectangle.h : 0.0f);
        vertex.pos[3] = vertex.alpha = 1.0f;
        vertex.uv[0] = corner & 1u ? (float)width : 0.0f;
        vertex.uv[1] = corner & 2u ? (float)rectangle.h : 0.0f;
        vertex.color[0] = vertex.color[1] = vertex.color[2] = textured ? 255 : 200;
        vertex.color[3] = 255;
        vertex.tex[2] = (uint16)(4u | (textured ? 8u | 16u : 0u));
        vertices[index] = vertex;
    }
}

static sint32 hd_loading_draw(sint32 width, sint32 height)
{
    hd_resources_init();
    if (!loading_frame.mesh)
    {
        loading_frame.mesh = vid_mesh_create_2d(12);
        XASSERT(loading_frame.mesh);
        loading_frame.dirty = 1;
    }
    if (loading_frame.dirty)
    {
        VID_VERTEX2D *vertices = vid_mesh_data_2d(loading_frame.mesh);
        uint32 count = 0;
        if (loading_frame.image.texture)
        {
            hd_loading_quad(vertices, loading_frame.image_rect, (uint32)loading_frame.image_rect.w, 1);
            count = 6;
        }
        loading_frame.image_vertices = count;
        if (loading_frame.width && loading_frame.fill.h > 0)
        {
            hd_loading_quad(vertices + count, loading_frame.fill, loading_frame.width, 0);
            count += 6;
        }
        loading_frame.vertices = count;
        vid_mesh_commit(loading_frame.mesh);
        loading_frame.dirty = 0;
    }
    float layout_height = fminf((float)height, width * 0.75f);
    float scale_x = layout_height * (4.0f / 3.0f) / 384.0f, scale_y = layout_height / 240.0f;
    float left = (width - 384.0f * scale_x) * 0.5f, top = (height - 240.0f * scale_y) * 0.5f;
    float uniforms[4] = {2.0f * scale_x / width, -2.0f * scale_y / height, 2.0f * left / width - 1.0f, 1.0f - 2.0f * top / height};
    vid_viewport((VID_RECT){0, 0, width, height});
    vid_uniforms(uniforms, 1);
    if (loading_frame.image_vertices)
    {
        /* Restore the uploaded image's mask bit without treating black as transparent */
        vid_pass(hd_ui_material(&loading_frame.image, 0, HD_PASS_CUTOUT));
        if (!vid_submit(loading_frame.mesh, NULL, 0, 6))
            return 0;
        vid_pass(hd_ui_material(&loading_frame.image, 1, HD_PASS_STP_OPAQUE));
        if (!vid_submit(loading_frame.mesh, NULL, 0, 6))
            return 0;
    }
    if (loading_frame.vertices > loading_frame.image_vertices)
    {
        vid_pass(hd_ui_material(&loading_frame.image, loading_frame.mask, HD_PASS_HALF + loading_frame.blend));
        if (!vid_submit(loading_frame.mesh, NULL, loading_frame.image_vertices, 6))
            return 0;
    }
    return 1;
}

static void hd_loading_free(void)
{
    hd_ui_image_free(&loading_frame.image);
    vid_mesh_free(loading_frame.mesh);
    vid_target_free(loading_frame.target);
    memset(&loading_frame, 0, sizeof(loading_frame));
}

void hd_clock_reset(HD_CLOCK *clock, uint64 field, uint32 fields_per_step)
{
    XASSERT(clock && fields_per_step && fields_per_step <= HD_MAX_FIELD_DEBT);
    clock->processed_field = field;
    clock->fields_per_step = fields_per_step;
}

HD_CLOCK_WORK hd_clock_due(HD_CLOCK *clock, uint64 field)
{
    HD_CLOCK_WORK work = {0};
    uint64 pending_fields, pending_steps;
    XASSERT(clock && clock->fields_per_step && clock->fields_per_step <= HD_MAX_FIELD_DEBT);
    if (field < clock->processed_field || field - clock->processed_field > HD_MAX_FIELD_DEBT)
    {
        /* Suspensions and rewinds begin a new render-history epoch */
        hd_clock_reset(clock, field, clock->fields_per_step);
        work.reset_history = 1;
        return work;
    }
    pending_fields = field - clock->processed_field;
    pending_steps = pending_fields / clock->fields_per_step;
    work.steps = pending_steps > HD_MAX_LOGIC_STEPS ? HD_MAX_LOGIC_STEPS : (uint32)pending_steps;
    return work;
}

void hd_clock_advance(HD_CLOCK *clock, uint32 steps)
{
    uint64 fields;
    XASSERT(clock && clock->fields_per_step && clock->fields_per_step <= HD_MAX_FIELD_DEBT && steps <= HD_MAX_LOGIC_STEPS);
    fields = (uint64)steps * clock->fields_per_step;
    XASSERT(clock->processed_field <= UINT64_MAX - fields);
    clock->processed_field += fields;
}

float hd_clock_phase(const HD_CLOCK *clock, uint64 field, float field_phase)
{
    uint64 remainder;
    float phase;
    XASSERT(clock && clock->fields_per_step && field_phase >= 0.0f && field_phase <= 1.0f);
    if (field < clock->processed_field)
        return 0.0f;
    remainder = field - clock->processed_field;
    if (remainder >= clock->fields_per_step)
        return 1.0f;
    phase = ((float)remainder + field_phase) / (float)clock->fields_per_step;
    return phase > 1.0f ? 1.0f : phase;
}

void hd_pose_read(HD_POSE *pose, const sint32 position[3], const sint16 rotation[9])
{
    MATRIXF matrix = {0};
    uint32 row, column;
    for (row = 0; row < 3; ++row)
    {
        for (column = 0; column < 3; ++column)
        {
            matrix.m[row][column] = rotation[3 * row + column] / 4096.0f;
        }
    }
    /* Preserve world-position units independently of coefficient normalization */
    pose->position = (VECTORF){(float)position[0], (float)position[1], (float)position[2]};
    MatrixQuatf(&matrix, &pose->orientation);
}

void hd_pose_interpolate(const HD_POSE *previous, const HD_POSE *current, float phase, HD_POSE *pose)
{
    XASSERT(phase >= 0.0f && phase <= 1.0f);
    pose->position.vx = previous->position.vx + (current->position.vx - previous->position.vx) * phase;
    pose->position.vy = previous->position.vy + (current->position.vy - previous->position.vy) * phase;
    pose->position.vz = previous->position.vz + (current->position.vz - previous->position.vz) * phase;
    SlerpQuatf(&previous->orientation, &current->orientation, phase, &pose->orientation);
}

typedef struct HD_MODEL_BONE
{
    const GEOMETRY_PIECE *piece;
    HD_POSE previous, current;
    MATRIXF previous_stretch, stretch;
    uint64 step, epoch;
} HD_MODEL_BONE;

typedef struct HD_SHADOW_QUAD
{
    VECTORF previous[4], current[4];
    UV uv[4];
    uint32 color, textured, mask;
    uint16 page, clut;
    uint64 step, epoch;
} HD_SHADOW_QUAD;

typedef struct HD_EFFECT_QUAD
{
    VECTORF previous[4], current[4];
    UV uv[4];
    uint16 page, clut;
    uint32 color, raw, start_ticks, sequence;
    sint32 bucket;
    uint64 step, epoch, order_step;
} HD_EFFECT_QUAD;

typedef struct HD_MODEL_VIEW
{
    const GEOMETRY_MODEL *geometry;
    HD_MODEL_BONE *bones;
    MATRIXF *poses;
    HD_EFFECT_QUAD attachment;
    HD_SHADOW_QUAD *shadows;
    uint32 shadow_count;
    VID_GEOMETRY *shadow_mesh;
    uint32 *vertex_bones;
    uint32 bone_count, vertex_count, vertices, indices, scene_id;
    VID_GEOMETRY *mesh;
    VID_INDEX *elements;
    VID_TEXTURE *palette;
    VID_MATERIAL *material, *depth_material;
    RENDER_DEPTH_BUCKETS depth_buckets;
    uint32 ot_words;
    uint64 step, pose_step;
} HD_MODEL_VIEW;

struct HD_MODEL_STATE
{
    MODEL_BINDING *owner;
    struct HD_MODEL_STATE *next, **previous_link;
    HD_MODEL_VIEW views[CAMERA_COUNT];
    sint16 lod_root_rotation[9];
    uint64 lod_root_step;
    const ANIMATION_CLIP *loop_clip;
    uint16 loop_first[4 * ANIMATION_POSE_JOINTS + 3];
};

static struct HD_MODEL_STATE *model_states;
static uint64 model_step = 1, model_epoch = 1;

static void hd_effect_history_freeze(HD_EFFECT_QUAD *snapshot, uint64 previous_epoch)
{
    if (snapshot->step == model_step && snapshot->epoch == previous_epoch)
    {
        memcpy(snapshot->previous, snapshot->current, sizeof(snapshot->previous));
        snapshot->epoch = model_epoch;
    }
}

static void hd_model_histories_freeze(uint64 previous_epoch)
{
    for (struct HD_MODEL_STATE *state = model_states; state; state = state->next)
    {
        for (uint32 player = 0; player < CAMERA_COUNT; ++player)
        {
            HD_MODEL_VIEW *view = &state->views[player];
            for (uint32 index = 0; index < view->bone_count; ++index)
            {
                HD_MODEL_BONE *bone = &view->bones[index];
                if (bone->step == model_step && bone->epoch == previous_epoch)
                {
                    bone->previous = bone->current;
                    bone->previous_stretch = bone->stretch;
                    bone->epoch = model_epoch;
                }
            }
            for (uint32 face = 0; face < view->shadow_count; ++face)
            {
                HD_SHADOW_QUAD *shadow = &view->shadows[face];
                if (shadow->step == model_step && shadow->epoch == previous_epoch)
                {
                    memcpy(shadow->previous, shadow->current, sizeof(shadow->previous));
                    shadow->epoch = model_epoch;
                }
            }
            hd_effect_history_freeze(&view->attachment, previous_epoch);
        }
    }
}

static void hd_model_view_free(HD_MODEL_VIEW *view)
{
    vid_mesh_free(view->mesh);
    vid_index_free(view->elements);
    vid_mat_free(view->depth_material);
    vid_mat_free(view->material);
    vid_tex_free(view->palette);
    free(view->shadows);
    vid_mesh_free(view->shadow_mesh);
    free(view->bones);
    free(view->poses);
    free(view->vertex_bones);
    *view = (HD_MODEL_VIEW){0};
}

void hd_model_retire(MODEL_BINDING *binding)
{
    struct HD_MODEL_STATE *state = binding->hd;
    uint32 player;
    if (!state)
        return;
    for (player = 0; player < CAMERA_COUNT; ++player)
    {
        hd_model_view_free(&state->views[player]);
    }
    *state->previous_link = state->next;
    if (state->next)
        state->next->previous_link = state->previous_link;
    binding->hd = NULL;
    free(state);
}

static uint32 hd_camera_tracks_model(const CAMERA *camera, const MODEL_BINDING *binding)
{
    if (camera->tracked.kind == CAMERA_TARGET_RIDER && binding->owner.kind == MODEL_OWNER_RIDER)
        return camera->tracked.actor.rider == binding->owner.actor.rider;
    if (camera->tracked.kind == CAMERA_TARGET_BODY && binding->owner.kind == MODEL_OWNER_BODY)
        return camera->tracked.actor.body == binding->owner.actor.body;
    return 0;
}

void hd_model_history_reset(MODEL_BINDING *binding)
{
    uint32 player, bone, child;
    for (player = 0; player < CAMERA_COUNT; ++player)
    {
        if (hd_camera_tracks_model(&cameras[player], binding))
            hd_camera_history_reset(&cameras[player]);
    }
    if (binding->hd)
    {
        for (player = 0; player < CAMERA_COUNT; ++player)
        {
            HD_MODEL_VIEW *view = &binding->hd->views[player];
            view->attachment.epoch = 0;
            view->pose_step = 0;
            for (bone = 0; bone < view->bone_count; ++bone)
            {
                view->bones[bone].epoch = 0;
            }
            for (uint32 face = 0; face < view->shadow_count; ++face)
            {
                view->shadows[face].epoch = 0;
            }
        }
    }
    for (child = 0; child < 2; ++child)
    {
        if (binding->children[child].model)
            hd_model_history_reset(binding->children[child].model);
    }
}

void hd_models_reset(void)
{
    while (model_states)
    {
        hd_model_retire(model_states->owner);
    }
}

void hd_models_retire_file(GEOMETRY_FILE *file)
{
    struct HD_MODEL_STATE *state = model_states;
    while (state)
    {
        struct HD_MODEL_STATE *next = state->next;
        uint32 player, bone;
        uint32 retire = 0;
        for (player = 0; player < CAMERA_COUNT; ++player)
        {
            const HD_MODEL_VIEW *view = &state->views[player];
            if (view->geometry && view->geometry->file == file)
                retire = 1;
            for (bone = 0; bone < view->bone_count; ++bone)
            {
                if (view->bones[bone].piece && view->bones[bone].piece->file == file)
                    retire = 1;
            }
        }
        if (retire)
            hd_model_retire(state->owner);
        state = next;
    }
}

static const GEOMETRY_MODEL *hd_model_geometry(const MODEL_BINDING *binding)
{
    return binding->lod && binding->catalogue ? geometry_part_model(geometry_part_at(binding->catalogue, 0)) : binding->geometry;
}

static sint32 hd_model_part(const MODEL_BINDING *binding)
{
    return binding->lod ? 0 : (sint8)binding->part_idx;
}

static const GEOMETRY_PIECE *hd_model_piece(const MODEL_BINDING *binding, uint32 piece)
{
    return binding->lod && binding->catalogue ? geometry_piece_at(geometry_part_at(binding->catalogue, 0), piece) : model_transform_piece(&binding->transforms, piece);
}

static HD_MODEL_VIEW *hd_model_view(MODEL_BINDING *binding, uint32 player)
{
    struct HD_MODEL_STATE *state = binding->hd;
    HD_MODEL_VIEW *view;
    XASSERT(player < CAMERA_COUNT);
    if (!state)
    {
        state = calloc(1, sizeof(*state));
        XASSERT(state);
        state->owner = binding;
        state->next = model_states;
        state->previous_link = &model_states;
        if (model_states)
            model_states->previous_link = &state->next;
        model_states = state;
        binding->hd = state;
    }
    view = &state->views[player];
    if (view->geometry != hd_model_geometry(binding))
    {
        hd_model_view_free(view);
        view->geometry = hd_model_geometry(binding);
        view->bone_count = geometry_model_header(view->geometry).piece_count;
        XASSERT(view->bone_count && view->bone_count <= binding->transforms.count);
        view->bones = calloc(view->bone_count, sizeof(*view->bones));
        view->poses = calloc(view->bone_count, sizeof(*view->poses));
        XASSERT(view->bones && view->poses);
        memcpy(&view->vertex_count, geometry_model_section(view->geometry, 1, 0, 4), 4);
        XASSERT(view->vertex_count && view->vertex_count <= UINT32_MAX / sizeof(*view->vertex_bones));
        view->vertex_bones = malloc((size_t)view->vertex_count * sizeof(*view->vertex_bones));
        XASSERT(view->vertex_bones);
    }
    return view;
}

void hd_model_preserve_lod_pose(MODEL_BINDING *binding)
{
    if (!complete_frame.build_mode || !complete_frame.next_world || !binding->transforms.count || !binding->lod)
        return;
    hd_model_view(binding, 0);
    struct HD_MODEL_STATE *state = binding->hd;
    if (state->lod_root_step == model_step)
        return;
    memcpy(state->lod_root_rotation, model_transform_rotation(&binding->transforms, 0), sizeof(state->lod_root_rotation));
    state->lod_root_step = model_step;
}

static const sint16 *hd_model_local_rotation(const MODEL_BINDING *binding, uint32 row)
{
    if (!row && binding->hd && binding->hd->lod_root_step == model_step)
        return binding->hd->lod_root_rotation;
    return model_transform_rotation(&binding->transforms, row);
}

static void hd_model_store(MODEL_BINDING *binding, uint32 player, uint32 piece, MATRIXF world)
{
    HD_MODEL_VIEW *view = hd_model_view(binding, player);
    HD_MODEL_BONE *bone = &view->bones[piece];
    const GEOMETRY_PIECE *source = hd_model_piece(binding, piece);
    float units = (float)(1u << (geometry_model_header(hd_model_geometry(binding)).flags >> 12));
    MATRIXF affine = world, rotation, inverse;
    for (uint32 column = 0; column < 3; ++column)
    {
        float length = sqrtf(world.m[0][column] * world.m[0][column] + world.m[1][column] * world.m[1][column] + world.m[2][column] * world.m[2][column]);
        XASSERT(length > 0.00001f);
        for (uint32 row = 0; row < 3; ++row)
        {
            world.m[row][column] /= length;
            affine.m[row][column] /= units;
        }
    }
    if (bone->step != model_step)
    {
        bone->previous = bone->current;
        bone->previous_stretch = bone->stretch;
    }
    bone->current.position = (VECTORF){world.t[0], world.t[1], world.t[2]};
    MatrixQuatf(&world, &bone->current.orientation);
    QuatMatrixf(&bone->current.orientation, &rotation);
    TransposeMatrixf(&rotation, &inverse);
    /* Preserve width and joint shear while the rotation interpolates on its own */
    MulMatrix0f(&inverse, &affine, &bone->stretch);
    if (bone->epoch != model_epoch || bone->step + 1 < model_step || bone->piece != source)
    {
        bone->previous = bone->current;
        bone->previous_stretch = bone->stretch;
    }
    bone->piece = source;
    bone->step = model_step;
    bone->epoch = model_epoch;
}

static MATRIXF hd_model_interpolate_bone(const HD_MODEL_BONE *snapshot, float phase)
{
    HD_POSE pose;
    MATRIXF rotation, stretch = {0}, world = {0};
    hd_pose_interpolate(&snapshot->previous, &snapshot->current, phase, &pose);
    QuatMatrixf(&pose.orientation, &rotation);
    for (uint32 row = 0; row < 3; ++row)
    {
        for (uint32 column = 0; column < 3; ++column)
        {
            stretch.m[row][column] = snapshot->previous_stretch.m[row][column] + (snapshot->stretch.m[row][column] - snapshot->previous_stretch.m[row][column]) * phase;
        }
    }
    MulMatrix0f(&rotation, &stretch, &world);
    world.t[0] = pose.position.vx;
    world.t[1] = pose.position.vy;
    world.t[2] = pose.position.vz;
    return world;
}

void hd_model_capture(MODEL_BINDING *binding, uint32 player, uint32 piece, const MATRIX *view_pose)
{
    HD_MODEL_VIEW *view;
    MATRIXF camera, world = {0};
    VECTORF position;
    uint32 row, column, axis;
    float units;
    if (!complete_frame.build_mode || !complete_frame.next_world)
        return;
    view = hd_model_view(binding, player);
    XASSERT(piece < view->bone_count);
    if (view->pose_step == model_step)
        return;
    units = (float)(1u << (geometry_model_header(binding->geometry).flags >> 12));
    QuatMatrixf(&camera_history[player].current.orientation, &camera);
    /* Remove the original camera and Y projection squash before storing a world pose */
    for (row = 0; row < 3; ++row)
    {
        for (column = 0; column < 3; ++column)
        {
            for (axis = 0; axis < 3; ++axis)
            {
                float unsquash = axis == 1 ? 4096.0f / 3413.0f : 1.0f;
                world.m[row][column] += camera.m[axis][row] * unsquash * (view_pose->m[axis][column] / 4096.0f);
            }
        }
        world.t[row] = 0.0f;
        for (axis = 0; axis < 3; ++axis)
        {
            world.t[row] += camera.m[axis][row] * (axis == 1 ? 4096.0f / 3413.0f : 1.0f) * view_pose->t[axis] / units;
        }
    }
    position = (VECTORF){world.t[0] + camera_history[player].current.position.vx / 1024.0f, world.t[1] + camera_history[player].current.position.vy / 1024.0f, world.t[2] + camera_history[player].current.position.vz / 1024.0f};
    world.t[0] = position.vx;
    world.t[1] = position.vy;
    world.t[2] = position.vz;
    hd_model_store(binding, player, piece, world);
}

void hd_model_material(MODEL_BINDING *binding, uint32 player, const HD_MODEL_MATERIAL *material)
{
    HD_MODEL_VIEW *view;
    uint32 bone, face, vertex_count, vertex_cursor = 0, index_cursor = 0;
    uint64 vertices = 0, indices = 0;
    uint32 *vertex_bones;
    if (!complete_frame.build_mode || !complete_frame.next_world)
        return;
    view = hd_model_view(binding, player);
    if (view->step == model_step)
        return;
    vertex_count = view->vertex_count;
    vertex_bones = view->vertex_bones;
    for (bone = 0; bone < vertex_count; ++bone)
    {
        vertex_bones[bone] = UINT32_MAX;
    }
    for (bone = 0; bone < view->bone_count; ++bone)
    {
        const HD_MODEL_BONE *pose = &view->bones[bone];
        XASSERT(pose->step == model_step && pose->epoch == model_epoch && pose->piece);
        GEOMETRY_PIECE_HEADER header = geometry_piece_header(pose->piece);
        XASSERT(header.vertex_base <= vertex_count && header.vertex_count <= vertex_count - header.vertex_base);
        uint32 vertex;
        for (vertex = 0; vertex < header.vertex_count; ++vertex)
        {
            vertex_bones[header.vertex_base + vertex] = bone;
        }
        uint32 faces = geometry_piece_face_count(pose->piece);
        for (face = 0; face < faces; ++face)
        {
            const GEOMETRY_FACE *record = (const GEOMETRY_FACE *)(geometry_piece_faces(pose->piece, 20 * face, 24) + 4);
            uint32 quad = (record->flags_uv1 & 0x20000000u) != 0;
            vertices += quad ? 4 : 3;
            indices += quad ? 6 : 3;
        }
    }
    XASSERT(vertices <= UINT32_MAX && indices <= UINT32_MAX);
    if (view->vertices != vertices || view->indices != indices)
    {
        vid_mesh_free(view->mesh);
        vid_index_free(view->elements);
        view->mesh = vertices ? vid_mesh_create_16((uint32)vertices) : NULL;
        view->elements = indices ? vid_index_create((uint32)indices) : NULL;
        view->vertices = (uint32)vertices;
        view->indices = (uint32)indices;
        XASSERT(!vertices || (view->mesh && view->elements));
    }
    if (!vertices)
    {
        view->step = model_step;
        return;
    }
    VID_VERTEX16 *mesh = vid_mesh_data_16(view->mesh);
    uint32 *elements = vid_index_data(view->elements);
    uint32 changed = 0, indices_changed = 0;
    uint32 kind = (geometry_model_header(view->geometry).flags & 0x78u) >> 3;
    for (bone = 0; bone < view->bone_count; ++bone)
    {
        const GEOMETRY_PIECE *piece = view->bones[bone].piece;
        uint32 faces = geometry_piece_face_count(piece);
        for (face = 0; face < faces; ++face)
        {
            const GEOMETRY_FACE *record = (const GEOMETRY_FACE *)(geometry_piece_faces(piece, 20 * face, 24) + 4);
            uint32 flags = record->flags_uv1;
            uint32 quad = (flags & 0x20000000u) != 0;
            uint32 selected = flags >> 23 & 1u;
            uint32 uv_base = kind == 2 ? material->alternate_uvs[selected] : material->uv;
            uint32 page = kind == 2 ? material->alternate_pages[selected] : material->page;
            uint32 uvs[4] = {record->uv0 + uv_base, (uint16)flags + uv_base, (uint16)record->uv23 + uv_base, (record->uv23 >> 16) + uv_base};
            static const uint32 quad_order[4] = {0, 1, 3, 2};
            uint32 corner;
            XASSERT(record->tex_idx < material->clut_count);
            for (corner = 0; corner < (quad ? 4u : 3u); ++corner)
            {
                VID_VERTEX16 vertex = {0};
                uint32 source_corner = quad ? quad_order[corner] : corner;
                uint32 index = record->indices[source_corner], color = material->color;
                XASSERT(index < vertex_count && vertex_bones[index] < view->bone_count);
                memcpy(vertex.pos, geometry_model_vertices(view->geometry, index, 1), 6);
                vertex.pos[3] = 1;
                vertex.extra[0] = (float)vertex_bones[index];
                vertex.uv[0] = (uint8)uvs[source_corner];
                vertex.uv[1] = (uint8)(uvs[source_corner] >> 8);
                if (material->gouraud)
                {
                    uint16 normal;
                    memcpy(&normal, geometry_model_section(view->geometry, 4, 4 + 2 * index, 2), 2);
                    XASSERT(normal < material->normal_shade_count);
                    uint32 shade = material->normal_shades[normal] >> material->shade_shift;
                    XASSERT(shade < sizeof(scene_render.template_words) / sizeof(scene_render.template_words[0]));
                    color = scene_render.template_words[shade];
                }
                vertex.color[0] = (uint8)color;
                vertex.color[1] = (uint8)(color >> 8);
                vertex.color[2] = (uint8)(color >> 16);
                vertex.color[3] = 255;
                vertex.tex[0] = (uint16)(page >> 16);
                vertex.tex[1] = (uint16)(material->cluts[record->tex_idx] >> 16);
                vertex.tex[2] = (uint16)(129u | ((flags & 0x80000000u) ? 4u : 0u));
                if (memcmp(&mesh[vertex_cursor + corner], &vertex, sizeof(vertex)))
                {
                    mesh[vertex_cursor + corner] = vertex;
                    changed = 1;
                }
            }
            uint32 triangle[6] = {vertex_cursor, vertex_cursor + 1, vertex_cursor + 2, vertex_cursor + 1, vertex_cursor + 3, vertex_cursor + 2};
            uint32 count = quad ? 6 : 3;
            if (memcmp(elements + index_cursor, triangle, count * sizeof(*triangle)))
            {
                memcpy(elements + index_cursor, triangle, count * sizeof(*triangle));
                indices_changed = 1;
            }
            vertex_cursor += quad ? 4 : 3;
            index_cursor += count;
        }
    }
    XASSERT(vertex_cursor == view->vertices && index_cursor == view->indices);
    if (changed)
        vid_mesh_commit(view->mesh);
    if (indices_changed)
        vid_index_commit(view->elements, view->indices);
    view->step = model_step;
}

static VECTORF hd_model_owner_position(const MODEL_BINDING *binding)
{
    const VEC3 *position;
    if (binding->owner.kind == MODEL_OWNER_TRAFFIC)
        position = &binding->owner.actor.traffic->pos;
    else
    {
        const ACTOR_SPATIAL *spatial = model_owner_spatial(binding);
        XASSERT(spatial);
        position = &spatial->position;
    }
    return (VECTORF){position->x / 1024.0f, position->y / 1024.0f, position->z / 1024.0f};
}

static uint32 hd_model_scene_id(const MODEL_BINDING *binding)
{
    while (binding->parent)
    {
        binding = binding->parent;
    }
    if (binding->owner.kind == MODEL_OWNER_TRAFFIC)
        return binding->owner.actor.traffic->scene_id;
    const ACTOR_DESCRIPTOR *descriptor = model_owner_descriptor(binding);
    XASSERT(descriptor);
    return descriptor->state.scene_id;
}

static uint32 hd_model_scene_visible(const HD_MODEL_VIEW *view, uint32 player)
{
    for (uint32 entry = 0; entry < scene_views[player].count; ++entry)
    {
        if (scene_views[player].loaded_ids[entry] == view->scene_id && scene_views[player].indices[entry] != UINT32_MAX)
            return 1;
    }
    return 0;
}

static const ANIMATION_INSTANCE *hd_model_animation(const MODEL_BINDING *binding)
{
    if (binding->owner.kind == MODEL_OWNER_BODY)
        return binding->owner.actor.body->animation_instance;
    if (binding->owner.kind == MODEL_OWNER_AMBIENT)
        return binding->owner.actor.ambient->animation_instance;
    return NULL;
}

static float hd_animation_sample_fraction(const ANIMATION_INSTANCE *instance)
{
    if (instance->cache_frame == UINT16_MAX)
        return 0.0f;
    /* The pool advances the clock after decoding the cached keyframe pair */
    float fraction = (float)((sint64)instance->clock.frame - instance->cache_frame);
    if (instance->clock.period)
        fraction += (float)instance->clock.fraction / instance->clock.period;
    return fminf(1.0f, fmaxf(0.0f, fraction));
}

static const uint16 *hd_animation_loop_start(const MODEL_BINDING *binding, const ANIMATION_INSTANCE *instance, float *phase)
{
    const ANIMATION_COMMAND *command = &instance->commands[instance->command_index];
    const ANIMATION_CLIP *clip = instance->clip;
    if (command->kind != 0 || instance->repeat_count <= 1 || clip->frame_count < 2 || instance->clock.frame != clip->frame_count - 1 || !instance->clock.period)
        return NULL;
    struct HD_MODEL_STATE *state = binding->hd;
    if (!state)
        return NULL;
    if (state->loop_clip != clip)
    {
        /* Decode only immutable clip seeds into a render-owned scratch instance */
        ANIMATION_INSTANCE first = {0};
        first.clip = clip;
        animation_channel_cache_initialize(&first);
        for (uint32 channel = 0; channel < 4u * clip->joint_count + 3u; ++channel)
        {
            state->loop_first[channel] = first.channel_samples[channel][0];
        }
        state->loop_clip = clip;
    }
    /* OG clears fraction at the final key but retains the source-clock remainder */
    *phase = (float)instance->clock.remainder / instance->clock.period;
    return state->loop_first;
}

static VECTORF hd_model_animation_offset(const MODEL_BINDING *binding)
{
    VECTORF offset = {binding->local_offset[0] / 16.0f, binding->local_offset[1] / 16.0f, binding->local_offset[2] / 16.0f};
    const ANIMATION_INSTANCE *instance = hd_model_animation(binding);
    if (!instance || !(instance->flags & 0x10u) || !instance->clip)
        return offset;
    XASSERT(instance->command_index < ANIMATION_COMMAND_CAPACITY);
    const ANIMATION_COMMAND *command = &instance->commands[instance->command_index];
    float clock_fraction = instance->clock.period ? (float)instance->clock.fraction / instance->clock.period : 0.0f;
    float translation[3];
    if (command->kind == 3)
    {
        if (!command->arg.blend_frames)
            return offset;
        float phase = (instance->clock.frame + clock_fraction) / command->arg.blend_frames;
        GEOMETRY_MODEL_HEADER header = geometry_model_header(hd_model_geometry(binding));
        float scale = (header.flags & 1u) && !binding->parent ? (sint32)header.format_value / 4096.0f : 1.0f;
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            translation[axis] = (instance->transition.translation[0].v[axis] + (instance->transition.translation[1].v[axis] - instance->transition.translation[0].v[axis]) * phase) * scale;
        }
        if (command->flags & 0x20u)
        {
            uint32 action = binding->owner.kind == MODEL_OWNER_BODY ? (uint16)binding->owner.actor.body->action_selection : (uint16)binding->owner.actor.ambient->action_selection;
            uint32 has_action_class = binding->owner.kind == MODEL_OWNER_BODY || action < AMBIENT_ANIMATION_FIRST;
            translation[0] = translation[2] = 0.0f;
            if (!(has_action_class && animation_action_kind(action) == 8) && action - 69u >= 2u)
                translation[1] = 0.0f;
        }
    }
    else
    {
        float sample_fraction = hd_animation_sample_fraction(instance);
        const uint16 *loop_start = hd_animation_loop_start(binding, instance, &sample_fraction);
        float mirror_x = 0.0f, offset_y = 0.0f;
        uint32 correction = 0;
        if (binding->parent)
        {
            if (binding->flags & 0x40000u)
            {
                mirror_x = 1148.0f;
                offset_y = (sint32)binding->scale > 65535 ? 10.0f : 140.0f;
            }
            else if ((geometry_model_header(hd_model_geometry(binding)).flags & 0x78u) >> 3 == 1)
                correction = (geometry_model_header(hd_model_geometry(binding->parent)).flags >> 7 & 31u) == 1;
        }
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            const uint16 *samples = instance->channel_samples[axis];
            sint16 start = (sint16)samples[loop_start && instance->cache_frame < instance->clock.frame ? 1 : 0];
            sint16 end = (sint16)(loop_start ? loop_start[axis] : samples[1]);
            translation[axis] = start + (end - start) * sample_fraction;
            if (correction)
                translation[axis] += animation_pose_rules.translation.v[axis];
        }
        if (command->flags & 1u)
            translation[0] = mirror_x - translation[0];
        translation[1] += offset_y;
    }
    return (VECTORF){translation[0] / 16.0f, translation[1] / 16.0f, translation[2] / 16.0f};
}

static uint32 hd_model_full_joint(const MODEL_BINDING *binding, uint32 row, MATRIXF *rotation)
{
    const ANIMATION_INSTANCE *instance = hd_model_animation(binding);
    if (!instance || !(instance->flags & 0x10u) || !instance->clip)
        return 0;
    XASSERT(instance->command_index < ANIMATION_COMMAND_CAPACITY);
    const ANIMATION_COMMAND *command = &instance->commands[instance->command_index];
    if (command->kind == 3)
    {
        if (row >= instance->transition.joint_count || row >= ANIMATION_TRANSITION_JOINTS || !command->arg.blend_frames)
            return 0;
        float phase = (float)instance->clock.frame;
        if (instance->clock.period)
            phase += (float)instance->clock.fraction / instance->clock.period;
        phase /= command->arg.blend_frames;
        const QUAT *start = &instance->transition.quats[row][0], *end = &instance->transition.quats[row][1];
        QUATF previous = {start->x / 16384.0f, start->y / 16384.0f, start->z / 16384.0f, start->w / 16384.0f};
        QUATF current = {end->x / 16384.0f, end->y / 16384.0f, end->z / 16384.0f, end->w / 16384.0f}, orientation;
        SlerpQuatf(&previous, &current, phase, &orientation);
        QuatMatrixf(&orientation, rotation);
        return 1;
    }
    uint32 source_joint = UINT32_MAX;
    for (uint32 joint = 0; joint < instance->clip->joint_count; ++joint)
    {
        XASSERT(joint < ANIMATION_POSE_JOINTS);
        uint32 mapped = command->flags & 1u ? animation_pose_rules.mirrored_joint[joint] : joint;
        if (mapped == row)
        {
            source_joint = joint;
            break;
        }
    }
    if (source_joint == UINT32_MAX)
        return 0;
    /* OG disables subframe joints for distant riders; HD keeps the source clock continuous */
    float phase = hd_animation_sample_fraction(instance);
    const uint16 *loop_start = hd_animation_loop_start(binding, instance, &phase);
    QUATF previous = {0}, current = {0};
    for (uint32 component = 0; component < 4; ++component)
    {
        const uint16 *samples = instance->channel_samples[3 + 4 * source_joint + component];
        previous.v[component] = (sint16)samples[loop_start && instance->cache_frame < instance->clock.frame ? 1 : 0] / 16384.0f;
        current.v[component] = (sint16)(loop_start ? loop_start[3 + 4 * source_joint + component] : samples[1]) / 16384.0f;
    }
    QUATF orientation;
    SlerpQuatf(&previous, &current, phase, &orientation);
    uint32 kind = (geometry_model_header(hd_model_geometry(binding)).flags & 0x78u) >> 3;
    if ((kind == 1 || kind == 4) && binding->parent && !(binding->flags >> 18 & 1u))
    {
        uint32 subtype = geometry_model_header(hd_model_geometry(binding->parent)).flags >> 7 & 31u;
        if (subtype == 1 && animation_pose_rules.correction_mask >> source_joint & 1u)
        {
            const QUAT *source = &animation_pose_rules.correction[source_joint];
            QUATF correction = {source->x / 16384.0f, source->y / 16384.0f, source->z / 16384.0f, source->w / 16384.0f};
            MulQuatf(&correction, &orientation, &orientation);
        }
    }
    if (command->flags & 1u)
    {
        if ((kind == 1 || kind == 4) && source_joint == 0)
        {
            QUATF unmirrored = orientation;
            orientation = (QUATF){-unmirrored.z, -unmirrored.w, -unmirrored.x, -unmirrored.y};
        }
        else if (kind == 1 || kind == 4 || kind == 5)
        {
            orientation.x = -orientation.x;
            orientation.y = -orientation.y;
        }
        else
        {
            orientation.y = -orientation.y;
            orientation.z = -orientation.z;
        }
    }
    if (NormalizeQuatf(&orientation, &orientation) <= 0.0f)
        return 0;
    QuatMatrixf(&orientation, rotation);
    if (!row && binding->owner.kind == MODEL_OWNER_BODY && (uint16)binding->owner.actor.body->action_selection == 42)
    {
        const RIDER_ACTOR *rider = binding->owner.actor.body->rider;
        XASSERT(rider);
        float steer = (float)rider->dynamics.steer_angle;
        float frame = instance->clock.frame + (instance->clock.period ? (float)instance->clock.fraction / instance->clock.period : 0.0f);
        float last = instance->clip->frame_count ? instance->clip->frame_count - 1.0f : 0.0f;
        if (last > 0 && frame < last * 0.5f)
            steer *= 2.0f * frame / last;
        float angle = 652.0f * steer / 65536.0f * RAD12;
        float cosine = cosf(angle), sine = sinf(angle);
        MATRIXF steering = {0}, product = {0};
        IdentityMatrixf(&steering);
        steering.m[0][0] = steering.m[1][1] = cosine;
        steering.m[0][1] = sine;
        steering.m[1][0] = -sine;
        MulMatrix0f(&steering, rotation, &product);
        *rotation = product;
    }
    return 1;
}

static MATRIXF hd_model_rotation(const MODEL_BINDING *binding, uint32 row)
{
    MATRIXF rotation = {0};
    if (hd_model_full_joint(binding, row, &rotation))
        return rotation;
    if (!row && binding->owner.kind == MODEL_OWNER_TRAFFIC)
    {
        const TRAFFIC_ACTOR_CONTROL *traffic = binding->owner.actor.traffic;
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            for (uint32 column = 0; column < 3; ++column)
            {
                rotation.m[axis][column] = traffic->basis[3 * column + axis] / 4096.0f;
            }
        }
        return rotation;
    }
    const sint16 *coefficients = hd_model_local_rotation(binding, row);
    uint32 kind = (geometry_model_header(hd_model_geometry(binding)).flags & 0x78u) >> 3;
    if (kind == 2 && geometry_model_header(hd_model_geometry(binding)).piece_count >= 5 && row >= 3 && row <= 5)
    {
        const RIDER_ACTOR *rider = binding->owner.actor.rider;
        sint16 angle;
        XASSERT(binding->owner.kind == MODEL_OWNER_RIDER && rider);
        if (row == 5)
        {
            XASSERT(rider->motion.paired_rider);
            angle = (sint16)rider->motion.paired_rider->pose.wheel_angle[0];
        }
        else
            angle = (sint16)rider->pose.wheel_angle[row - 3];
        IdentityMatrixf(&rotation);
        RotMatrixXf(RAD12 * (angle & 4095), &rotation);
        return rotation;
    }
    for (uint32 axis = 0; axis < 3; ++axis)
    {
        for (uint32 column = 0; column < 3; ++column)
        {
            rotation.m[axis][column] = coefficients[3 * axis + column] / 4096.0f;
        }
    }
    return rotation;
}

static MATRIXF hd_model_world_basis(uint32 player, const uint32 words[8])
{
    MATRIXF camera, world = {0};
    sint16 coefficients[9];
    memcpy(coefficients, words, sizeof(coefficients));
    QuatMatrixf(&camera_history[player].current.orientation, &camera);
    for (uint32 row = 0; row < 3; ++row)
    {
        for (uint32 column = 0; column < 3; ++column)
        {
            for (uint32 axis = 0; axis < 3; ++axis)
            {
                world.m[row][column] += camera.m[axis][row] * coefficients[3 * axis + column] / (axis == 1 ? 3413.0f : 4096.0f);
            }
        }
    }
    return world;
}

static VECTORF hd_model_world_position(uint32 player, const sint32 view_position[3], float units)
{
    MATRIXF camera;
    VECTORF position = {camera_history[player].current.position.vx / 1024.0f, camera_history[player].current.position.vy / 1024.0f, camera_history[player].current.position.vz / 1024.0f};
    float *output[3] = {&position.vx, &position.vy, &position.vz};
    QuatMatrixf(&camera_history[player].current.orientation, &camera);
    for (uint32 row = 0; row < 3; ++row)
    {
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            *output[row] += camera.m[axis][row] * (axis == 1 ? 4096.0f / 3413.0f : 1.0f) * view_position[axis] / units;
        }
    }
    return position;
}

static void hd_model_shades(const MODEL_BINDING *binding, uint32 player, HD_MODEL_MATERIAL *material, uint8 shades[200])
{
    const GEOMETRY_MODEL *geometry = hd_model_geometry(binding);
    if (!material->gouraud)
        return;
    uint32 count;
    sint16 light[3];
    const sint16 *camera = race_views[player]->rotation.coefficients;
    memcpy(&count, geometry_model_section(geometry, 2, 0, 4), 4);
    XASSERT(count && count <= 200);
    for (uint32 axis = 0; axis < 3; ++axis)
    {
        sint64 dot = 0;
        for (uint32 row = 0; row < 3; ++row)
        {
            dot += (sint64)camera[3 * row + axis] * (sint16)sun_state.direction[row];
        }
        light[axis] = (sint16)(dot >> 12);
    }
    for (uint32 normal = 0; normal < count; ++normal)
    {
        sint16 direction[3];
        memcpy(direction, geometry_model_section(geometry, 2, 4 + normal * 8, 6), 6);
        sint32 dot = (sint32)((sint64)light[0] * direction[0] + (sint64)light[1] * direction[1] + (sint64)light[2] * direction[2]);
        sint32 shade = dot >> 19;
        shades[normal] = (uint8)(shade < 0 ? 0 : shade > 31 ? 31 : shade);
    }
    material->normal_shades = shades;
    material->normal_shade_count = count;
}

static void hd_model_prepare_world(MODEL_BINDING *binding, uint32 player, MATRIXF base, VECTORF position);

static void hd_model_prepare_children(MODEL_BINDING *binding, uint32 player, MATRIXF basis, const MATRIXF *linked_basis)
{
    GEOMETRY_MODEL_HEADER header = geometry_model_header(hd_model_geometry(binding));
    uint32 kind = (header.flags & 0x78u) >> 3;
    if ((kind == 1 || kind == 4) && header.piece_count != 17)
        return;
    float parent_units = (float)(1u << (header.flags >> 12));
    for (uint32 index = 0; index < 2; ++index)
    {
        MODEL_BINDING *child = binding->children[index].model;
        if (!child)
            continue;
        GEOMETRY_MODEL_HEADER child_header = geometry_model_header(child->geometry);
        uint32 child_kind = (geometry_model_header(hd_model_geometry(child)).flags & 0x78u) >> 3;
        float units = (float)(1u << (child_header.flags >> 12));
        MATRIXF child_basis = hd_model_world_basis(player, child->basis_words);
        VECTORF child_position;
        if (kind == 2)
        {
            MATRIXF offset_rotation = hd_model_rotation(binding, 2);
            VECTORF offset = hd_model_animation_offset(child);
            VECTORF local;
            ApplyMatrixf(&offset_rotation, &offset, &local);
            const GEOMETRY_MODEL *attachment_geometry = hd_model_geometry(binding);
            GEOMETRY_PIECE_HEADER root = geometry_piece_header(hd_model_piece(binding, 0));
            uint32 pieces = geometry_model_header(attachment_geometry).piece_count;
            uint32 slot = pieces == 3 ? 2 : pieces < 6 ? 3 : 4;
            const uint8 *attachment = geometry_model_section(attachment_geometry, 1, 4 + 8 * root.vertex_base + 8 * slot, 6);
            sint16 point[3];
            memcpy(point, attachment, sizeof(point));
            float attachment_units = (float)(1u << (geometry_model_header(attachment_geometry).flags >> 12));
            local.vx += point[0] / attachment_units;
            local.vy += point[1] / attachment_units;
            local.vz += point[2] / attachment_units;
            ApplyMatrixf(&basis, &local, &child_position);
            child_position.vx += binding->display_position.x;
            child_position.vy += binding->display_position.y;
            child_position.vz += binding->display_position.z;
            child_basis = *linked_basis;
        }
        else if (index == 0 && linked_basis)
        {
            child_basis = *linked_basis;
            if (child_kind == 5 && child->transform_mode == 1)
            {
                /* Linked translations are already world/1024, independent of the OG parent LOD */
                child_position = (VECTORF){child_basis.t[0], child_basis.t[1], child_basis.t[2]};
                float attachment_scale = (float)(1u << (geometry_model_header(hd_model_geometry(child)).flags >> 12)) / parent_units;
                for (uint32 row = 0; row < 3; ++row)
                {
                    for (uint32 column = 0; column < 3; ++column)
                    {
                        child_basis.m[row][column] *= attachment_scale;
                    }
                }
            }
            else
                child_position = (VECTORF){child->display_position.x / units, child->display_position.y / units, child->display_position.z / units};
        }
        else if (child->transform_mode == 1)
        {
            if (child_kind == 5)
            {
                sint32 view[3];
                memcpy(view, child->basis_words + 5, sizeof(view));
                child_position = hd_model_world_position(player, view, units);
            }
            else
                child_position = (VECTORF){child->display_position.x / units, child->display_position.y / units, child->display_position.z / units};
        }
        else
        {
            IdentityMatrixf(&child_basis);
            if (child->transform_mode == 3)
            {
                for (uint32 row = 0; row < 3; ++row)
                {
                    for (uint32 column = 0; column < 3; ++column)
                    {
                        child_basis.m[row][column] = child->basis_coefficients[3 * row + column] / 4096.0f;
                    }
                }
                child_position = (VECTORF){(float)child->display_position.x, (float)child->display_position.y, (float)child->display_position.z};
                if (child->render_flags & 4u)
                {
                    VECTORF local = hd_model_animation_offset(child), offset;
                    ApplyMatrixf(&child_basis, &local, &offset);
                    child_position.vx += offset.vx;
                    child_position.vy += offset.vy;
                    child_position.vz += offset.vz;
                }
            }
            else
                child_position = hd_model_owner_position(child);
        }
        hd_model_prepare_world(child, player, child_basis, child_position);
    }
}

static void hd_model_prepare_world(MODEL_BINDING *binding, uint32 player, MATRIXF base, VECTORF position)
{
    HD_MODEL_VIEW *view = hd_model_view(binding, player);
    view->scene_id = hd_model_scene_id(binding);
    view->depth_buckets = scene_render.depth_buckets;
    view->ot_words = packet_queue.ot_words;
    GEOMETRY_MODEL_HEADER header = geometry_model_header(hd_model_geometry(binding));
    uint32 kind = (header.flags & 0x78u) >> 3;
    float units = (float)(1u << (header.flags >> 12));
    MATRIXF stack[7] = {0}, linked = {0};
    MATRIXF rotation = hd_model_rotation(binding, 0), root = {0}, child_rotation;
    sint32 top = 2;
    uint32 first_run = 0, runs = 0, piece = 1, linked_valid = 0;
    const uint32 *commands = model_render_program(kind, header.piece_count, &first_run, &runs);
    MulMatrix0f(&base, &rotation, &root);
    child_rotation = root;
    root.t[0] = position.vx;
    root.t[1] = position.vy;
    root.t[2] = position.vz;
    float width_scale = (sint16)(binding->scale >> 4) / 4096.0f;
    if (binding->scale != 0x10000)
    {
        for (uint32 row = 0; row < 3; ++row)
        {
            root.m[row][0] *= width_scale;
        }
    }
    stack[2] = root;
    view->poses[0] = root;
    for (uint32 run = 0; run < runs; ++run)
    {
        for (uint32 item = 0; item < first_run; ++item)
        {
            uint32 command = *commands++;
            uint32 source_piece = command >> 13 & 31;
            sint32 translation_slot = top + (sint32)(command & 3);
            sint32 rotation_slot = translation_slot + (sint32)(command >> 2 & 3);
            sint32 output_slot = rotation_slot - (sint32)(command >> 8 & 3);
            XASSERT(source_piece < piece && piece < view->bone_count);
            XASSERT(translation_slot >= 0 && translation_slot < 7 && rotation_slot > 0 && rotation_slot < 7 && output_slot >= 0 && output_slot < 7);
            GEOMETRY_PIECE_HEADER source_header = geometry_piece_header(hd_model_piece(binding, source_piece));
            uint32 vertex = source_header.vertex_base + (command >> 10 & 7);
            sint16 source[3];
            memcpy(source, geometry_model_vertices(hd_model_geometry(binding), vertex, 1), sizeof(source));
            VECTORF local = {source[0] / units, source[1] / units, source[2] / units}, anchor;
            RotTransf(&view->poses[source_piece], &local, &anchor);
            stack[translation_slot].t[0] = anchor.vx;
            stack[translation_slot].t[1] = anchor.vy;
            stack[translation_slot].t[2] = anchor.vz;
            rotation = hd_model_rotation(binding, command >> 23 & 31);
            memcpy(stack[rotation_slot].m, rotation.m, sizeof(rotation.m));
            MATRIXF product = {0};
            MulMatrix0f(&stack[rotation_slot - 1], &stack[rotation_slot], &product);
            memcpy(stack[output_slot].m, product.m, sizeof(product.m));
            top = rotation_slot - (sint32)(command >> 4 & 3);
            XASSERT(top >= 0 && top < 7);
            view->poses[piece++] = stack[top];
            top -= (sint32)(command >> 6 & 3);
        }
        uint32 command = *commands;
        if ((command & 3) == 3)
        {
            ++commands;
            if (binding->children[0].model && binding->children[0].kind == (command >> 18 & 31))
            {
                linked = stack[top];
                linked_valid = 1;
            }
            first_run = command >> 13 & 31;
            top -= (sint32)(command >> 6 & 3);
        }
    }
    XASSERT(piece == view->bone_count);
    for (piece = 0; piece < view->bone_count; ++piece)
    {
        hd_model_store(binding, player, piece, view->poses[piece]);
    }
    view->pose_step = model_step;
    HD_MODEL_MATERIAL material;
    uint32 cluts[40];
    uint8 shades[200];
    MODEL_BINDING material_source = *binding;
    material_source.geometry = hd_model_geometry(binding);
    model_render_material(&material_source, &material, cluts);
    hd_model_shades(binding, player, &material, shades);
    hd_model_material(binding, player, &material);
    if (kind == 2)
    {
        linked = stack[top];
        linked_valid = 1;
    }
    hd_model_prepare_children(binding, player, child_rotation, linked_valid ? &linked : NULL);
}

void hd_model_prepare(MODEL_BINDING *binding, uint32 player, const uint32 view_words[8], const sint32 world_position[3])
{
    if (!complete_frame.build_mode || !complete_frame.next_world)
        return;
    if (binding->hd && binding->hd->views[player].geometry == hd_model_geometry(binding) && binding->hd->views[player].pose_step == model_step)
        return;
    MATRIXF basis;
    if (binding->owner.kind == MODEL_OWNER_TRAFFIC && !binding->parent)
    {
        /* Traffic has a full world-space basis before OG chooses its LOD representation */
        IdentityMatrixf(&basis);
        hd_model_prepare_world(binding, player, basis, hd_model_owner_position(binding));
        return;
    }
    if (binding->transform_mode == 1)
        basis = hd_model_world_basis(player, view_words);
    else
        IdentityMatrixf(&basis);
    if (binding->transform_mode == 3)
    {
        MATRIXF local = {0}, product = {0};
        for (uint32 row = 0; row < 3; ++row)
        {
            for (uint32 column = 0; column < 3; ++column)
            {
                local.m[row][column] = binding->basis_coefficients[3 * row + column] / 4096.0f;
            }
        }
        MulMatrix0f(&basis, &local, &product);
        basis = product;
    }
    float units = (float)(1u << (geometry_model_header(binding->geometry).flags >> 12));
    VECTORF position;
    if (world_position)
        position = (VECTORF){world_position[0] / units, world_position[1] / units, world_position[2] / units};
    else if (binding->transform_mode == 0)
        position = hd_model_owner_position(binding);
    else
        position = hd_model_world_position(player, binding->view_position.values, units);
    if (binding->transform_mode == 3 && (binding->render_flags & 4u))
    {
        VECTORF animated = hd_model_animation_offset(binding), correction;
        animated.vx -= binding->local_offset[0] / 16.0f;
        animated.vy -= binding->local_offset[1] / 16.0f;
        animated.vz -= binding->local_offset[2] / 16.0f;
        ApplyMatrixf(&basis, &animated, &correction);
        position.vx += correction.vx;
        position.vy += correction.vy;
        position.vz += correction.vz;
    }
    hd_model_prepare_world(binding, player, basis, position);
}

void hd_model_prepare_distant(MODEL_BINDING *binding, uint32 player)
{
    if (!complete_frame.build_mode || !complete_frame.next_world || binding->parent)
        return;
    if (binding->hd && binding->hd->views[player].pose_step == model_step)
        return;
    /* Capture current world owners without publishing OG visibility or selecting its LOD */
    MATRIXF basis;
    IdentityMatrixf(&basis);
    VECTORF position;
    if (binding->transform_mode == 3 && binding->owner.kind != MODEL_OWNER_TRAFFIC)
    {
        for (uint32 row = 0; row < 3; ++row)
        {
            for (uint32 column = 0; column < 3; ++column)
            {
                basis.m[row][column] = binding->basis_coefficients[3 * row + column] / 4096.0f;
            }
        }
        position = (VECTORF){(float)binding->display_position.x, (float)binding->display_position.y, (float)binding->display_position.z};
        if (binding->render_flags & 4u)
        {
            VECTORF local = hd_model_animation_offset(binding), offset;
            ApplyMatrixf(&basis, &local, &offset);
            position.vx += offset.vx;
            position.vy += offset.vy;
            position.vz += offset.vz;
        }
    }
    else
        position = hd_model_owner_position(binding);
    hd_model_prepare_world(binding, player, basis, position);
}

static VID_MATERIAL *shadow_materials[2][HD_PASS_COUNT];

static void hd_shadow_begin(MODEL_BINDING *binding, uint32 player, uint32 count)
{
    if (!complete_frame.build_mode)
        return;
    HD_MODEL_VIEW *view = hd_model_view(binding, player);
    if (view->shadow_count != count)
    {
        XASSERT(count <= UINT32_MAX / (6u * sizeof(VID_VERTEX3D)));
        free(view->shadows);
        vid_mesh_free(view->shadow_mesh);
        view->shadows = count ? calloc(count, sizeof(*view->shadows)) : NULL;
        view->shadow_mesh = count ? vid_mesh_create_3d(count * 6u) : NULL;
        view->shadow_count = count;
        XASSERT(!count || (view->shadows && view->shadow_mesh));
    }
}

static HD_SHADOW_QUAD *hd_shadow_store(MODEL_BINDING *binding, uint32 player, uint32 face, const VECTORF world[4])
{
    HD_MODEL_VIEW *view = hd_model_view(binding, player);
    XASSERT(face < view->shadow_count);
    HD_SHADOW_QUAD *shadow = &view->shadows[face];
    uint32 seed = shadow->epoch != model_epoch || shadow->step + 1 != model_step;
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        shadow->previous[corner] = seed ? world[corner] : shadow->current[corner];
        shadow->current[corner] = world[corner];
    }
    shadow->step = model_step;
    shadow->epoch = model_epoch;
    return shadow;
}

static VID_MATERIAL *hd_shadow_material(uint32 mask, uint32 pass)
{
    XASSERT(mask < 2 && pass < HD_PASS_COUNT);
    if (!shadow_materials[mask][pass])
    {
        VID_MATERIAL *material = vid_mat_create();
        XASSERT(material);
        VID_MATERIAL_DATA *data = vid_mat_data(material);
        *data = *vid_mat_read(render_resources.world[pass]);
        data->shader = render_resources.effect_shader;
        data->depth_write = 0;
        /* Separate the receiver-coincident decal by one slope and depth resolution unit */
        data->depth_bias_slope = -1;
        data->depth_bias_units = -1;
        data->mask = mask ? (VID_MASK_TEST_CLEAR | VID_MASK_WRITE_SET) : 0;
        vid_mat_commit(material);
        shadow_materials[mask][pass] = material;
    }
    return shadow_materials[mask][pass];
}

static sint32 hd_shadows_draw(uint32 player, float phase, const float uniforms[32])
{
    if (actor_shadows.ready)
        return 1;
    vid_uniforms(uniforms, 8);
    for (struct HD_MODEL_STATE *state = model_states; state; state = state->next)
    {
        HD_MODEL_VIEW *view = &state->views[player];
        uint32 count = 0;
        if (!view->shadow_mesh)
            continue;
        VID_VERTEX3D *vertices = vid_mesh_data_3d(view->shadow_mesh);
        for (uint32 face = 0; face < view->shadow_count; ++face)
        {
            const HD_SHADOW_QUAD *shadow = &view->shadows[face];
            if (shadow->step != model_step || shadow->epoch != model_epoch)
                continue;
            static const uint32 corners[6] = {0, 1, 2, 1, 3, 2};
            for (uint32 vertex = 0; vertex < 6; ++vertex)
            {
                uint32 corner = corners[vertex];
                const VECTORF *previous = &shadow->previous[corner], *current = &shadow->current[corner];
                VID_VERTEX3D *output = &vertices[count++];
                *output = (VID_VERTEX3D){0};
                output->pos[0] = previous->vx + (current->vx - previous->vx) * phase;
                output->pos[1] = previous->vy + (current->vy - previous->vy) * phase;
                output->pos[2] = previous->vz + (current->vz - previous->vz) * phase;
                output->pos[3] = 1;
                output->uv[0] = shadow->uv[corner].u;
                output->uv[1] = shadow->uv[corner].v;
                output->color[0] = (float)(shadow->color & 255u);
                output->color[1] = (float)(shadow->color >> 8 & 255u);
                output->color[2] = (float)(shadow->color >> 16 & 255u);
                output->color[3] = 255;
                output->extra[0] = (float)shadow->page;
                output->extra[1] = (float)shadow->clut;
                output->extra[2] = (float)(shadow->textured ? 7u : 4u);
                output->extra[3] = (float)shadow->mask;
            }
        }
        if (!count)
            continue;
        vid_mesh_commit(view->shadow_mesh);
        for (uint32 first = 0; first < count;)
        {
            uint32 textured = ((uint32)vertices[first].extra[2] & 1u) != 0, mask = (uint32)vertices[first].extra[3];
            uint32 end = first + 6;
            if (!textured)
            {
                /* Masked flat faces share one subtractive pass and retain their triangle order */
                while (end < count && vertices[end].extra[2] == 4.0f && vertices[end].extra[3] == (float)mask)
                {
                    end += 6;
                }
            }
            uint32 passes[2] = {textured ? HD_PASS_CUTOUT : HD_PASS_SUBTRACT, HD_PASS_HALF + ((uint32)vertices[first].extra[0] >> 5 & 3u)};
            for (uint32 part = 0; part < (textured ? 2u : 1u); ++part)
            {
                uint32 pass = passes[part];
                vid_pass(hd_shadow_material(mask, pass));
                if (!vid_submit(view->shadow_mesh, NULL, first, end - first))
                    return 0;
            }
            first = end;
        }
    }
    return 1;
}

static void hd_model_palette_update(HD_MODEL_VIEW *view, float phase)
{
    uint32 bone;
    if (!view->palette)
    {
        view->palette = vid_tex_create_fmt(3, view->bone_count, VID_RGBA32F);
        view->material = vid_mat_create();
        XASSERT(view->palette && view->material);
        VID_MATERIAL_DATA *data = vid_mat_data(view->material);
        *data = *vid_mat_read(render_resources.world[HD_PASS_OPAQUE]);
        data->shader = render_resources.model_shader;
        data->aux[0] = view->palette;
        data->aux_filter[0] = VID_FILTER_NEAREST;
        vid_mat_commit(view->material);
    }
    float *palette = (float *)vid_tex_data(view->palette);
    for (bone = 0; bone < view->bone_count; ++bone)
    {
        MATRIXF world = hd_model_interpolate_bone(&view->bones[bone], phase);
        for (uint32 row = 0; row < 3; ++row)
        {
            for (uint32 column = 0; column < 3; ++column)
            {
                palette[bone * 12 + row * 4 + column] = world.m[row][column];
            }
            palette[bone * 12 + row * 4 + 3] = world.t[row];
        }
    }
    vid_tex_commit(view->palette);
}

static sint32 hd_models_draw(uint32 player, float phase, const float camera_uniforms[32])
{
    struct HD_MODEL_STATE *state;
    vid_uniforms(camera_uniforms, 8);
    for (state = model_states; state; state = state->next)
    {
        HD_MODEL_VIEW *view = &state->views[player];
        if (view->step != model_step || !view->indices || !hd_model_scene_visible(view, player))
            continue;
        hd_model_palette_update(view, phase);
        vid_pass(view->material);
        if (!vid_submit(view->mesh, view->elements, 0, view->indices))
            return 0;
    }
    return 1;
}

static MODEL_BINDING *hd_actor_shadow_root(MODEL_BINDING *binding)
{
    while (binding->parent)
    {
        binding = binding->parent;
    }
    return binding;
}

static uint32 hd_actor_shadow_kind(const MODEL_BINDING *binding)
{
    return (binding->flags >> 5 & 3u) != 1u && (binding->owner.kind == MODEL_OWNER_RIDER || binding->owner.kind == MODEL_OWNER_BODY || binding->owner.kind == MODEL_OWNER_AMBIENT || binding->owner.kind == MODEL_OWNER_TRAFFIC || binding->owner.kind == MODEL_OWNER_PASSING);
}

static void hd_actor_shadow_projection(MATRIXF *projection, VECTORF center, VECTORF sun, float radius)
{
    float length = sqrtf(sun.vx * sun.vx + sun.vy * sun.vy + sun.vz * sun.vz);
    XASSERT(length > 0 && radius > 0);
    /* Native direction follows light rays; project_pos points back toward the sun */
    VECTORF ray = {sun.vx / length, sun.vy / length, sun.vz / length};
    VECTORF right = {ray.vz, 0, -ray.vx};
    length = hypotf(right.vx, right.vz);
    if (length < 0.0001f)
        right = (VECTORF){1, 0, 0};
    else
    {
        right.vx /= length;
        right.vz /= length;
    }
    VECTORF up = {ray.vy * right.vz, ray.vz * right.vx - ray.vx * right.vz, -ray.vy * right.vx};
    VECTORF basis[3] = {right, up, ray};
    for (uint32 row = 0; row < 3; ++row)
    {
        float extent = row == 2 ? radius * 4 : radius;
        float offset = basis[row].vx * center.vx + basis[row].vy * center.vy + basis[row].vz * center.vz;
        if (row < 2)
        {
            float texel = 2 * radius / HD_ACTOR_SHADOW_SIZE;
            offset = floorf(offset / texel + 0.5f) * texel;
        }
        projection->m[row][0] = basis[row].vx / extent;
        projection->m[row][1] = basis[row].vy / extent;
        projection->m[row][2] = basis[row].vz / extent;
        projection->t[row] = -offset / extent;
    }
}

static void hd_actor_shadow_region(const HD_POSE *camera, uint32 cascade, VECTORF *center, float *radius)
{
    MATRIXF rotation;
    XASSERT(cascade < HD_ACTOR_SHADOW_CASCADES);
    QuatMatrixf(&camera->orientation, &rotation);
    /* Fixed world/1024 footprints retain texel density while the camera moves */
    *radius = cascade == 0 ? 512.0f : 4096.0f;
    center->vx = camera->position.vx / 1024.0f + rotation.m[2][0] * *radius * 0.5f;
    center->vy = camera->position.vy / 1024.0f + rotation.m[2][1] * *radius * 0.5f;
    center->vz = camera->position.vz / 1024.0f + rotation.m[2][2] * *radius * 0.5f;
}

static sint32 hd_actor_shadows_capture(float phase)
{
    actor_shadows.ready = 0;
    memset(actor_shadows.count, 0, sizeof(actor_shadows.count));
    VECTORF sun = {(float)(sint16)sun_state.direction[0], (float)(sint16)sun_state.direction[1], (float)(sint16)sun_state.direction[2]};
    if (sun.vx == 0 && sun.vy == 0 && sun.vz == 0)
    {
        actor_shadows.ready = 1;
        return 1;
    }
    hd_resources_init();
    hd_vram_update();
    if (!actor_shadows.shader)
    {
        /* Use the same articulated vertices and nearest cutout coverage as color */
        actor_shadows.shader = vid_shader_create(actor_shadow_vertex_source, psx_fragment_source);
        XASSERT(actor_shadows.shader);
    }
    /* Upload all immutable-per-view palettes before recording any depth submissions */
    for (struct HD_MODEL_STATE *state = model_states; state; state = state->next)
    {
        for (uint32 player = 0; player < complete_frame.views; ++player)
        {
            HD_MODEL_VIEW *view = &state->views[player];
            if (view->step == model_step && view->indices)
                hd_model_palette_update(view, phase);
        }
    }
    float *records = (float *)vid_tex_data(actor_shadows.records);
    memset(records, 0, 16u * HD_ACTOR_SHADOW_CASCADES * CAMERA_COUNT * sizeof(*records));
    uint32 started = 0;
    for (uint32 player = 0; player < complete_frame.views; ++player)
    {
        HD_POSE camera;
        hd_pose_interpolate(&camera_history[player].previous, &camera_history[player].current, phase, &camera);
        for (uint32 cascade = 0; cascade < HD_ACTOR_SHADOW_CASCADES; ++cascade)
        {
            uint32 layer = player * HD_ACTOR_SHADOW_CASCADES + cascade;
            MATRIXF projection;
            VECTORF center;
            float radius;
            hd_actor_shadow_region(&camera, cascade, &center, &radius);
            hd_actor_shadow_projection(&projection, center, sun, radius);
            if (!started && !vid_begin(0, 0, 0))
                return 0;
            sint32 selected = started ? vid_target_next_part(layer) : vid_target_select_depth_layer(actor_shadows.depth, layer);
            started = 1;
            if (!selected)
            {
                vid_cancel();
                return 0;
            }
            vid_viewport((VID_RECT){0, 0, HD_ACTOR_SHADOW_SIZE, HD_ACTOR_SHADOW_SIZE});
            float uniforms[32] = {0};
            for (uint32 row = 0; row < 3; ++row)
            {
                memcpy(uniforms + row * 4, projection.m[row], sizeof(float) * 3);
                uniforms[row * 4 + 3] = projection.t[row];
                memcpy(records + layer * 16 + row * 4, uniforms + row * 4, sizeof(float) * 4);
            }
            vid_uniforms(uniforms, 8);
            for (struct HD_MODEL_STATE *state = model_states; state; state = state->next)
            {
                HD_MODEL_VIEW *view = &state->views[player];
                if (view->step != model_step || !view->indices || !hd_actor_shadow_kind(hd_actor_shadow_root(state->owner)) || !hd_model_scene_visible(view, player))
                    continue;
                if (!view->depth_material)
                {
                    view->depth_material = vid_mat_create();
                    XASSERT(view->depth_material);
                    VID_MATERIAL_DATA *data = vid_mat_data(view->depth_material);
                    data->texture = render_resources.vram;
                    data->shader = actor_shadows.shader;
                    data->aux[0] = view->palette;
                    data->depth_test = data->depth_write = 1;
                    data->params[1] = data->params[2] = 1;
                    vid_mat_commit(view->depth_material);
                }
                vid_pass(view->depth_material);
                if (!vid_submit(view->mesh, view->elements, 0, view->indices))
                {
                    vid_cancel();
                    return 0;
                }
            }
            ++actor_shadows.count[player];
        }
    }
    if (started && !vid_end())
        return 0;
    vid_tex_commit(actor_shadows.records);
    actor_shadows.ready = 1;
    return 1;
}

typedef struct HD_LIGHT_RANGE
{
    uint32 first, count, textured, opaque;
} HD_LIGHT_RANGE;

typedef struct HD_LIGHT_MESH
{
    VID_GEOMETRY *mesh;
    HD_LIGHT_RANGE ranges[2 * FLARE_FACE_COUNT + FLARE_DESCRIPTOR_COUNT * 8];
    uint32 vertices, ranges_count;
} HD_LIGHT_MESH;

typedef struct HD_SUN_VIEW
{
    SUN_STATE source;
    FLARE_DESCRIPTOR descriptors[FLARE_DESCRIPTOR_COUNT];
    HD_LIGHT_MESH background, foreground;
    HD_FLARES *flares;
    VID_TEXTURE *visibility;
    VID_MATERIAL *materials[HD_PASS_COUNT];
    uint32 scale, visible;
    uint64 step, epoch;
    VID_RECT viewport;
    float x, y, width, height, projection;
} HD_SUN_VIEW;

static HD_SUN_VIEW sun_views[CAMERA_COUNT];
static uint64 sun_presentation_stamp = 1;

static void hd_sun_invalidate_samples(uint32 player)
{
    hd_flares_reset(sun_views[player].flares);
    sun_views[player].visibility = NULL;
}

static void hd_sun_histories_freeze(uint64 previous_epoch)
{
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        HD_SUN_VIEW *sun = &sun_views[player];
        if (sun->step == model_step && sun->epoch == previous_epoch)
            sun->epoch = model_epoch;
        hd_sun_invalidate_samples(player);
    }
}

static void hd_sun_viewport(uint32 player, VID_RECT viewport)
{
    const VID_RECT *previous = &sun_views[player].viewport;
    if (previous->x != viewport.x || previous->y != viewport.y || previous->w != viewport.w || previous->h != viewport.h)
        hd_sun_invalidate_samples(player);
    sun_views[player].viewport = viewport;
}

static void hd_drawable_changed(sint32 width, sint32 height)
{
    if (complete_frame.drawable_width == width && complete_frame.drawable_height == height)
        return;
    complete_frame.drawable_width = width;
    complete_frame.drawable_height = height;
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        hd_sun_invalidate_samples(player);
    }
}

void hd_sun_capture(const uint16 position[4], uint32 player)
{
    XASSERT(player < CAMERA_COUNT);
    if (!complete_frame.build_mode)
        return;
    HD_SUN_VIEW *view = &sun_views[player];
    view->source = sun_state;
    memcpy(view->source.project_pos, position, sizeof(view->source.project_pos));
    XASSERT(lens_flare.descriptors);
    memcpy(view->descriptors, lens_flare.descriptors, sizeof(view->descriptors));
    view->scale = lens_flare.scale;
    view->projection = (float)race_views[player]->projection_distance;
    view->step = model_step;
    view->epoch = model_epoch;
}

static void hd_light_begin(HD_LIGHT_MESH *mesh, uint32 vertices)
{
    if (!mesh->mesh)
        mesh->mesh = vid_mesh_create_2d(vertices);
    XASSERT(mesh->mesh);
    mesh->vertices = mesh->ranges_count = 0;
}

static void hd_light_quad(HD_LIGHT_MESH *mesh, const float xy[8], const uint32 colors[4], sint32 texture, uint32 opaque)
{
    static const uint32 corners[6] = {0, 1, 2, 1, 3, 2};
    HD_LIGHT_RANGE *range = &mesh->ranges[mesh->ranges_count++];
    XASSERT(mesh->ranges_count <= sizeof(mesh->ranges) / sizeof(mesh->ranges[0]));
    *range = (HD_LIGHT_RANGE){mesh->vertices, 6, texture >= 0, opaque};
    VID_VERTEX2D *vertices = vid_mesh_data_2d(mesh->mesh);
    for (uint32 vertex = 0; vertex < 6; ++vertex)
    {
        uint32 corner = corners[vertex], color = colors[corner];
        VID_VERTEX2D *output = &vertices[mesh->vertices++];
        *output = (VID_VERTEX2D){0};
        output->pos[0] = xy[corner * 2];
        output->pos[1] = xy[corner * 2 + 1];
        output->pos[3] = 1;
        output->color[0] = (uint8)color;
        output->color[1] = (uint8)(color >> 8);
        output->color[2] = (uint8)(color >> 16);
        output->color[3] = 255;
        output->alpha = 1;
        output->tex[2] = 4;
        if (texture >= 0)
        {
            XASSERT((uint32)texture < EFFECT_TEXTURE_COUNT);
            const EFFECT_TEXTURE *source = &effect_textures[texture];
            output->tex[0] = (uint16)(source->tpage & 0xFF9Fu) | 0x20u;
            output->tex[1] = source->clut[0];
            output->tex[2] = 5;
            output->uv[0] = (float)(uint8)(source->u + ((corner >> 1) ? source->w - 1 : 0));
            output->uv[1] = (float)(uint8)(source->v + ((corner & 1u) ? 0 : source->h - 1));
        }
    }
}

static sint32 hd_light_submit(HD_LIGHT_MESH *mesh, float width, float height)
{
    if (!mesh->vertices)
        return 1;
    vid_mesh_commit(mesh->mesh);
    float uniforms[4] = {2.0f / width, -2.0f / height, -1, 1};
    vid_uniforms(uniforms, 1);
    for (uint32 index = 0; index < mesh->ranges_count; ++index)
    {
        const HD_LIGHT_RANGE *range = &mesh->ranges[index];
        vid_pass(render_resources.ui[range->opaque ? HD_PASS_OPAQUE : (range->textured ? HD_PASS_CUTOUT : HD_PASS_ADD)]);
        if (!vid_submit(mesh->mesh, NULL, range->first, range->count))
            return 0;
        if (range->textured && !range->opaque)
        {
            vid_pass(render_resources.ui[HD_PASS_ADD]);
            if (!vid_submit(mesh->mesh, NULL, range->first, range->count))
                return 0;
        }
    }
    return 1;
}

static void hd_light_rect(HD_LIGHT_MESH *mesh, float x, float y, float width, float height, uint32 color, sint32 texture)
{
    const float xy[8] = {x - width, y + height, x + width, y + height, x - width, y - height, x + width, y - height};
    const uint32 colors[4] = {color, color, color, color};
    hd_light_quad(mesh, xy, colors, texture, 0);
}

static VECTORF hd_light_center(const HD_SUN_VIEW *sun)
{
    float depth = fminf(4.0f * sun->projection, 2896.0f);
    XASSERT(depth > 0);
    float focal = scene_views[sun - sun_views].focal;
    return (VECTORF){sun->width * 0.5f + 4.0f * (sun->x - sun->width * 0.5f) * focal / depth, sun->height * 0.5f + 4.0f * (sun->y - sun->height * 0.5f) * focal / depth, depth};
}

static void hd_light_mesh(HD_LIGHT_MESH *mesh, const HD_SUN_VIEW *sun, float angle, float x_scale, float y_scale, uint32 color, uint32 fan)
{
    float sine = sinf(angle * RAD12), cosine = cosf(angle * RAD12);
    VECTORF center = hd_light_center(sun);
    float depth = center.vz, center_x = center.vx, center_y = center.vy;
    float focal = scene_views[sun - sun_views].focal;
    for (uint32 face = 0; face < FLARE_FACE_COUNT; ++face)
    {
        float xy[8];
        uint32 indices[4] = {(uint32)flare_mesh_indices[fan ? 4 : 0][face], 0, (uint32)flare_mesh_indices[fan ? 3 : 2][face], (uint32)flare_mesh_indices[fan ? 3 : 1][face]};
        const uint32 colors[4] = {0, color, 0, 0};
        for (uint32 corner = 0; corner < 4; ++corner)
        {
            if (corner == 1)
            {
                xy[corner * 2] = sun->x;
                xy[corner * 2 + 1] = sun->y;
                continue;
            }
            const FLARE_VERTEX *source = &flare_vertices[indices[corner]];
            float x = (float)(sint16)source->coord[0], y = (float)(sint16)source->coord[1];
            xy[corner * 2] = center_x + (x * cosine - y * sine) * x_scale / 4096.0f * focal / depth;
            xy[corner * 2 + 1] = center_y + (x * sine + y * cosine) * y_scale / 4096.0f * focal / depth;
        }
        uint32 first = mesh->vertices;
        hd_light_quad(mesh, xy, colors, -1, 0);
        if (mesh == &sun->foreground)
        {
            VID_VERTEX2D *vertices = vid_mesh_data_2d(mesh->mesh);
            for (uint32 vertex = 0; vertex < 6; ++vertex)
            {
                vertices[first + vertex].pos[2] = vertex == 1 || vertex == 3 ? 2.0f : 1.0f;
            }
        }
    }
}

static sint32 hd_sun_background(uint32 player, const MATRIXF *camera, const float uniforms[32])
{
    HD_SUN_VIEW *sun = &sun_views[player];
    sun->visible = 0;
    if (sun->step != model_step || sun->epoch != model_epoch)
        return 1;
    VECTORF direction = {(float)(sint16)sun->source.project_pos[0], (float)(sint16)sun->source.project_pos[1], (float)(sint16)sun->source.project_pos[2]}, view;
    ApplyMatrixf(camera, &direction, &view);
    if (view.vz <= 0.0f)
        return 1;
    sun->width = 2.0f * scene_views[player].focal / uniforms[12];
    sun->height = scene_views[player].height;
    sun->x = (1.0f + view.vx / view.vz * uniforms[12] + uniforms[16]) * sun->width * 0.5f;
    sun->y = (1.0f + view.vy / view.vz * uniforms[13] - uniforms[17]) * sun->height * 0.5f;
    hd_light_begin(&sun->background, (1 + FLARE_FACE_COUNT) * 6);
    if (sun->source.flags & 1u)
        hd_light_rect(&sun->background, sun->x, sun->y, 16, 13, sun->source.color, 7);
    else
        hd_light_mesh(&sun->background, sun, 0, 1024, 1024, sun->source.color, 1);
    if (!(sun->source.flags & 4u))
    {
        const float xy[8] = {sun->x - 2, sun->y - 2, sun->x + 3, sun->y - 2, sun->x - 2, sun->y + 3, sun->x + 3, sun->y + 3};
        const uint32 colors[4] = {0xffffff, 0xffffff, 0xffffff, 0xffffff};
        hd_light_quad(&sun->background, xy, colors, -1, 1);
        sun->visible = 1;
    }
    return hd_light_submit(&sun->background, sun->width, sun->height);
}

static sint32 hd_sun_resolve(uint32 player, VID_TEXTURE *world, sint32 width, sint32 height, uint32 hold)
{
    HD_SUN_VIEW *sun = &sun_views[player];
    sun->visibility = NULL;
    if (!sun->visible || sun->epoch != model_epoch)
    {
        hd_sun_invalidate_samples(player);
        return 1;
    }
    if (!sun->flares)
    {
        HD_FLARES_CONFIG config = {.mode = HD_FLARES_GPU, .width = 1, .height = 1, .format = VID_RGBA8, .shader = render_resources.flare_resolve_shader, .history_aux = 7};
        sun->flares = hd_flares_create(&config);
        XASSERT(sun->flares);
    }
    const VID_RECT *view = &sun->viewport;
    float uniforms[12] = {sun->x, sun->y, sun->width, sun->height, (float)view->x, (float)view->y, (float)view->w, (float)view->h, (float)width, (float)height, 0, 0};
    HD_FLARES_FRAME frame = {.stamp = sun_presentation_stamp, .hold = (sint32)hold, .texture = world, .uniforms = uniforms, .uniform_vectors = 3};
    HD_FLARES_RESULT result;
    if (!hd_flares_resolve(sun->flares, &frame, &result))
        return 0;
    if (result.updated)
        sun->visibility = result.previous_ready ? result.previous : NULL;
    else
        sun->visibility = result.ready ? result.current : NULL;
    return 1;
}

static sint32 hd_sun_submit(HD_SUN_VIEW *sun)
{
    HD_LIGHT_MESH *mesh = &sun->foreground;
    vid_mesh_commit(mesh->mesh);
    VECTORF center = hd_light_center(sun);
    float uniforms[8] = {2.0f / sun->width, -2.0f / sun->height, -1, 1, center.vx, center.vy, 0, 0};
    vid_uniforms(uniforms, 2);
    for (uint32 pass = 0; pass < HD_PASS_COUNT; ++pass)
    {
        if (!sun->materials[pass])
        {
            sun->materials[pass] = vid_mat_create();
            XASSERT(sun->materials[pass]);
        }
        VID_MATERIAL_DATA *data = vid_mat_data(sun->materials[pass]);
        *data = *vid_mat_read(render_resources.ui[pass]);
        data->shader = render_resources.flare_shader;
        data->aux[0] = sun->visibility;
        vid_mat_commit(sun->materials[pass]);
    }
    for (uint32 index = 0; index < mesh->ranges_count; ++index)
    {
        const HD_LIGHT_RANGE *range = &mesh->ranges[index];
        uint32 passes[2] = {range->textured ? HD_PASS_CUTOUT : HD_PASS_ADD, HD_PASS_ADD};
        for (uint32 part = 0; part < (range->textured ? 2u : 1u); ++part)
        {
            uint32 pass = passes[part];
            vid_pass(sun->materials[pass]);
            if (!vid_submit(mesh->mesh, NULL, range->first, range->count))
                return 0;
        }
    }
    return 1;
}

static sint32 hd_sun_foreground(uint32 player)
{
    HD_SUN_VIEW *sun = &sun_views[player];
    if (!sun->visible || sun->epoch != model_epoch || !sun->visibility)
        return 1;
    hd_light_begin(&sun->foreground, (2 * FLARE_FACE_COUNT + FLARE_DESCRIPTOR_COUNT * 8) * 6);
    for (sint32 index = 8; index >= ((sun->source.flags & 2u) ? 0 : 1); --index)
    {
        const FLARE_DESCRIPTOR *record = &sun->descriptors[index];
        float weight = (sint32)record->position_weight / 65536.0f;
        float width = (float)sun->scale * record->size_scale / 65536.0f, height = width * (3413.0f / 4096.0f);
        if (width < 4)
            continue;
        float x = sun->x * (1.0f - weight) + (sun->width - sun->x) * weight;
        float y = sun->y * (1.0f - weight) + (sun->height - sun->y) * weight;
        uint32 color = 0, source = index ? record->color.rgbc : sun->source.flare_command;
        for (uint32 component = 0; component < 3; ++component)
        {
            color |= (source >> (component * 8) & 255u) << (component * 8);
        }
        if (record->kind < 2)
            hd_light_rect(&sun->foreground, x, y, width, height, color, record->kind ? 6 : 7);
        else
        {
            float points[18][2];
            uint32 pieces = 0;
            if (record->kind == 2)
            {
                const float offsets[12] = {-.25f, .5f, .25f, .5f, -.5f, 0, .5f, 0, -.25f, -.5f, .25f, -.5f};
                for (uint32 vertex = 0; vertex < 6; ++vertex)
                {
                    points[vertex][0] = x + offsets[vertex * 2] * width;
                    points[vertex][1] = y + offsets[vertex * 2 + 1] * height;
                }
                pieces = 2;
            }
            else if (record->kind == 3)
            {
                for (uint32 vertex = 0; vertex < 8; ++vertex)
                {
                    points[vertex][0] = x + (sint16)flare_vertices[12 + vertex].coord[0] * width / 256.0f;
                    points[vertex][1] = y + (sint16)flare_vertices[12 + vertex].coord[1] * height / 256.0f;
                }
                pieces = 3;
            }
            else if (record->kind == 4)
            {
                for (uint32 vertex = 0; vertex < 9; ++vertex)
                {
                    const FLARE_VERTEX *rim = &flare_vertices[4 + vertex % 8];
                    for (uint32 inner = 0; inner < 2; ++inner)
                    {
                        points[vertex * 2 + inner][0] = x + (sint16)rim->coord[0] * (width - (inner ? 5.0f : 0)) / 256.0f;
                        points[vertex * 2 + inner][1] = y + (sint16)rim->coord[1] * (height - (inner ? 5.0f : 0)) / 256.0f;
                    }
                }
                pieces = 8;
            }
            for (sint32 piece = (sint32)pieces - 1; piece >= 0; --piece)
            {
                float xy[8];
                uint32 colors[4];
                for (uint32 corner = 0; corner < 4; ++corner)
                {
                    xy[corner * 2] = points[piece * 2 + corner][0];
                    xy[corner * 2 + 1] = points[piece * 2 + corner][1];
                    colors[corner] = record->kind == 4 && (corner & 1u) ? 0 : color;
                }
                hd_light_quad(&sun->foreground, xy, colors, -1, 0);
            }
        }
    }
    float angle = 6.0f * (sun->x + sun->y);
    hd_light_mesh(&sun->foreground, sun, angle, 64.0f, 64.0f, sun->source.flare_color, 0);
    hd_light_mesh(&sun->foreground, sun, 8.0f * (sun->x + sun->y), 128.0f, 64.0f, sun->source.flare_color, 0);
    return hd_sun_submit(sun);
}

static void hd_sun_free(void)
{
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        HD_SUN_VIEW *sun = &sun_views[player];
        vid_mesh_free(sun->background.mesh);
        vid_mesh_free(sun->foreground.mesh);
        for (uint32 pass = 0; pass < HD_PASS_COUNT; ++pass)
        {
            vid_mat_free(sun->materials[pass]);
        }
        hd_flares_free(sun->flares);
        *sun = (HD_SUN_VIEW){0};
    }
}

typedef struct HD_BACKGROUND
{
    SKY_STATE sky;
    HORIZON_STATE horizon;
    VID_GEOMETRY *sky_mesh, *panorama_mesh, *gradient_mesh, *horizon_mesh;
    uint32 panorama_capacity, panorama_vertices;
    uint32 sky_vertices, sky_blend[24];
    uint32 horizon_capacity;
    float previous_heading, heading;
    uint64 step, epoch;
} HD_BACKGROUND;

static HD_BACKGROUND backgrounds[CAMERA_COUNT];
static VID_MATERIAL *background_materials[HD_PASS_COUNT];

static void hd_background_histories_freeze(uint64 previous_epoch)
{
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        HD_BACKGROUND *background = &backgrounds[player];
        if (background->step == model_step && background->epoch == previous_epoch)
        {
            background->previous_heading = background->heading;
            background->epoch = model_epoch;
        }
    }
}

void hd_background_reset(void)
{
    uint32 player, pass;
    for (player = 0; player < CAMERA_COUNT; ++player)
    {
        HD_BACKGROUND *background = &backgrounds[player];
        vid_mesh_free(background->sky_mesh);
        vid_mesh_free(background->panorama_mesh);
        vid_mesh_free(background->gradient_mesh);
        vid_mesh_free(background->horizon_mesh);
        *background = (HD_BACKGROUND){0};
    }
    for (pass = 0; pass < HD_PASS_COUNT; ++pass)
    {
        vid_mat_free(background_materials[pass]);
        background_materials[pass] = NULL;
    }
}

static void hd_background_quad(VID_VERTEX16 *vertices, const SVECTOR positions[4], const PANORAMA_UV_DESCRIPTOR *texture, uint32 color, uint32 raw)
{
    static const uint32 corners[6] = {0, 1, 2, 1, 3, 2};
    uint32 uvs[4] = {texture->words[0], texture->words[1], texture->words[2] >> 16, texture->words[2]};
    uint32 vertex;
    for (vertex = 0; vertex < 6; ++vertex)
    {
        uint32 corner = corners[vertex];
        VID_VERTEX16 *output = &vertices[vertex];
        *output = (VID_VERTEX16){0};
        output->pos[0] = positions[corner].vx;
        output->pos[1] = positions[corner].vy;
        output->pos[2] = positions[corner].vz;
        output->pos[3] = 1;
        output->uv[0] = (uint8)uvs[corner];
        output->uv[1] = (uint8)(uvs[corner] >> 8);
        output->color[0] = (uint8)color;
        output->color[1] = (uint8)(color >> 8);
        output->color[2] = (uint8)(color >> 16);
        output->color[3] = 255;
        output->tex[0] = (uint16)(texture->words[1] >> 16);
        output->tex[1] = (uint16)(texture->words[0] >> 16);
        output->tex[2] = (uint16)(133u | (raw ? 2u : 0u));
    }
}

void hd_background_capture(uint32 player)
{
    HD_BACKGROUND *background;
    uint32 segment;
    XASSERT(player < CAMERA_COUNT);
    if (!complete_frame.build_mode)
        return;
    background = &backgrounds[player];
    float heading = (float)(race_views[player]->yaw & 4095u);
    background->previous_heading = background->heading;
    if (background->epoch != model_epoch || background->step + 1 != model_step)
        background->previous_heading = heading;
    background->heading = heading;
    background->step = model_step;
    background->epoch = model_epoch;
    background->sky = sky_state;
    background->horizon = horizon_state;
    background->sky_vertices = background->panorama_vertices = 0;
    if (sky_state.mesh_enabled)
    {
        if (!background->sky_mesh)
            background->sky_mesh = vid_mesh_create_16(24 * 6);
        XASSERT(background->sky_mesh);
        VID_VERTEX16 *vertices = vid_mesh_data_16(background->sky_mesh);
        for (segment = 0; segment < 24; ++segment)
        {
            SVECTOR positions[4] = {sky_state.mesh_vertices[segment * 2], sky_state.mesh_vertices[(segment + 1) * 2], sky_state.mesh_vertices[segment * 2 + 1], sky_state.mesh_vertices[(segment + 1) * 2 + 1]};
            const PANORAMA_UV_DESCRIPTOR *texture = &sky_state.mesh_uv[segment & 3u];
            hd_background_quad(vertices + segment * 6, positions, texture, 0x808080, 1);
            background->sky_blend[segment] = texture->words[1] >> 21 & 3u;
        }
        background->sky_vertices = 24 * 6;
        vid_mesh_commit(background->sky_mesh);
    }
    if (cur_session->player_count == 1 && (sint16)panorama_stream.control.active_cache_idx != -1 && (sint16)panorama_stream.control.decoded_pair_idx != -1)
    {
        const PANORAMA_CONTROL *control = &panorama_stream.control;
        const PANORAMA_TABLES *tables = &panorama_stream.tables;
        const PANORAMA_CHUNK *offsets = &tables->chunks[2];
        uint32 column = control->loaded_start;
        uint32 last = (control->loaded_end + 1u) % 110u;
        uint32 strip = control->ring_row, iteration = 0;
        XASSERT(column < 110 && offsets->data && offsets->bytes >= 118);
        if (background->panorama_capacity < 110 * 8 * 6)
        {
            vid_mesh_free(background->panorama_mesh);
            background->panorama_capacity = 110 * 8 * 6;
            background->panorama_mesh = vid_mesh_create_16(background->panorama_capacity);
            XASSERT(background->panorama_mesh);
        }
        VID_VERTEX16 *vertices = vid_mesh_data_16(background->panorama_mesh);
        while (column != last && iteration < 110)
        {
            uint32 low = offsets->data[8 + column] + tables->first_tile[column];
            uint32 count = tables->tile_count[column], tile;
            uint32 next_column = (column + 1) % 110;
            float left = (float)((2383u * column) >> 6) * RAD12;
            float right = (float)((2383u * next_column) >> 6) * RAD12;
            XASSERT(count <= 8 && low + count < 18);
            for (tile = 0; tile < count; ++tile)
            {
                if (strip >= control->capacity_rows)
                    strip = 0;
                if (strip == (uint32)control->ring_bounds[1] + 1u)
                    strip = control->ring_bounds[0];
                XASSERT(strip < sizeof(panorama_stream.uv) / sizeof(panorama_stream.uv[0]));
                sint16 top = (sint16)(279u * (low + tile) - 2232u), bottom = (sint16)(top + 279);
                SVECTOR positions[4] = {
                    {(sint16)(sinf(left) * 4096.0f),  top,    (sint16)(cosf(left) * 4096.0f) },
                    {(sint16)(sinf(right) * 4096.0f), top,    (sint16)(cosf(right) * 4096.0f)},
                    {(sint16)(sinf(left) * 4096.0f),  bottom, (sint16)(cosf(left) * 4096.0f) },
                    {(sint16)(sinf(right) * 4096.0f), bottom, (sint16)(cosf(right) * 4096.0f)},
                };
                hd_background_quad(vertices + background->panorama_vertices, positions, &panorama_stream.uv[strip], sun_state.texture_color, 0);
                background->panorama_vertices += 6;
                ++strip;
            }
            column = next_column;
            ++iteration;
        }
        XASSERT(column == last);
        vid_mesh_commit(background->panorama_mesh);
    }
}

static void hd_background_project(const MATRIXF *camera, const float uniforms[32], float yaw, float pitch, float *x, float *y)
{
    VECTORF direction = {sinf(yaw * RAD12), -sinf(pitch * RAD12), cosf(yaw * RAD12)}, view;
    ApplyMatrixf(camera, &direction, &view);
    float depth = view.vz > 0.0001f ? view.vz : 0.0001f;
    *x = view.vx / depth * uniforms[12] + uniforms[16];
    *y = -view.vy / depth * uniforms[13] + uniforms[17];
}

static void hd_background_gradient_quad(VID_VERTEX2D *vertices, const float positions[8], const SKY_COLOR colors[4])
{
    static const uint32 corners[6] = {0, 1, 2, 1, 3, 2};
    for (uint32 vertex = 0; vertex < 6; ++vertex)
    {
        uint32 corner = corners[vertex];
        VID_VERTEX2D *output = vertices + vertex;
        *output = (VID_VERTEX2D){0};
        output->pos[0] = positions[corner * 2];
        output->pos[1] = positions[corner * 2 + 1];
        output->pos[3] = 1;
        output->color[0] = colors[corner].component[0];
        output->color[1] = colors[corner].component[1];
        output->color[2] = colors[corner].component[2];
        output->color[3] = 255;
        output->alpha = 1.0f;
        output->tex[2] = 4;
    }
}

static SKY_COLOR hd_sky_color(const SKY_STATE *sky, float angle)
{
    SKY_COLOR color = {0};
    float weight = fabsf(remainderf(angle, 4096.0f)) / 2048.0f;
    for (uint32 component = 0; component < 3; ++component)
    {
        color.component[component] = (uint8)(sky->horizon_color[0].component[component] * (1.0f - weight) + sky->horizon_color[1].component[component] * weight);
    }
    return color;
}

static sint32 hd_horizon_draw(uint32 player, HD_BACKGROUND *background, float heading, const MATRIXF *camera, const float camera_uniforms[32])
{
    const HORIZON_STATE *horizon = &background->horizon;
    float width = 2.0f * scene_views[player].focal / camera_uniforms[12];
    float height = scene_views[player].height;
    float phase = (heading - floorf(heading / 4096.0f) * 4096.0f) * (27.0f / 4096.0f);
    sint32 sector = (sint32)floorf(phase), half_span = (sint32)ceilf(width / 128.0f) + 1;
    uint32 maximum_vertices = (uint32)(half_span * 2 + 1) * 12;
    uint32 cursor = 0;
    float unused, projected_y;
    if (!horizon->enabled)
        return 1;
    hd_background_project(camera, camera_uniforms, heading, 0, &unused, &projected_y);
    float y = (1.0f - projected_y) * 0.5f * height - horizon->y_offset - 31.0f;
    if (background->horizon_capacity < maximum_vertices)
    {
        vid_mesh_free(background->horizon_mesh);
        background->horizon_mesh = vid_mesh_create_2d(maximum_vertices);
        background->horizon_capacity = maximum_vertices;
        XASSERT(background->horizon_mesh);
    }
    VID_VERTEX2D *vertices = vid_mesh_data_2d(background->horizon_mesh);
    for (sint32 column = -half_span; column <= half_span; ++column)
    {
        sint32 tile_column = (sector + column) % 27;
        if (tile_column < 0)
            tile_column += 27;
        float x = width * 0.5f + ((float)column - (phase - sector)) * 64.0f;
        for (uint32 row = 0; row < 2; ++row)
        {
            sint32 tile = horizon->tile_map[tile_column][row];
            if (tile == -1)
                continue;
            XASSERT(tile >= 0 && tile < 32);
            const HORIZON_TILE *texture = &horizon->tiles[tile];
            static const uint32 corners[6] = {0, 1, 2, 1, 3, 2};
            for (uint32 vertex = 0; vertex < 6; ++vertex)
            {
                uint32 corner = corners[vertex];
                float u = (float)(corner & 1u), v = (float)(corner >> 1);
                VID_VERTEX2D *output = &vertices[cursor++];
                *output = (VID_VERTEX2D){0};
                output->pos[0] = x + u * 64.0f;
                output->pos[1] = y + ((float)row + v) * 31.0f;
                output->pos[3] = 1;
                output->uv[0] = texture->u + u * 64.0f;
                output->uv[1] = texture->v + v * 31.0f;
                output->color[0] = (uint8)horizon->color;
                output->color[1] = (uint8)(horizon->color >> 8);
                output->color[2] = (uint8)(horizon->color >> 16);
                output->color[3] = 255;
                output->alpha = 1;
                output->tex[0] = (uint16)texture->draw_mode;
                output->tex[1] = texture->clut;
                output->tex[2] = (uint16)(133u | (horizon->color >> 23 & 2u));
            }
        }
    }
    if (!cursor)
        return 1;
    vid_mesh_commit(background->horizon_mesh);
    float uniforms[4] = {2.0f / width, -2.0f / height, -1, 1};
    vid_uniforms(uniforms, 1);
    uint32 semi = horizon->color >> 25 & 1u;
    vid_pass(render_resources.ui[semi ? HD_PASS_CUTOUT : HD_PASS_OPAQUE]);
    if (!vid_submit(background->horizon_mesh, NULL, 0, cursor))
        return 0;
    if (semi)
    {
        uint32 first = 0;
        while (first < cursor)
        {
            uint32 end = first + 6, mode = vertices[first].tex[0] >> 5 & 3u;
            while (end < cursor && (vertices[end].tex[0] >> 5 & 3u) == mode)
            {
                end += 6;
            }
            vid_pass(render_resources.ui[HD_PASS_HALF + mode]);
            if (!vid_submit(background->horizon_mesh, NULL, first, end - first))
                return 0;
            first = end;
        }
    }
    return 1;
}

static sint32 hd_background_draw(uint32 player, float phase, const MATRIXF *camera, const float camera_uniforms[32])
{
    HD_BACKGROUND *background = &backgrounds[player];
    const SKY_STATE *sky = &background->sky;
    uint32 pass;
    float uniforms[32];
    float heading = background->previous_heading + remainderf(background->heading - background->previous_heading, 4096.0f) * phase;
    if (background->epoch != model_epoch || background->step != model_step)
        return 1;
    if (sky->enabled)
    {
        float half_span = atanf(1.0f / camera_uniforms[12]) / RAD12;
        /* Retain the source gradient's 426-unit angular span at the original 4:3 view */
        float original_half_span = atanf(scene_views[player].width / (2.0f * scene_views[player].focal)) / RAD12;
        half_span *= 426.0f / original_half_span;
        float relative = remainderf(heading - (float)(sky->yaw & 4095u), 4096.0f);
        float peak = relative > 1024.0f ? 2048.0f : (relative < -1024.0f ? -2048.0f : 0.0f);
        float peak_offset = relative - peak;
        uint32 split = fabsf(peak_offset) < half_span;
        float middle_x = 0.0f, horizon_y, unused, bottom_y;
        hd_background_project(camera, camera_uniforms, split ? (float)(sky->yaw & 4095u) + peak : heading - half_span, (float)(sky->pitch & 4095u), &middle_x, &horizon_y);
        hd_background_project(camera, camera_uniforms, heading, 0, &unused, &bottom_y);
        bottom_y -= 2.0f * ((cur_session->player_count == 1 ? 10.0f : 0.0f) - (background->horizon.enabled ? background->horizon.y_offset : 0.0f)) / scene_views[player].height;
        if (!background->gradient_mesh)
            background->gradient_mesh = vid_mesh_create_2d(24);
        XASSERT(background->gradient_mesh);
        VID_VERTEX2D *vertices = vid_mesh_data_2d(background->gradient_mesh);
        uint32 count = split ? 2 : 1;
        for (uint32 section = 0; section < count; ++section)
        {
            float left = section ? middle_x : -1.0f, right = section + 1 < count ? middle_x : 1.0f;
            SKY_COLOR left_color = section ? hd_sky_color(sky, peak) : hd_sky_color(sky, relative - half_span);
            SKY_COLOR right_color = section + 1 < count ? hd_sky_color(sky, peak) : hd_sky_color(sky, relative + half_span);
            SKY_COLOR upper[4] = {sky->vertical_color[0], sky->vertical_color[0], left_color, right_color};
            SKY_COLOR lower[4] = {left_color, right_color, sky->vertical_color[1], sky->vertical_color[1]};
            const float top_quad[8] = {left, 1, right, 1, left, horizon_y, right, horizon_y};
            const float bottom_quad[8] = {left, horizon_y, right, horizon_y, left, bottom_y, right, bottom_y};
            hd_background_gradient_quad(vertices + section * 12, top_quad, upper);
            hd_background_gradient_quad(vertices + section * 12 + 6, bottom_quad, lower);
        }
        vid_mesh_commit(background->gradient_mesh);
        const float identity[4] = {1, 1, 0, 0};
        vid_uniforms(identity, 1);
        vid_pass(render_resources.ui[HD_PASS_OPAQUE]);
        if (!vid_submit(background->gradient_mesh, NULL, 0, count * 12))
            return 0;
    }
    if (!hd_sun_background(player, camera, camera_uniforms))
        return 0;
    memcpy(uniforms, camera_uniforms, sizeof(uniforms));
    for (uint32 row = 0; row < 3; ++row)
    {
        for (uint32 column = 0; column < 3; ++column)
        {
            uniforms[row * 4 + column] = camera->m[row][column];
        }
        uniforms[row * 4 + 3] = 0;
    }
    uniforms[14] = 1;
    uniforms[15] = 32768;
    vid_uniforms(uniforms, 8);
    for (pass = 0; pass < HD_PASS_COUNT; ++pass)
    {
        if (!background_materials[pass])
        {
            background_materials[pass] = vid_mat_create();
            XASSERT(background_materials[pass]);
            VID_MATERIAL_DATA *data = vid_mat_data(background_materials[pass]);
            *data = *vid_mat_read(render_resources.world[pass]);
            data->depth_test = data->depth_write = 0;
            data->params[3] = 0;
            vid_mat_commit(background_materials[pass]);
        }
    }
    if (background->sky_vertices)
    {
        vid_pass(background_materials[HD_PASS_CUTOUT]);
        if (!vid_submit(background->sky_mesh, NULL, 0, background->sky_vertices))
            return 0;
        uint32 segment = 0;
        while (segment < 24)
        {
            uint32 start = segment, mode = background->sky_blend[segment];
            while (segment < 24 && background->sky_blend[segment] == mode)
            {
                ++segment;
            }
            vid_pass(background_materials[HD_PASS_HALF + mode]);
            if (!vid_submit(background->sky_mesh, NULL, start * 6, (segment - start) * 6))
                return 0;
        }
    }
    if (background->panorama_vertices)
    {
        vid_pass(background_materials[HD_PASS_OPAQUE]);
        if (!vid_submit(background->panorama_mesh, NULL, 0, background->panorama_vertices))
            return 0;
    }
    return hd_horizon_draw(player, background, heading, camera, camera_uniforms);
}

static HD_EFFECT_QUAD effect_quads[EFFECT_COUNT][CAMERA_COUNT][2];
static uint32 effect_sequence[CAMERA_COUNT];

static void hd_effect_histories_freeze(uint64 previous_epoch)
{
    for (uint32 slot = 0; slot < EFFECT_COUNT; ++slot)
    {
        for (uint32 player = 0; player < CAMERA_COUNT; ++player)
        {
            for (uint32 channel = 0; channel < 2; ++channel)
            {
                hd_effect_history_freeze(&effect_quads[slot][player][channel], previous_epoch);
            }
        }
    }
}

static struct
{
    const EFFECT *source;
    uint32 player, quad;
} effect_capture;

static VID_GEOMETRY *effect_mesh[CAMERA_COUNT];
static const HD_EFFECT_QUAD **effect_order[CAMERA_COUNT];
static uint32 effect_capacity[CAMERA_COUNT];
static VID_MATERIAL *effect_materials[HD_PASS_COUNT];

void hd_effect_reset(const EFFECT *effect)
{
    XASSERT(effect >= effect_pool.entries && effect < effect_pool.entries + EFFECT_COUNT);
    memset(effect_quads[effect - effect_pool.entries], 0, sizeof(effect_quads[0]));
}

void hd_effect_begin(const EFFECT *effect, uint32 player)
{
    XASSERT(effect >= effect_pool.entries && effect < effect_pool.entries + EFFECT_COUNT && player < CAMERA_COUNT);
    effect_capture.source = effect;
    effect_capture.player = player;
    effect_capture.quad = 0;
}

void hd_effect_end(void)
{
    effect_capture.source = NULL;
}

static void hd_effect_store(HD_EFFECT_QUAD *snapshot, uint32 player, const VECTORF positions[4], const UV uv[4], uint16 page, uint16 clut, uint32 color, uint32 raw, sint32 bucket, uint32 start_ticks)
{
    MATRIXF camera;
    QuatMatrixf(&camera_history[player].current.orientation, &camera);
    uint32 seed = snapshot->epoch != model_epoch || snapshot->step + 1 != model_step || snapshot->start_ticks != start_ticks;
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        VECTORF view = {positions[corner].vx, positions[corner].vy * (4096.0f / 3413.0f), positions[corner].vz};
        snapshot->previous[corner] = snapshot->current[corner];
        snapshot->current[corner] = (VECTORF){camera.m[0][0] * view.vx + camera.m[1][0] * view.vy + camera.m[2][0] * view.vz + camera_history[player].current.position.vx / 1024.0f, camera.m[0][1] * view.vx + camera.m[1][1] * view.vy + camera.m[2][1] * view.vz + camera_history[player].current.position.vy / 1024.0f, camera.m[0][2] * view.vx + camera.m[1][2] * view.vy + camera.m[2][2] * view.vz + camera_history[player].current.position.vz / 1024.0f};
        if (seed)
            snapshot->previous[corner] = snapshot->current[corner];
        snapshot->uv[corner] = uv[corner];
    }
    snapshot->page = page;
    snapshot->clut = clut;
    snapshot->color = color;
    snapshot->raw = raw;
    if (snapshot->order_step != model_step)
    {
        snapshot->bucket = bucket;
        snapshot->sequence = effect_sequence[player]++;
    }
    snapshot->start_ticks = start_ticks;
    snapshot->step = model_step;
    snapshot->epoch = model_epoch;
}

static void hd_effect_view_quad(const VECTORF positions[4], const UV uv[4], uint16 page, uint16 clut, uint32 color, uint32 raw, sint32 bucket, uint32 channel)
{
    const EFFECT *source = effect_capture.source;
    if (!source || !complete_frame.build_mode)
        return;
    uint32 player = effect_capture.player;
    uint32 ordinal = (source->command >> 6 & 15u) == 2 ? channel : 0;
    ++effect_capture.quad;
    XASSERT(ordinal < 2);
    HD_EFFECT_QUAD *snapshot = &effect_quads[source - effect_pool.entries][player][ordinal];
    hd_effect_store(snapshot, player, positions, uv, page, clut, color, raw, bucket, source->start_ticks);
}

static VECTORF hd_effect_camera_position(const VECTORF *world, uint32 player)
{
    const HD_POSE *pose = &camera_history[player].current;
    VECTORF relative = {world->vx - pose->position.vx / 1024.0f, world->vy - pose->position.vy / 1024.0f, world->vz - pose->position.vz / 1024.0f}, view;
    MATRIXF rotation;
    QuatMatrixf(&pose->orientation, &rotation);
    ApplyMatrixf(&rotation, &relative, &view);
    view.vy *= 3413.0f / 4096.0f;
    return view;
}

static VECTORF hd_effect_view_position(const sint32 position[3], uint32 player)
{
    VECTORF world = {(float)position[0], (float)position[1], (float)position[2]};
    return hd_effect_camera_position(&world, player);
}

static void hd_effect_billboard(VECTORF center, uint32 angle, float radius, VECTORF view[4])
{
    float radians = (angle & 4095u) * RAD12;
    float horizontal = sinf(radians) * radius * 0.5f, vertical = cosf(radians) * radius * 0.5f;
    view[0] = (VECTORF){center.vx - horizontal, center.vy + vertical, center.vz};
    view[1] = (VECTORF){center.vx + vertical, center.vy + horizontal, center.vz};
    view[2] = (VECTORF){center.vx - vertical, center.vy - horizontal, center.vz};
    view[3] = (VECTORF){center.vx + horizontal, center.vy - vertical, center.vz};
}

static void hd_effect_source_quad(const EFFECT *source, uint32 player, uint32 age, uint32 channel, VECTORF view[4])
{
    uint32 kind = source->command >> 6 & 15u;
    if (kind == 1 || kind == 3 || kind == 4 || (kind == 2 && channel == 0))
    {
        sint32 start[3];
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            sint32 position = kind == 2 || kind == 4 ? source->target_pos.values[axis] : source->pos.values[axis];
            sint32 delta = kind == 2 ? source->delta.values[axis] >> 10 : source->delta.values[axis];
            start[axis] = position - delta;
        }
        VECTORF near_end = hd_effect_view_position(source->target_pos.values, player);
        VECTORF far_end = hd_effect_view_position(start, player);
        if (far_end.vz < 64.0f)
            far_end.vz = 64.0f;
        view[0] = (VECTORF){near_end.vx - 13.0f, near_end.vy, near_end.vz};
        view[1] = (VECTORF){near_end.vx + 13.0f, near_end.vy, near_end.vz};
        view[2] = (VECTORF){far_end.vx - 13.0f, far_end.vy, far_end.vz};
        view[3] = (VECTORF){far_end.vx + 13.0f, far_end.vy, far_end.vz};
        return;
    }
    XASSERT(kind == 2 || kind == 6 || kind == 7);
    float radius = (float)source->radius + (kind == 6 ? 25.0f : (float)(kind == 7 ? age >> 1 : age));
    hd_effect_billboard(hd_effect_view_position(source->pos.values, player), source->angle, radius, view);
}

void hd_effect_quad(const UV uv[4], uint16 page, uint16 clut, uint32 color, uint32 raw, sint32 bucket, uint32 channel)
{
    const EFFECT *source = effect_capture.source;
    if (!source || !complete_frame.build_mode)
        return;
    VECTORF view[4];
    hd_effect_source_quad(source, effect_capture.player, cur_session->race_ticks - source->start_ticks, channel, view);
    hd_effect_view_quad(view, uv, page, clut, color, raw, bucket, channel);
}

void hd_effect_sprite_order(sint32 bucket)
{
    const EFFECT *source = effect_capture.source;
    if (!source || !complete_frame.build_mode)
        return;
    uint32 player = effect_capture.player;
    HD_EFFECT_QUAD *snapshot = &effect_quads[source - effect_pool.entries][player][0];
    snapshot->bucket = bucket;
    snapshot->sequence = effect_sequence[player]++;
    snapshot->order_step = model_step;
}

void hd_model_effect_order(MODEL_BINDING *binding, uint32 player, sint32 bucket)
{
    if (!complete_frame.build_mode)
        return;
    HD_EFFECT_QUAD *snapshot = &hd_model_view(binding, player)->attachment;
    snapshot->bucket = bucket;
    snapshot->sequence = effect_sequence[player]++;
    snapshot->order_step = model_step;
}

static uint32 hd_model_world_vertex(const HD_MODEL_VIEW *view, uint32 index, VECTORF *world)
{
    XASSERT(index < view->vertex_count);
    if (index >= view->vertex_count)
        return 0;
    uint32 bone = view->vertex_bones[index];
    XASSERT(bone < view->bone_count);
    if (bone >= view->bone_count)
        return 0;
    sint16 source[3];
    memcpy(source, geometry_model_vertices(view->geometry, index, 1), sizeof(source));
    float units = (float)(1u << (geometry_model_header(view->geometry).flags >> 12));
    VECTORF local = {source[0] / units, source[1] / units, source[2] / units};
    RotTransf(&view->poses[bone], &local, world);
    return 1;
}

static uint32 hd_model_effect_vertex(const HD_MODEL_VIEW *view, uint32 player, uint32 index, VECTORF *screen)
{
    VECTORF world;
    if (!hd_model_world_vertex(view, index, &world))
        return 0;
    VECTORF position = hd_effect_camera_position(&world, player);
    float divisor = fmaxf(position.vz, 0.0001f);
    screen->vx = scene_views[player].width * 0.5f + scene_views[player].offset[0] + position.vx * scene_views[player].focal / divisor;
    screen->vy = scene_views[player].height * 0.5f + scene_views[player].offset[1] + position.vy * scene_views[player].focal / divisor;
    screen->vz = position.vz;
    return 1;
}

static uint32 hd_model_effect_face(const MODEL_BINDING *binding, const HD_MODEL_VIEW *view, uint32 player, uint32 piece, const EFFECT_MODEL_ATTACHMENT *attachment, VECTORF screen[4])
{
    const EFFECT_VERTEX_ROUTE *route = attachment->route;
    XASSERT(piece < view->bone_count);
    if (piece >= view->bone_count)
        return 0;
    const GEOMETRY_PIECE *source = hd_model_piece(binding, piece);
    XASSERT(attachment->part_index >= 0 && (uint32)attachment->part_index < geometry_piece_face_count(source));
    if (attachment->part_index < 0 || (uint32)attachment->part_index >= geometry_piece_face_count(source))
        return 0;
    const GEOMETRY_FACE *face = (const GEOMETRY_FACE *)geometry_piece_faces(source, 20 * (uint32)attachment->part_index + 4, 20);
    const uint32 corners[4] = {0, 2, (uint32)route->first_vertex, route->vertex_count == 1 ? (uint32)route->first_vertex : (uint32)route->second_vertex};
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        XASSERT(corners[corner] < 4);
        if (corners[corner] >= 4 || !hd_model_effect_vertex(view, player, face->indices[corners[corner]], &screen[corner]))
            return 0;
    }
    return screen[0].vz > 0.0f;
}

static void hd_effect_screen_corners(uint32 player, const VECTORF screen[4], float depth, VECTORF positions[4])
{
    float center_x = scene_views[player].width * 0.5f + scene_views[player].offset[0];
    float center_y = scene_views[player].height * 0.5f + scene_views[player].offset[1];
    float scale = depth / scene_views[player].focal;
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        positions[corner] = (VECTORF){(screen[corner].vx - center_x) * scale, (screen[corner].vy - center_y) * scale, depth};
    }
}

static void hd_effect_screen_billboard(float x, float y, float radius, VECTORF screen[4])
{
    float angle = remainderf((x + y) * 8.0f, 4096.0f) * RAD12;
    float horizontal = sinf(angle) * radius * 0.5f, vertical = cosf(angle) * radius * 0.5f;
    screen[0] = (VECTORF){x - horizontal, y + vertical, 0};
    screen[1] = (VECTORF){x + vertical, y + horizontal, 0};
    screen[2] = (VECTORF){x - vertical, y - horizontal, 0};
    screen[3] = (VECTORF){x + horizontal, y - vertical, 0};
}

static sint32 hd_effect_attachment_bucket(const HD_MODEL_VIEW *view, float depth, uint32 bias)
{
    sint32 bucket = (sint32)scene_depth_bucket(&view->depth_buckets, (sint32)fminf(depth, 2147483520.0f));
    if (bucket < 0)
        bucket = 0;
    if (bucket >= (sint32)view->ot_words)
        bucket = (sint32)view->ot_words - 1;
    if (bias && bucket >= 3)
        bucket -= 3;
    return bucket;
}

static void hd_effect_attachment_store(const HD_MODEL_VIEW *view, HD_EFFECT_QUAD *snapshot, uint32 player, const VECTORF screen[4], float depth, const EFFECT_TEXTURE *texture, uint32 color, uint32 raw, uint32 bias, uint32 start_ticks)
{
    const UV uv[4] = {
        {.u = (uint8)texture->u,                    .v = (uint8)texture->v                   },
        {.u = (uint8)(texture->u + texture->w - 1), .v = (uint8)texture->v                   },
        {.u = (uint8)texture->u,                    .v = (uint8)(texture->v + texture->h - 1)},
        {.u = (uint8)(texture->u + texture->w - 1), .v = (uint8)(texture->v + texture->h - 1)},
    };
    VECTORF positions[4];
    hd_effect_screen_corners(player, screen, depth, positions);
    hd_effect_store(snapshot, player, positions, uv, texture->tpage | 0x20, texture->clut[0], color, raw, hd_effect_attachment_bucket(view, depth, bias), start_ticks);
}

static void hd_model_sprite_capture(const MODEL_BINDING *binding, HD_MODEL_VIEW *view, uint32 player, const EFFECT *effect)
{
    const EFFECT_MODEL_ATTACHMENT *attachment = effect_render_attachment(binding, effect);
    if (!attachment)
        return;
    VECTORF anchors[4], screen[4];
    uint32 piece = attachment->route->transform_index < 0 ? view->bone_count - 1 : (uint32)attachment->route->transform_index;
    if (!hd_model_effect_face(binding, view, player, piece, attachment, anchors))
        return;
    float depth = anchors[0].vz;
    float x = (anchors[2].vx + anchors[3].vx) * 0.5f, y = (anchors[2].vy + anchors[3].vy) * 0.5f;
    sint32 part = hd_model_part(binding);
    float radius;
    if (part < 2)
    {
        float base = fmaxf(fabsf(anchors[0].vx - anchors[1].vx), fabsf(anchors[0].vy - anchors[1].vy)) * 0.5f;
        float scaled = depth > scene_views[player].focal * 0.25f ? base * scene_views[player].focal / depth : base;
        radius = 2.0f * fmaxf(6.0f, fmaxf(scaled, 2.0f * base));
    }
    else
        radius = part == 2 ? 6.0f : 4.0f;
    uint32 phase = effect->animation.sprite.phase;
    if (phase)
        radius *= 2.0f;
    sint32 texture = (sint8)effect->animation.sprite.tex_id;
    XASSERT(texture >= 0 && texture < EFFECT_TEXTURE_COUNT && phase < EFFECT_SPRITE_PHASE_COUNT);
    if (texture < 0 || texture >= EFFECT_TEXTURE_COUNT || phase >= EFFECT_SPRITE_PHASE_COUNT)
        return;
    hd_effect_screen_billboard(x, y, radius, screen);
    HD_EFFECT_QUAD *snapshot = &effect_quads[effect - effect_pool.entries][player][0];
    hd_effect_attachment_store(view, snapshot, player, screen, depth, &effect_textures[texture], effect_sprite_color(phase), 0, 1, effect->start_ticks);
}

static void hd_model_glow_capture(const MODEL_BINDING *binding, HD_MODEL_VIEW *view, uint32 player)
{
    const EFFECT_MODEL_ATTACHMENT *attachment = effect_render_attachment(binding, NULL);
    if (!attachment)
        return;
    VECTORF anchors[4], screen[4];
    if (!hd_model_effect_face(binding, view, player, view->bone_count - 1, attachment, anchors))
        return;
    float depth = anchors[0].vz;
    float x = (anchors[2].vx + anchors[3].vx) * 0.5f, y = (anchors[2].vy + anchors[3].vy) * 0.5f;
    float radius = 2.0f * fmaxf(fabsf(anchors[2].vx - anchors[3].vx), fabsf(anchors[2].vy - anchors[3].vy));
    if (depth > scene_views[player].focal * 0.25f)
        radius *= scene_views[player].focal / depth;
    hd_effect_screen_billboard(x, y, radius, screen);
    hd_effect_attachment_store(view, &view->attachment, player, screen, depth, &effect_textures[5], 0x60, 0, 1, 0);
}

static void hd_model_contact_capture(const MODEL_BINDING *binding, HD_MODEL_VIEW *view, uint32 player)
{
    static const uint32 indices[3][4] = {
        {14, 8, 13, 14},
        {4,  1, 3,  4 },
        {1,  4, 2,  1 },
    };
    uint32 part = (uint32)hd_model_part(binding) - 6u;
    XASSERT(part < 3);
    if (part >= 3)
        return;
    VECTORF anchors[4], screen[4];
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        if (!hd_model_effect_vertex(view, player, indices[part][corner], &anchors[corner]))
            return;
    }
    float depth = anchors[0].vz;
    if (depth <= 0.0f)
        return;
    float horizontal = anchors[0].vx - anchors[1].vx;
    float vertical = fabsf(anchors[2].vy - anchors[3].vy);
    float width = horizontal * (vertical + (part == 2 ? 3.0f : 0.0f)) * (part == 1 ? 2.0f : 1.0f);
    if (width > 200.0f)
        width = 200.0f;
    if (depth > scene_views[player].focal * 0.25f)
        width *= scene_views[player].focal / depth;
    else if (width < -200.0f)
        width = -200.0f;
    float x = anchors[0].vx, y = anchors[0].vy + (part == 0 ? 6.0f : part == 1 ? 4.0f : -4.0f);
    float height = part == 2 ? 10.0f : -10.0f;
    screen[0] = (VECTORF){x, y, 0};
    screen[1] = (VECTORF){x + width, y, 0};
    screen[2] = (VECTORF){x, y + height, 0};
    screen[3] = (VECTORF){x + width, y + height, 0};
    const uint32 textures[3] = {3, 10, 4};
    hd_effect_attachment_store(view, &view->attachment, player, screen, depth, &effect_textures[textures[part]], 0x808080, 1, 0, 0);
}

static float hd_shadow_dot(const VECTORF *left, const VECTORF *right)
{
    return left->vx * right->vx + left->vy * right->vy + left->vz * right->vz;
}

static uint32 hd_shadow_light(VECTORF normal, VECTORF *light, float *dot)
{
    *dot = hd_shadow_dot(&normal, light);
    if (fabsf(*dot) <= 46339.0f / 65536.0f)
    {
        VECTORF cross = {normal.vy * light->vz - normal.vz * light->vy, normal.vz * light->vx - normal.vx * light->vz, normal.vx * light->vy - normal.vy * light->vx};
        VECTORF tangent = {cross.vy * normal.vz - cross.vz * normal.vy, cross.vz * normal.vx - cross.vx * normal.vz, cross.vx * normal.vy - cross.vy * normal.vx};
        float length = sqrtf(hd_shadow_dot(&tangent, &tangent));
        if (length > 0.000001f)
        {
            tangent.vx /= length;
            tangent.vy /= length;
            tangent.vz /= length;
        }
        else
            tangent = (VECTORF){0};
        const float weight = 46340.0f / 65536.0f;
        *light = (VECTORF){(normal.vx + tangent.vx) * weight, (normal.vy + tangent.vy) * weight, (normal.vz + tangent.vz) * weight};
        *dot = hd_shadow_dot(&normal, light);
    }
    XASSERT(isfinite(*dot) && fabsf(*dot) > 0.000001f);
    return isfinite(*dot) && fabsf(*dot) > 0.000001f;
}

static VECTORF hd_shadow_project(VECTORF vertex, const VECTORF *origin, const VECTORF *normal, const VECTORF *light, float dot)
{
    VECTORF relative = {vertex.vx - origin->vx, vertex.vy - origin->vy, vertex.vz - origin->vz};
    float distance = hd_shadow_dot(&relative, normal) / dot;
    return (VECTORF){vertex.vx - light->vx * distance, vertex.vy - light->vy * distance, vertex.vz - light->vz * distance};
}

static uint32 hd_shadow_receiver_triangle(const VECTORF vertices[3], const VECTORF *point, float *height, VECTORF *normal)
{
    const VECTORF *a = &vertices[0], *b = &vertices[1], *c = &vertices[2];
    float determinant = (b->vz - c->vz) * (a->vx - c->vx) + (c->vx - b->vx) * (a->vz - c->vz);
    if (determinant == 0)
        return 0;
    float weight_a = ((b->vz - c->vz) * (point->vx - c->vx) + (c->vx - b->vx) * (point->vz - c->vz)) / determinant;
    float weight_b = ((c->vz - a->vz) * (point->vx - c->vx) + (a->vx - c->vx) * (point->vz - c->vz)) / determinant;
    float weight_c = 1.0f - weight_a - weight_b;
    if (weight_a < 0 || weight_b < 0 || weight_c < 0)
        return 0;
    VECTORF edge_b = {b->vx - a->vx, b->vy - a->vy, b->vz - a->vz};
    VECTORF edge_c = {c->vx - a->vx, c->vy - a->vy, c->vz - a->vz};
    *normal = (VECTORF){edge_b.vy * edge_c.vz - edge_b.vz * edge_c.vy, edge_b.vz * edge_c.vx - edge_b.vx * edge_c.vz, edge_b.vx * edge_c.vy - edge_b.vy * edge_c.vx};
    float length = sqrtf(hd_shadow_dot(normal, normal));
    normal->vx /= length;
    normal->vy /= length;
    normal->vz /= length;
    *height = weight_a * a->vy + weight_b * b->vy + weight_c * c->vy;
    return 1;
}

static void hd_shadow_receiver(const ACTOR_SPATIAL *spatial, const sint32 position[3], uint32 player, VECTORF *origin, VECTORF *normal)
{
    SCENE_SURFACE_HULL hull = {0};
    sint32 native_origin[3];
    uint32 counts = scene_render_surface_hull(spatial, position, player, &hull, native_origin);
    if (!counts)
        return;
    VECTORF point = {((sint64)position[0] - native_origin[0]) / 1024.0f, ((sint64)position[1] - native_origin[1]) / 1024.0f, ((sint64)position[2] - native_origin[2]) / 1024.0f};
    float nearest = INFINITY;
    uint32 offset = hull.face_offset;
    for (uint32 quad = 0; quad < 2; ++quad)
    {
        uint32 count = quad ? counts >> 16 : counts & 65535u;
        for (uint32 face = 0; face < count; ++face)
        {
            const SCENE_FACE_HEADER *source = scene_face_record(&hull.faces, offset, quad);
            const uint16 *indices = quad ? ((const SCENE_QUAD *)source)->indices_le : ((const SCENE_TRIANGLE *)source)->indices_le;
            VECTORF vertices[4];
            for (uint32 corner = 0; corner < 3 + quad; ++corner)
            {
                const SCENE_VERTEX *vertex = scene_vertex_span(&hull.vertices, indices[corner], 1);
                vertices[corner] = (VECTORF){(sint16)vertex->x_le, (sint16)vertex->y_le, (sint16)vertex->z_le};
            }
            for (uint32 triangle = 0; triangle < 1 + quad; ++triangle)
            {
                static const uint32 quad_corners[2][3] = {
                    {0, 1, 3},
                    {1, 2, 3},
                };
                VECTORF corners[3];
                for (uint32 corner = 0; corner < 3; ++corner)
                {
                    corners[corner] = vertices[quad ? quad_corners[triangle][corner] : corner];
                }
                float height;
                VECTORF direction;
                if (!hd_shadow_receiver_triangle(corners, &point, &height, &direction))
                    continue;
                float distance = fabsf(height - point.vy);
                if (distance >= nearest)
                    continue;
                nearest = distance;
                if (hd_shadow_dot(&direction, normal) < 0)
                    direction = (VECTORF){-direction.vx, -direction.vy, -direction.vz};
                *normal = direction;
                origin->vy = native_origin[1] / 1024.0f + height;
            }
            offset += quad ? sizeof(SCENE_QUAD) : sizeof(SCENE_TRIANGLE);
        }
    }
}

static void hd_model_shadow_capture(MODEL_BINDING *binding, HD_MODEL_VIEW *view, uint32 player)
{
    const sint32 *plane_position;
    const sint16 *plane_direction;
    const ACTOR_SPATIAL *plane_owner = model_shadow_plane(binding, &plane_position, &plane_direction);
    if (!plane_owner)
        return;
    VECTORF normal = {plane_direction[0] / 4096.0f, plane_direction[1] / 4096.0f, plane_direction[2] / 4096.0f};
    VECTORF light = {sun_state.direction[0] / 4096.0f, sun_state.direction[1] / 4096.0f, sun_state.direction[2] / 4096.0f};
    VECTORF origin = {plane_position[0] / 1024.0f, plane_position[1] / 1024.0f, plane_position[2] / 1024.0f};
    /* Resolve the native contact approximation onto its source render surface */
    hd_shadow_receiver(plane_owner, plane_position, player, &origin, &normal);
    float dot;
    uint32 simple = complete_frame.views > 1;
    MATRIXF camera;
    QuatMatrixf(&camera_history[player].current.orientation, &camera);
    if (!simple)
    {
        /* Plane normals use the inverse transpose of the scaled view transform */
        VECTORF transformed;
        ApplyMatrixf(&camera, &normal, &transformed);
        normal = transformed;
        normal.vy *= 4096.0f / 3413.0f;
        ApplyMatrixf(&camera, &light, &transformed);
        light = transformed;
        light.vy *= 3413.0f / 4096.0f;
        origin = hd_effect_camera_position(&origin, player);
    }
    if (!hd_shadow_light(normal, &light, &dot))
        return;
    uint32 count = 1;
    if (!simple)
        memcpy(&count, geometry_model_section(view->geometry, 3, 0, 4), sizeof(count));
    XASSERT(count <= (UINT32_MAX - 4u) / 8u);
    if (count > (UINT32_MAX - 4u) / 8u)
        return;
    hd_shadow_begin(binding, player, count);
    const ACTOR_SPATIAL *spatial = simple ? model_owner_spatial(binding) : NULL;
    XASSERT(!simple || spatial);
    if (simple && !spatial)
        return;
    for (uint32 face = 0; face < count; ++face)
    {
        VECTORF world[4];
        uint16 indices[4] = {0};
        if (!simple)
            memcpy(indices, geometry_model_section(view->geometry, 3, 4 + 8 * face, 8), sizeof(indices));
        static const uint32 quad_order[4] = {0, 1, 3, 2}, box_order[4] = {3, 2, 0, 1};
        for (uint32 corner = 0; corner < 4; ++corner)
        {
            VECTORF vertex;
            if (simple)
            {
                const VEC3 *source = &spatial->geometry.vertices[box_order[corner]];
                vertex = (VECTORF){source->x / 1024.0f, source->y / 1024.0f, source->z / 1024.0f};
                world[corner] = hd_shadow_project(vertex, &origin, &normal, &light, dot);
            }
            else
            {
                if (!hd_model_world_vertex(view, indices[quad_order[corner]], &vertex))
                    return;
                VECTORF position = hd_effect_camera_position(&vertex, player);
                VECTORF projected = hd_shadow_project(position, &origin, &normal, &light, dot);
                projected.vy *= 4096.0f / 3413.0f;
                world[corner] = (VECTORF){camera.m[0][0] * projected.vx + camera.m[1][0] * projected.vy + camera.m[2][0] * projected.vz + camera_history[player].current.position.vx / 1024.0f, camera.m[0][1] * projected.vx + camera.m[1][1] * projected.vy + camera.m[2][1] * projected.vz + camera_history[player].current.position.vy / 1024.0f, camera.m[0][2] * projected.vx + camera.m[1][2] * projected.vy + camera.m[2][2] * projected.vz + camera_history[player].current.position.vz / 1024.0f};
            }
        }
        HD_SHADOW_QUAD *shadow = hd_shadow_store(binding, player, face, world);
        shadow->textured = simple;
        shadow->mask = !simple;
        shadow->color = simple ? 0x808080 : sun_state.shadow_color;
        const EFFECT_TEXTURE *texture = &effect_textures[0];
        shadow->page = simple ? texture->tpage : 0x40;
        shadow->clut = simple ? texture->clut[0] : 0;
        if (simple)
        {
            shadow->uv[0] = (UV){.u = (uint8)texture->u, .v = (uint8)texture->v};
            shadow->uv[1] = (UV){.u = (uint8)(texture->u + texture->w - 1), .v = (uint8)texture->v};
            shadow->uv[2] = (UV){.u = (uint8)texture->u, .v = (uint8)(texture->v + texture->h - 1)};
            shadow->uv[3] = (UV){.u = (uint8)(texture->u + texture->w - 1), .v = (uint8)(texture->v + texture->h - 1)};
        }
    }
}

static uint32 hd_free_effect_target(const MODEL_BINDING *binding, const HD_MODEL_VIEW *view, const EFFECT *effect, VECTORF *target)
{
    uint32 kind = effect->command >> 6 & 15u, subtype = effect->command >> 14 & 255u;
    if (kind == 1 || kind == 2)
    {
        const MODEL_BINDING *owner = binding;
        if (kind == 1 && subtype == 3)
        {
            XASSERT(binding->owner.kind == MODEL_OWNER_RIDER);
            const RIDER_ACTOR *rider = binding->owner.actor.rider;
            if (rider->motion.paired_rider && rider->list_node.next)
            {
                owner = &rider->motion.paired_rider->motion.model;
                subtype = 6;
            }
        }
        const ACTOR_SPATIAL *spatial = model_owner_spatial(owner);
        const sint32 *scale = effect_render_offset(subtype);
        XASSERT(spatial);
        if (!spatial || !scale)
            return 0;
        float offset[3] = {(sint32)spatial->collision.half_width / 1024.0f * scale[0] / 65536.0f, (sint32)spatial->collision.height / 1024.0f * scale[1] / 65536.0f, (sint32)spatial->collision.half_length / 1024.0f * scale[2] / 65536.0f};
        float world[3];
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            world[axis] = spatial->position.values[axis] / 1024.0f;
            for (uint32 column = 0; column < 3; ++column)
            {
                world[axis] += spatial->world_basis.values[column * 3 + axis] / 4096.0f * offset[column];
            }
        }
        *target = (VECTORF){world[0], world[1], world[2]};
        return 1;
    }
    if (kind == 4)
    {
        VECTORF start, end;
        if (!hd_model_world_vertex(view, effect->vertex_indices[0], &start) || !hd_model_world_vertex(view, effect->vertex_indices[1], &end))
            return 0;
        *target = (VECTORF){(start.vx + end.vx) * 0.5f, (start.vy + end.vy) * 0.5f, (start.vz + end.vz) * 0.5f};
        return 1;
    }
    if (kind == 3 || kind == 6)
    {
        uint32 piece = kind == 3 ? subtype : view->bone_count - 1;
        XASSERT(piece < view->bone_count);
        if (piece >= view->bone_count)
            return 0;
        GEOMETRY_PIECE_HEADER header = geometry_piece_header(hd_model_piece(binding, piece));
        return hd_model_world_vertex(view, header.vertex_base + (kind == 3), target);
    }
    return 0;
}

static uint32 hd_free_effect_geometry(const MODEL_BINDING *binding, const HD_MODEL_VIEW *view, uint32 player, const EFFECT *effect, uint32 age, uint32 channel, VECTORF positions[4])
{
    uint32 kind = effect->command >> 6 & 15u;
    uint32 trail = kind == 1 || kind == 3 || kind == 4 || (kind == 2 && channel == 0);
    VECTORF target = {0};
    if (kind != 7 && !hd_free_effect_target(binding, view, effect, &target))
        return 0;
    if (trail)
    {
        VECTORF start = {(float)effect->pos.x - effect->delta.x, (float)effect->pos.y - effect->delta.y, (float)effect->pos.z - effect->delta.z};
        if ((effect->command >> 10 & 15u) == 1)
            start = target;
        if (kind == 2 || kind == 4)
        {
            const ACTOR_SPATIAL *spatial = model_owner_spatial(binding);
            XASSERT(spatial);
            if (!spatial)
                return 0;
            float phase = effect->duration ? (float)age * 2.0f / effect->duration : 0.0f;
            if (kind == 4 && phase > 1.0f)
                phase = 2.0f - phase;
            start = (VECTORF){target.vx - spatial->direction.x / 1024.0f * phase, target.vy - spatial->direction.y / 1024.0f * phase, target.vz - spatial->direction.z / 1024.0f * phase};
        }
        VECTORF near_end = hd_effect_camera_position(&target, player), far_end = hd_effect_camera_position(&start, player);
        if (far_end.vz < 64.0f)
            far_end.vz = 64.0f;
        positions[0] = (VECTORF){near_end.vx - 13.0f, near_end.vy, near_end.vz};
        positions[1] = (VECTORF){near_end.vx + 13.0f, near_end.vy, near_end.vz};
        positions[2] = (VECTORF){far_end.vx - 13.0f, far_end.vy, far_end.vz};
        positions[3] = (VECTORF){far_end.vx + 13.0f, far_end.vy, far_end.vz};
        return 1;
    }
    VECTORF center = {(float)effect->pos.x, (float)effect->pos.y, (float)effect->pos.z};
    if (kind == 6)
        center = (VECTORF){target.vx + effect->delta.x, target.vy + effect->delta.y, target.vz + effect->delta.z};
    else if (kind == 2 && (effect->command >> 10 & 15u) == 1)
        center = target;
    float radius = (float)effect->radius + (kind == 6 ? 25.0f : (float)(kind == 7 ? age >> 1 : age));
    hd_effect_billboard(hd_effect_camera_position(&center, player), effect->angle, radius, positions);
    return 1;
}

static void hd_free_effect_emit(const MODEL_BINDING *binding, const HD_MODEL_VIEW *view, uint32 player, const EFFECT *effect, uint32 age, uint32 channel, uint32 texture_index, uint32 clut_index, uint32 color, uint32 flags, sint32 uv_frame)
{
    HD_EFFECT_QUAD *snapshot = &effect_quads[effect - effect_pool.entries][player][channel];
    if (snapshot->step == model_step && snapshot->epoch == model_epoch)
        return;
    VECTORF positions[4];
    if (!hd_free_effect_geometry(binding, view, player, effect, age, channel, positions))
        return;
    XASSERT(texture_index < EFFECT_TEXTURE_COUNT && clut_index < EFFECT_TEXTURE_CLUT_COUNT);
    if (texture_index >= EFFECT_TEXTURE_COUNT || clut_index >= EFFECT_TEXTURE_CLUT_COUNT)
        return;
    const EFFECT_TEXTURE *texture = &effect_textures[texture_index];
    UV uv[4];
    if (uv_frame >= 0)
    {
        const UV *offsets = effect_render_uv((uint32)uv_frame);
        if (!offsets)
            return;
        for (uint32 corner = 0; corner < 4; ++corner)
        {
            uv[corner] = (UV){.u = (uint8)(texture->u + offsets[corner].u), .v = (uint8)(texture->v + offsets[corner].v)};
        }
    }
    else
    {
        uv[0] = (UV){.u = (uint8)texture->u, .v = (uint8)(texture->v + texture->h - 1)};
        uv[1] = (UV){.u = (uint8)texture->u, .v = (uint8)texture->v};
        uv[2] = (UV){.u = (uint8)(texture->u + texture->w - 1), .v = (uint8)(texture->v + texture->h - 1)};
        uv[3] = (UV){.u = (uint8)(texture->u + texture->w - 1), .v = (uint8)texture->v};
    }
    float depth = (positions[0].vz + positions[1].vz + positions[2].vz + positions[3].vz) * 0.25f;
    sint32 bucket = hd_effect_attachment_bucket(view, fmaxf(depth, 0.0f), 0);
    uint16 page = (uint16)(flags & 2u ? (texture->tpage & 0xFF9Fu) | 0x20u : texture->tpage | 0x60u);
    hd_effect_store(snapshot, player, positions, uv, page, texture->clut[clut_index], color, (flags & 1u) == 0, bucket, effect->start_ticks);
}

static void hd_free_effect_capture(const MODEL_BINDING *binding, const HD_MODEL_VIEW *view, uint32 player, const EFFECT *effect, uint32 *local_flags)
{
    uint32 kind = effect->command >> 6 & 15u, subtype = effect->command >> 14 & 255u;
    uint32 age = cur_session->race_ticks - effect->start_ticks;
    if (effect->duration < age)
        return;
    sint32 variant = 0;
    if (kind == 2 || kind == 3 || kind == 7)
    {
        variant = effect_render_material(binding);
        if (variant < 0)
            return;
    }
    switch (kind)
    {
        case 1:
            hd_free_effect_emit(binding, view, player, effect, age, 0, 3, 0, 25700, 2, -1);
            break;
        case 2:
        {
            XASSERT(binding->owner.kind == MODEL_OWNER_RIDER);
            uint32 required = subtype == 2 ? 4u : 8u;
            if ((binding->owner.actor.rider->motion.state_flags & required) && !(*local_flags & 4u))
            {
                *local_flags |= 4u;
                hd_free_effect_emit(binding, view, player, effect, age, 0, 1, variant == 2, 25650, 0, -1);
            }
            if (subtype == 0)
                hd_free_effect_emit(binding, view, player, effect, age, 1, 2, (uint32)variant + (age >= 76), 25650, 0, -1);
            break;
        }
        case 3:
            hd_free_effect_emit(binding, view, player, effect, age, 0, 2, (uint32)variant, 0, 0, -1);
            break;
        case 4:
            XASSERT(effect->frame < EFFECT_FRAME_COUNT);
            if (effect->frame < EFFECT_FRAME_COUNT)
                hd_free_effect_emit(binding, view, player, effect, age, 0, 8, 0, 0, 2, effect->frame_tex[effect->frame]);
            break;
        case 6:
            hd_free_effect_emit(binding, view, player, effect, age, 0, 9, age & 1u, 25650, 0, -1);
            break;
        case 7:
        {
            const ACTOR_SPATIAL *spatial = model_owner_spatial(binding);
            XASSERT(spatial);
            if (!spatial)
                return;
            variant = effect->flags & 1u ? variant + ((uint32)spatial->speed <= 0x7FFFFu) : effect->duration >> 1 < age;
            hd_free_effect_emit(binding, view, player, effect, age, 0, 2, (uint32)variant, 0, 0, -1);
            break;
        }
        default:
            break;
    }
}

static void hd_model_effects_capture(void)
{
    for (struct HD_MODEL_STATE *state = model_states; state; state = state->next)
    {
        MODEL_BINDING *binding = state->owner;
        for (uint32 player = 0; player < complete_frame.views; ++player)
        {
            HD_MODEL_VIEW *view = &state->views[player];
            if (view->pose_step != model_step || view->step != model_step || !hd_model_scene_visible(view, player))
                continue;
            uint32 kind = (geometry_model_header(view->geometry).flags & 0x78u) >> 3;
            if (binding->flags & 0x80u)
                hd_model_shadow_capture(binding, view, player);
            if (kind == 2 && (binding->flags >> 18 & 1u) && hd_model_part(binding) == 0)
                hd_model_glow_capture(binding, view, player);
            else if (kind == 5 && model_contact_effect_active(binding))
                hd_model_contact_capture(binding, view, player);
            sint32 slot = (sint8)binding->effect_head;
            if (slot < 0)
                continue;
            XASSERT(slot < EFFECT_COUNT);
            if (slot >= EFFECT_COUNT)
                continue;
            if (hd_model_part(binding) > 0 && (effect_pool.entries[slot].command >> 6 & 15u) < 5)
                continue;
            uint32 local_flags = 0;
            for (uint32 visited = 0; slot >= 0 && visited < EFFECT_COUNT; ++visited)
            {
                XASSERT(slot < EFFECT_COUNT);
                if (slot >= EFFECT_COUNT)
                    break;
                const EFFECT *effect = &effect_pool.entries[slot];
                uint32 mode = effect->command >> 10 & 15u;
                if ((effect->command >> 6 & 15u) == 5 && mode != 0 && mode != 4)
                    hd_model_sprite_capture(binding, view, player, effect);
                else if ((effect->command >> 6 & 15u) != 5 && mode != 4)
                    hd_free_effect_capture(binding, view, player, effect, &local_flags);
                slot = (sint32)(effect->command << 26) >> 26;
            }
        }
    }
}

static void hd_effect_order_insert(const HD_EFFECT_QUAD **ordered, uint32 *count, const HD_EFFECT_QUAD *snapshot)
{
    uint32 insertion = *count;
    /* Original effect OT order is descending bucket, then reverse publication */
    while (insertion && (ordered[insertion - 1]->bucket < snapshot->bucket || (ordered[insertion - 1]->bucket == snapshot->bucket && ordered[insertion - 1]->sequence < snapshot->sequence)))
    {
        ordered[insertion] = ordered[insertion - 1];
        --insertion;
    }
    ordered[insertion] = snapshot;
    ++*count;
}

static sint32 hd_effects_draw(uint32 player, float phase, const float uniforms[32])
{
    uint32 count = 0, needed = EFFECT_COUNT * 2;
    for (struct HD_MODEL_STATE *state = model_states; state; state = state->next)
    {
        const HD_EFFECT_QUAD *attachment = &state->views[player].attachment;
        needed += attachment->step == model_step && attachment->epoch == model_epoch;
    }
    if (effect_capacity[player] < needed)
    {
        XASSERT(needed <= UINT32_MAX / (6u * sizeof(VID_VERTEX3D)));
        const HD_EFFECT_QUAD **ordered = realloc(effect_order[player], (size_t)needed * sizeof(*ordered));
        XASSERT(ordered);
        effect_order[player] = ordered;
        vid_mesh_free(effect_mesh[player]);
        effect_mesh[player] = vid_mesh_create_3d(needed * 6u);
        effect_capacity[player] = needed;
    }
    XASSERT(effect_mesh[player]);
    VID_VERTEX3D *vertices = vid_mesh_data_3d(effect_mesh[player]);
    const HD_EFFECT_QUAD **ordered = effect_order[player];
    uint32 quads = 0;
    for (struct HD_MODEL_STATE *state = model_states; state; state = state->next)
    {
        const HD_EFFECT_QUAD *attachment = &state->views[player].attachment;
        if (attachment->step == model_step && attachment->epoch == model_epoch)
            hd_effect_order_insert(ordered, &quads, attachment);
    }
    for (uint32 slot = 0; slot < EFFECT_COUNT; ++slot)
    {
        for (uint32 quad = 0; quad < 2; ++quad)
        {
            const HD_EFFECT_QUAD *snapshot = &effect_quads[slot][player][quad];
            if (snapshot->step != model_step || snapshot->epoch != model_epoch)
                continue;
            hd_effect_order_insert(ordered, &quads, snapshot);
        }
    }
    for (uint32 quad = 0; quad < quads; ++quad)
    {
        const HD_EFFECT_QUAD *snapshot = ordered[quad];
        static const uint32 corners[6] = {0, 1, 2, 1, 3, 2};
        for (uint32 vertex = 0; vertex < 6; ++vertex)
        {
            uint32 corner = corners[vertex];
            const VECTORF *previous = &snapshot->previous[corner], *current = &snapshot->current[corner];
            VID_VERTEX3D *output = &vertices[count++];
            *output = (VID_VERTEX3D){0};
            output->pos[0] = previous->vx + (current->vx - previous->vx) * phase;
            output->pos[1] = previous->vy + (current->vy - previous->vy) * phase;
            output->pos[2] = previous->vz + (current->vz - previous->vz) * phase;
            output->pos[3] = 1;
            output->uv[0] = snapshot->uv[corner].u;
            output->uv[1] = snapshot->uv[corner].v;
            output->color[0] = (float)(snapshot->color & 255u);
            output->color[1] = (float)(snapshot->color >> 8 & 255u);
            output->color[2] = (float)(snapshot->color >> 16 & 255u);
            output->color[3] = 255;
            output->extra[0] = (float)snapshot->page;
            output->extra[1] = (float)snapshot->clut;
            output->extra[2] = (float)(5u | (snapshot->raw ? 2u : 0u));
        }
    }
    if (!count)
        return 1;
    vid_mesh_commit(effect_mesh[player]);
    vid_uniforms(uniforms, 8);
    for (uint32 first = 0; first < count; first += 6)
    {
        uint32 passes[2] = {HD_PASS_CUTOUT, HD_PASS_HALF + ((uint32)vertices[first].extra[0] >> 5 & 3u)};
        for (uint32 part = 0; part < 2; ++part)
        {
            uint32 pass = passes[part];
            if (!effect_materials[pass])
            {
                effect_materials[pass] = vid_mat_create();
                XASSERT(effect_materials[pass]);
                VID_MATERIAL_DATA *data = vid_mat_data(effect_materials[pass]);
                *data = *vid_mat_read(render_resources.world[pass]);
                data->shader = render_resources.effect_shader;
                data->params[3] = 0;
                vid_mat_commit(effect_materials[pass]);
            }
            vid_pass(effect_materials[pass]);
            if (!vid_submit(effect_mesh[player], NULL, first, 6))
                return 0;
        }
    }
    return 1;
}

static void hd_effects_free(void)
{
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        vid_mesh_free(effect_mesh[player]);
        effect_mesh[player] = NULL;
        free(effect_order[player]);
        effect_order[player] = NULL;
        effect_capacity[player] = 0;
    }
    for (uint32 pass = 0; pass < HD_PASS_COUNT; ++pass)
    {
        vid_mat_free(effect_materials[pass]);
        effect_materials[pass] = NULL;
    }
    memset(effect_quads, 0, sizeof(effect_quads));
    effect_capture.source = NULL;
}

void hd_history_reset(void)
{
    uint64 previous_epoch = model_epoch++;
    hd_model_histories_freeze(previous_epoch);
    hd_effect_histories_freeze(previous_epoch);
    hd_background_histories_freeze(previous_epoch);
    hd_sun_histories_freeze(previous_epoch);
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        camera_history[player].previous = camera_history[player].current;
        camera_history[player].valid = 0;
    }
}

void hd_step_begin(void)
{
    ++model_step;
    memset(effect_sequence, 0, sizeof(effect_sequence));
    uint32 player;
    for (player = 0; player < CAMERA_COUNT; ++player)
    {
        camera_history[player].previous = camera_history[player].current;
    }
}

void hd_camera_history_reset(const CAMERA *camera)
{
    uintptr offset = (uintptr)camera - (uintptr)cameras;
    XASSERT(offset < sizeof(cameras) && offset % sizeof(*camera) == 0);
    uint32 player = (uint32)(offset / sizeof(*camera));
    camera_history[player].previous = camera_history[player].current;
    camera_history[player].valid = 0;
    hd_sun_invalidate_samples(player);
}

static uint32 hd_camera_same_target(const CAMERA_TARGET *previous, const CAMERA_TARGET *current)
{
    if (previous->kind != current->kind)
        return 0;
    if (current->kind == CAMERA_TARGET_RIDER)
        return previous->actor.rider == current->actor.rider;
    if (current->kind == CAMERA_TARGET_BODY)
        return previous->actor.body == current->actor.body;
    return current->kind == CAMERA_TARGET_NONE;
}

void hd_camera_capture(uint32 player)
{
    const CAMERA *camera;
    sint32 position[3];
    XASSERT(player < CAMERA_COUNT);
    camera = &cameras[player];
    position[0] = camera->spatial.position.x;
    position[1] = camera->spatial.position.y;
    position[2] = camera->spatial.position.z;
    hd_pose_read(&camera_history[player].current, position, camera->spatial.world_basis.values);
    const sint32 *director_target = camera->director.active ? camera->director.target.position : NULL;
    if (!camera_history[player].valid || camera_history[player].mode != camera->mode || camera->mode_ticks < camera_history[player].mode_ticks || !hd_camera_same_target(&camera_history[player].tracked, &camera->tracked) || camera_history[player].director_target != director_target)
    {
        hd_camera_history_reset(camera);
    }
    camera_history[player].mode = camera->mode;
    camera_history[player].mode_ticks = camera->mode_ticks;
    camera_history[player].tracked = camera->tracked;
    camera_history[player].director_target = director_target;
    camera_history[player].valid = 1;
}

static void hd_scene_scanout(uint32 player, const PSX_RECT *scanout, sint32 offset_x, sint32 offset_y)
{
    PSX_RECT clip = scene_views[player].clip;
    float center_x = clip.x + scene_views[player].width * 0.5f + scene_views[player].offset[0] + offset_x;
    float center_y = clip.y + scene_views[player].height * 0.5f + scene_views[player].offset[1] + offset_y;
    sint32 left = clip.x + offset_x, top = clip.y + offset_y;
    sint32 right = left + clip.w, bottom = top + clip.h;
    left = left < 0 ? 0 : left;
    top = top < 0 ? 0 : top;
    right = right > scanout->w ? scanout->w : right;
    bottom = bottom > scanout->h ? scanout->h : bottom;
    XASSERT(right > left && bottom > top);
    if (right <= left || bottom <= top)
        return;
    /* Preserve the native principal point inside the actual visible scanout */
    scene_views[player].clip = (PSX_RECT){(sint16)left, (sint16)top, (sint16)(right - left), (sint16)(bottom - top)};
    scene_views[player].width = (float)(right - left);
    scene_views[player].height = (float)(bottom - top);
    scene_views[player].offset[0] = center_x - left - scene_views[player].width * 0.5f;
    scene_views[player].offset[1] = center_y - top - scene_views[player].height * 0.5f;
    scene_views[player].frame_width = scanout->w;
    scene_views[player].frame_height = scanout->h;
}

void hd_scene_capture(uint32 player, const uint32 *resources, uint32 count)
{
    uint32 entry;
    const RACE_VIEW *view;
    XASSERT(player < CAMERA_COUNT && count <= HD_VIEW_SCENES);
    view = race_views[player];
    XASSERT(view);
    scene_views[player].count = count;
    for (entry = 0; entry < count; ++entry)
    {
        XASSERT(resources[entry] == UINT32_MAX || resources[entry] < HD_SCENE_COUNT);
        scene_views[player].indices[entry] = resources[entry];
        scene_views[player].loaded_ids[entry] = resources[entry] != UINT32_MAX ? scene_state.resources[resources[entry]].loaded_id : UINT32_MAX;
    }
    scene_views[player].focal = (float)render_context.projection_distance;
    scene_views[player].far_depth = (float)view->far_depth;
    scene_views[player].width = (float)render_context.width;
    scene_views[player].height = (float)render_context.height;
    scene_views[player].frame_width = render_context.width;
    scene_views[player].frame_height = render_context.height;
    scene_views[player].clip = (PSX_RECT){0, 0, (sint16)render_context.width, (sint16)render_context.height};
    scene_views[player].offset[0] = scene_views[player].offset[1] = 0.0f;
    if (cur_session->player_count == 2)
    {
        const RENDER_VIEW *layout = render_context.active_view;
        scene_views[player].clip = layout->clip[player];
        scene_views[player].width = (float)layout->clip[player].w;
        scene_views[player].height = (float)layout->clip[player].h;
        scene_views[player].offset[0] = (float)layout->gte_offset[player].vx;
        scene_views[player].offset[1] = (float)layout->gte_offset[player].vy;
    }
    PSX_RECT scanout;
    if (gpu_get_scanout_rect(&scanout))
    {
        const DISPENV *display = &render_context.psyq.display_cache;
        hd_scene_scanout(player, &scanout, display->disp.x - scanout.x, display->disp.y - scanout.y);
    }
}

static void hd_scene_face(const SCENE_RESOURCE *resource, const SCENE_FACE_HEADER *face, uint32 quad, VID_VERTEX16 *vertices, uint32 *indices, uint32 base)
{
    static const uint32 quad_order[4] = {0, 1, 3, 2};
    const SCENE_QUAD *quad_face = (const SCENE_QUAD *)face;
    const SCENE_TRIANGLE *triangle_face = (const SCENE_TRIANGLE *)face;
    const uint16 *source_indices = quad ? quad_face->indices_le : triangle_face->indices_le;
    UV uv[4] = {face->uv0, face->uv1, quad ? quad_face->uv2 : triangle_face->uv2, quad ? quad_face->uv3 : (UV){0}};
    uint32 flags = face->flags_le;
    uint32 window = scene_face_texture_window(flags) & 0xFFFFFu;
    uint32 color = scene_render.colors[flags >> 16 & 255u];
    uint32 corner;
    for (corner = 0; corner < (quad ? 4u : 3u); ++corner)
    {
        uint32 source_corner = quad ? quad_order[corner] : corner;
        const SCENE_VERTEX *source = scene_vertex_span(&resource->vertex_buffer, source_indices[source_corner], 1);
        VID_VERTEX16 *vertex = vertices + corner;
        *vertex = (VID_VERTEX16){0};
        vertex->pos[0] = (sint16)source->x_le;
        vertex->pos[1] = (sint16)source->y_le;
        vertex->pos[2] = (sint16)source->z_le;
        vertex->pos[3] = 1;
        vertex->uv[0] = uv[source_corner].u;
        vertex->uv[1] = uv[source_corner].v;
        vertex->color[0] = (uint8)color;
        vertex->color[1] = (uint8)(color >> 8);
        vertex->color[2] = (uint8)(color >> 16);
        vertex->color[3] = 255;
        vertex->tex[0] = face->attribute1_le;
        vertex->tex[1] = face->attribute0_le;
        vertex->tex[2] = (uint16)(129u | (flags & 4u));
        vertex->tex[3] = (uint16)window;
        vertex->rect[0] = (uint16)(window >> 16);
    }
    indices[0] = base;
    indices[1] = base + 1;
    indices[2] = base + 2;
    if (quad)
    {
        /* Reverse the GPU quad's second triangle to retain the face winding */
        indices[3] = base + 1;
        indices[4] = base + 3;
        indices[5] = base + 2;
    }
}

typedef struct HD_SCENE_BUILDER
{
    VID_VERTEX16 *vertices;
    uint32 *indices;
    uint32 vertex_count, index_count;
} HD_SCENE_BUILDER;

static void hd_scene_quad(HD_SCENE_BUILDER *build, const VECTORF positions[4], const uint16 uv[4], const uint32 colors[4], uint16 page, uint16 clut, uint32 flags)
{
    static const uint32 order[4] = {0, 1, 3, 2};
    uint32 base = build->vertex_count;
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        uint32 source = order[corner];
        VID_VERTEX16 *vertex = &build->vertices[build->vertex_count++];
        *vertex = (VID_VERTEX16){0};
        vertex->pos[3] = 1;
        vertex->extra[0] = positions[source].vx;
        vertex->extra[1] = positions[source].vy;
        vertex->extra[2] = positions[source].vz;
        vertex->uv[0] = uv[source] & 255u;
        vertex->uv[1] = uv[source] >> 8;
        vertex->color[0] = (uint8)colors[source];
        vertex->color[1] = (uint8)(colors[source] >> 8);
        vertex->color[2] = (uint8)(colors[source] >> 16);
        vertex->color[3] = 255;
        vertex->tex[0] = page;
        vertex->tex[1] = clut;
        vertex->tex[2] = (uint16)(flags | 128u);
    }
    static const uint32 triangles[6] = {0, 1, 2, 1, 3, 2};
    for (uint32 index = 0; index < 6; ++index)
    {
        build->indices[build->index_count++] = base + triangles[index];
    }
}

static void hd_scene_group(HD_SCENE_BUILDER *build, const SCENE_RESOURCE *resource, uint32 group, uint32 shaded)
{
    const SCENE_FACE_GROUP *faces = scene_face_group(&resource->face_groups, group);
    uint32 offset = faces->packet_offset_le;
    for (uint32 quad = 0; quad < 2; ++quad)
    {
        uint32 count = quad ? faces->quad_count_le : faces->triangle_count_le;
        for (uint32 face = 0; face < count; ++face)
        {
            const SCENE_FACE_HEADER *source = scene_face_record(shaded ? &resource->low_faces : &resource->high_faces, offset, quad);
            VID_VERTEX16 *vertices = build->vertices + build->vertex_count;
            hd_scene_face(resource, source, quad, vertices, build->indices + build->index_count, build->vertex_count);
            if (shaded)
            {
                static const uint32 order[4] = {0, 1, 3, 2};
                const uint16 *indices = quad ? ((const SCENE_QUAD *)source)->indices_le : ((const SCENE_TRIANGLE *)source)->indices_le;
                uint32 window = scene_shaded_texture_window(source->flags_le) & 0xFFFFFu;
                for (uint32 corner = 0; corner < (quad ? 4u : 3u); ++corner)
                {
                    const SCENE_VERTEX *vertex = scene_vertex_span(&resource->vertex_buffer, indices[quad ? order[corner] : corner], 1);
                    uint32 color = scene_render.colors[vertex->shade];
                    vertices[corner].color[0] = (uint8)color;
                    vertices[corner].color[1] = (uint8)(color >> 8);
                    vertices[corner].color[2] = (uint8)(color >> 16);
                    vertices[corner].tex[3] = (uint16)window;
                    vertices[corner].rect[0] = (uint16)(window >> 16);
                }
            }
            uint32 slot = (uint32)(resource - scene_state.resources);
            uint32 kind = !shaded;
            const HD_SOURCE_FACE *material = &scene_sources[slot].faces[kind][offset / 4u];
            uint32 flags = material->flags;
            uint32 window = shaded ? scene_shaded_texture_window(flags) : scene_face_texture_window((flags & ~255u) | (((flags >> 4 & 15u) == 15u ? 30u : (flags >> 4 & 15u)) << 3) | (flags & 15u));
            window &= 0xFFFFFu;
            RESOURCE_MATERIAL special = {0};
            uint32 page_slot = 0;
            if ((material->page >> 10 & 31u) == 30u)
            {
                special.texture_index = flags >> 8 & 255u;
                scene_render_special_material(&special);
            }
            else
            {
                sint32 page = hd_source_page_find(hd_scene_source_id(resource, kind, material->page));
                XASSERT(page >= 0);
                page_slot = (uint32)page + 1u;
                XASSERT((flags >> 8 & 255u) < 32u);
            }
            static const uint32 source_order[4] = {0, 1, 3, 2};
            for (uint32 corner = 0; corner < (quad ? 4u : 3u); ++corner)
            {
                UV uv = material->uv[quad ? source_order[corner] : corner];
                vertices[corner].uv[0] = uv.u;
                vertices[corner].uv[1] = (uint8)(uv.v + (page_slot ? 0 : special.v_offset));
                vertices[corner].tex[0] = page_slot ? 0 : special.page;
                vertices[corner].tex[1] = page_slot ? (uint16)(((kind ? 96u : 224u) + (flags >> 8 & 255u)) << 6 | 3u) : special.clut;
                vertices[corner].tex[2] = (uint16)(129u | (flags & 4u) | (page_slot ? 64u : 0u));
                vertices[corner].tex[3] = (uint16)window;
                vertices[corner].rect[0] = (uint16)(window >> 16);
                vertices[corner].rect[1] = (uint16)page_slot;
            }
            build->vertex_count += quad ? 4 : 3;
            build->index_count += quad ? 6 : 3;
            offset += quad ? sizeof(SCENE_QUAD) : sizeof(SCENE_TRIANGLE);
        }
    }
}

static void hd_road_edges(const VECTORF source[4], float near_fraction, float far_fraction, VECTORF positions[4])
{
    static const uint32 starts[4] = {0, 0, 3, 3};
    static const uint32 ends[4] = {1, 1, 2, 2};
    const float fractions[4] = {near_fraction, far_fraction, far_fraction, near_fraction};
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        const VECTORF *start = &source[starts[corner]], *end = &source[ends[corner]];
        float phase = fractions[corner];
        positions[corner] = (VECTORF){start->vx + (end->vx - start->vx) * phase, start->vy + (end->vy - start->vy) * phase, start->vz + (end->vz - start->vz) * phase};
    }
}

static uint32 hd_road_marks(const SCENE_ROAD_STYLE *style)
{
    uint32 count = 0;
    for (uint32 segment = 0; segment < style->segments; ++segment)
    {
        uint32 marks = style->side_marks >> (4 * segment);
        count += (marks & 3u) != 0;
        count += (marks & 12u) != 0;
    }
    return count;
}

static void hd_road_patch(HD_SCENE_BUILDER *build, const SCENE_RESOURCE *resource, const SCENE_QUAD *face, HD_ROAD_PATCH *patch, const uint16 cluts[17], uint16 page)
{
    VECTORF source[4];
    uint32 shades[4];
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        patch->vertices[corner] = face->indices_le[corner];
        const SCENE_VERTEX *vertex = scene_vertex_span(&resource->vertex_buffer, patch->vertices[corner], 1);
        source[corner] = (VECTORF){(float)(sint16)vertex->x_le, (float)(sint16)vertex->y_le, (float)(sint16)vertex->z_le};
        shades[corner] = vertex->shade;
    }
    {
        SCENE_ROAD_STYLE style;
        scene_road_style(face->header.flags_le, 0, &style);
        HD_SCENE_RANGE *range = &patch->surface;
        range->first = build->index_count;
        float step = (float)style.step / 4096.0f;
        sint32 shade_step[2] = {(sint32)floorf(((float)shades[1] - shades[0]) * step), (sint32)floorf(((float)shades[2] - shades[3]) * step)};
        for (uint32 segment = 0; segment < style.segments; ++segment)
        {
            VECTORF positions[4];
            uint16 uv[4] = {style.uv[segment][0], style.uv[segment][2], style.uv[segment][3], style.uv[segment][1]};
            uint32 palette[4] = {(uint8)(shades[0] + shade_step[0] * segment), segment + 1 == style.segments ? shades[1] : (uint8)(shades[0] + shade_step[0] * (segment + 1)), segment + 1 == style.segments ? shades[2] : (uint8)(shades[3] + shade_step[1] * (segment + 1)), (uint8)(shades[3] + shade_step[1] * segment)};
            uint32 colors[4];
            for (uint32 corner = 0; corner < 4; ++corner)
            {
                colors[corner] = scene_render.colors[palette[corner]];
            }
            hd_road_edges(source, segment * step, segment + 1 == style.segments ? 1.0f : (segment + 1) * step, positions);
            uint32 clut = style.clut_index[segment];
            hd_scene_quad(build, positions, uv, colors, page, cluts[clut], 5u | (clut == 16 ? 32u : 0u));
        }
        range->count = build->index_count - range->first;
        HD_SCENE_RANGE *marks_range = &patch->marks;
        marks_range->first = build->index_count;
        /* Native OT publication draws these opaque bands over the textured strips */
        for (uint32 segment = 0; segment < style.segments; ++segment)
        {
            uint32 marks = style.side_marks >> (4 * segment);
            uint16 uv[4] = {0};
            uint32 colors[4] = {style.side_color, style.side_color, style.side_color, style.side_color};
            for (uint32 far_edge = 0; far_edge < 2; ++far_edge)
            {
                if (!(marks & (far_edge ? 12u : 3u)))
                    continue;
                float endpoint = far_edge ? (segment + 1 == style.segments ? 1.0f : (segment + 1) * step) : segment * step;
                float near_fraction = endpoint + step * (far_edge ? -3.0f : 1.0f) / 64.0f;
                float far_fraction = endpoint + step * (far_edge ? -1.0f : 3.0f) / 64.0f;
                VECTORF positions[4];
                hd_road_edges(source, near_fraction, far_fraction, positions);
                hd_scene_quad(build, positions, uv, colors, 0, 0, 4);
            }
        }
        marks_range->count = build->index_count - marks_range->first;
    }
    UV checker_uv[4];
    uint16 checker_page, checker_clut;
    uint16 uv[4];
    uint32 colors[4];
    scene_checker_material(checker_uv, &checker_page, &checker_clut);
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        uv[corner] = checker_uv[corner].uv;
        colors[corner] = scene_render.colors[shades[corner]];
    }
    patch->checker.first = build->index_count;
    hd_scene_quad(build, source, uv, colors, checker_page, checker_clut, 5);
    patch->checker.count = build->index_count - patch->checker.first;
}

static void hd_scene_build(uint32 slot)
{
    const SCENE_RESOURCE *resource = &scene_state.resources[slot];
    HD_SCENE_CACHE *cache = &scene_cache[slot];
    uint32 base_groups = resource->model->base_group_count_le;
    uint32 roads = resource->model->road_group_count_le;
    uint32 groups = base_groups + roads;
    uint64 vertices = 0, indices = 0;
    cache->groups = groups;
    cache->road_count = roads;
    cache->has_low = resource->low_faces.allocation != NULL;
    cache->high = (HD_SCENE_RANGE *)calloc(groups ? groups : 1, sizeof(*cache->high));
    cache->low = (HD_SCENE_RANGE *)calloc(roads ? roads : 1, sizeof(*cache->low));
    XASSERT(cache->high && cache->low);
    for (uint32 group = 0; group < groups + (cache->has_low ? roads : 0); ++group)
    {
        const SCENE_FACE_GROUP *faces = scene_face_group(&resource->face_groups, group);
        vertices += (uint64)faces->triangle_count_le * 3 + (uint64)faces->quad_count_le * 4;
        indices += (uint64)faces->triangle_count_le * 3 + (uint64)faces->quad_count_le * 6;
    }
    if (cache->has_low)
    {
        for (uint32 row = 0; row < roads; ++row)
        {
            const SCENE_FACE_GROUP *group = scene_face_group(&resource->face_groups, base_groups + 2 * roads + row);
            for (uint32 quad = 0; quad < group->quad_count_le; ++quad)
            {
                const SCENE_QUAD *face = (const SCENE_QUAD *)scene_face_record(&resource->low_faces, group->packet_offset_le + quad * sizeof(*face), 1);
                SCENE_ROAD_STYLE style;
                scene_road_style(face->header.flags_le, 0, &style);
                uint32 quads = 1 + style.segments + hd_road_marks(&style);
                vertices += (uint64)quads * 4;
                indices += (uint64)quads * 6;
                ++cache->patch_count;
            }
        }
    }
    XASSERT(vertices <= UINT32_MAX && indices <= UINT32_MAX && indices <= SIZE_MAX / sizeof(*cache->topology));
    cache->ready = 1;
    cache->origin = (VECTORF){(float)(sint32)resource->model->origin_le[0], (float)(sint32)resource->model->origin_le[1], (float)(sint32)resource->model->origin_le[2]};
    if (!indices)
        return;
    cache->mesh = vid_mesh_create_16((uint32)vertices);
    cache->indices = vid_index_create((uint32)indices);
    cache->topology = (uint32 *)malloc((size_t)indices * sizeof(*cache->topology));
    cache->patches = (HD_ROAD_PATCH *)calloc(cache->patch_count ? cache->patch_count : 1, sizeof(*cache->patches));
    XASSERT(cache->mesh && cache->indices && cache->topology && cache->patches);
    HD_SCENE_BUILDER build = {vid_mesh_data_16(cache->mesh), cache->topology, 0, 0};
    for (uint32 group = 0; group < groups; ++group)
    {
        cache->high[group].first = build.index_count;
        hd_scene_group(&build, resource, group, 0);
        cache->high[group].count = build.index_count - cache->high[group].first;
    }
    if (cache->has_low)
    {
        for (uint32 row = 0; row < roads; ++row)
        {
            cache->low[row].first = build.index_count;
            hd_scene_group(&build, resource, groups + row, 1);
            cache->low[row].count = build.index_count - cache->low[row].first;
        }
        uint32 patch = 0;
        for (uint32 row = 0; row < roads; ++row)
        {
            const SCENE_FACE_GROUP *group = scene_face_group(&resource->face_groups, base_groups + 2 * roads + row);
            for (uint32 quad = 0; quad < group->quad_count_le; ++quad)
            {
                const SCENE_QUAD *face = (const SCENE_QUAD *)scene_face_record(&resource->low_faces, group->packet_offset_le + quad * sizeof(*face), 1);
                cache->patches[patch].row = row;
                cache->patches[patch].quad = quad;
                hd_road_patch(&build, resource, face, &cache->patches[patch++], cache->road_cluts, cache->road_page);
            }
        }
        XASSERT(patch == cache->patch_count);
    }
    XASSERT(build.vertex_count == vertices && build.index_count == indices);
    cache->count = build.index_count;
    cache->decal_first = cache->count;
    memcpy(vid_index_data(cache->indices), cache->topology, (size_t)cache->count * sizeof(*cache->topology));
    vid_mesh_commit(cache->mesh);
    vid_index_commit(cache->indices, cache->count);
    vid_mesh_static(cache->mesh);
}

void hd_scene_materials_capture(uint32 player)
{
    XASSERT(player < CAMERA_COUNT);
    scene_road_material(&scene_views[player].road_page, scene_views[player].road_cluts);
    scene_views[player].checker_valid = race_layout.selected_checker != NULL;
    if (scene_views[player].checker_valid)
        scene_views[player].checker = *race_layout.selected_checker;
}

static void hd_scene_append_range(HD_SCENE_CACHE *cache, HD_SCENE_RANGE range, uint32 *count, uint32 *changed)
{
    uint32 *destination = vid_index_data(cache->indices) + *count;
    const uint32 *source = cache->topology + range.first;
    size_t bytes = (size_t)range.count * sizeof(*source);
    if (memcmp(destination, source, bytes))
    {
        memcpy(destination, source, bytes);
        *changed = 1;
    }
    *count += range.count;
}

static void hd_scene_select(HD_SCENE_CACHE *cache, const SCENE_RESOURCE *resource, const RACE_CHECKER *checker)
{
    if (!cache->has_low)
        return;
    uint32 count = 0, changed = 0;
    uint32 base_groups = cache->groups - cache->road_count;
    for (uint32 group = 0; group < base_groups; ++group)
    {
        hd_scene_append_range(cache, cache->high[group], &count, &changed);
    }
    for (uint32 row = 0; row < cache->road_count; ++row)
    {
        hd_scene_append_range(cache, cache->low[row], &count, &changed);
    }
    for (uint32 patch = 0; patch < cache->patch_count; ++patch)
    {
        hd_scene_append_range(cache, cache->patches[patch].surface, &count, &changed);
    }
    cache->decal_first = count;
    for (uint32 patch = 0; patch < cache->patch_count; ++patch)
    {
        hd_scene_append_range(cache, cache->patches[patch].marks, &count, &changed);
    }
    if (checker && checker->resource_id == resource->loaded_id && cache->road_count)
    {
        uint32 row = checker->row < cache->road_count ? checker->row : cache->road_count - 1;
        const SCENE_FACE_GROUP *group = scene_face_group(&resource->face_groups, base_groups + 2 * cache->road_count + row);
        if (group->quad_count_le)
        {
            uint32 quad = checker->quad < group->quad_count_le ? checker->quad : group->quad_count_le - 1;
            for (uint32 patch = 0; patch < cache->patch_count; ++patch)
            {
                if (cache->patches[patch].row == row && cache->patches[patch].quad == quad)
                {
                    hd_scene_append_range(cache, cache->patches[patch].checker, &count, &changed);
                    break;
                }
            }
        }
    }
    if (changed || cache->count != count)
        vid_index_commit(cache->indices, count);
    cache->count = count;
}

static void hd_camera_clip(float uniforms[32], float far_depth)
{
    XASSERT(far_depth > 1.0f);
    uniforms[14] = 1.0f;
    uniforms[15] = far_depth;
}

sint32 hd_scene_draw(uint32 player, float phase, VID_RECT viewport)
{
    HD_POSE camera;
    MATRIXF rotation;
    uint32 entry;
    float aspect, uniforms[32] = {0};
    XASSERT(player < CAMERA_COUNT && viewport.w > 0 && viewport.h > 0);
    XASSERT(scene_views[player].width > 0 && scene_views[player].height > 0);
    hd_resources_init();
    hd_vram_update();
    hd_source_pages_update();
    hd_pose_interpolate(&camera_history[player].previous, &camera_history[player].current, phase, &camera);
    QuatMatrixf(&camera.orientation, &rotation);
    aspect = (float)viewport.w / viewport.h;
    float pixel_aspect = (4.0f / 3.0f) * scene_views[player].frame_height / scene_views[player].frame_width;
    uniforms[12] = scene_views[player].focal * (2.0f / scene_views[player].height) * pixel_aspect / aspect;
    uniforms[13] = scene_views[player].focal * (2.0f / scene_views[player].height) * (3413.0f / 4096.0f);
    hd_camera_clip(uniforms, scene_views[player].far_depth);
    uniforms[16] = scene_views[player].offset[0] * uniforms[12] / scene_views[player].focal;
    uniforms[17] = -scene_views[player].offset[1] * 2.0f / scene_views[player].height;
    vid_viewport(viewport);
    hd_sun_viewport(player, viewport);
    if (!hd_background_draw(player, phase, &rotation, uniforms))
        return 0;
    vid_uniforms(uniforms, 8);
    uniforms[24] = (float)(player * HD_ACTOR_SHADOW_CASCADES);
    uniforms[25] = actor_shadows.ready ? (float)actor_shadows.count[player] : 0;
    uniforms[28] = (sun_state.shadow_color & 255u) / 255.0f;
    uniforms[29] = (sun_state.shadow_color >> 8 & 255u) / 255.0f;
    uniforms[30] = (sun_state.shadow_color >> 16 & 255u) / 255.0f;
    vid_pass(render_resources.world[HD_PASS_OPAQUE]);
    for (entry = 0; entry < scene_views[player].count; ++entry)
    {
        uint32 slot = scene_views[player].indices[entry];
        uint32 row, column;
        VECTORF relative;
        if (slot == UINT32_MAX || !scene_state.resources[slot].model || !(scene_state.resources[slot].flags & 8u))
            continue;
        HD_SCENE_CACHE *cache = &scene_cache[slot];
        if (cache->ready && cache->has_low && (cache->road_page != scene_views[player].road_page || memcmp(cache->road_cluts, scene_views[player].road_cluts, 16 * sizeof(uint16))))
            hd_scene_invalidate(&scene_state.resources[slot]);
        if (!cache->ready)
        {
            cache->road_page = scene_views[player].road_page;
            memcpy(cache->road_cluts, scene_views[player].road_cluts, sizeof(cache->road_cluts));
            hd_scene_build(slot);
        }
        if (!cache->mesh)
            continue;
        /* Scene vertices and origins use world/1024; coefficients keep unit scale */
        relative = (VECTORF){cache->origin.vx - camera.position.vx / 1024.0f, cache->origin.vy - camera.position.vy / 1024.0f, cache->origin.vz - camera.position.vz / 1024.0f};
        for (row = 0; row < 3; ++row)
        {
            for (column = 0; column < 3; ++column)
            {
                uniforms[row * 4 + column] = rotation.m[row][column];
            }
            uniforms[row * 4 + 3] = rotation.m[row][0] * relative.vx + rotation.m[row][1] * relative.vy + rotation.m[row][2] * relative.vz;
        }
        uniforms[20] = cache->origin.vx;
        uniforms[21] = cache->origin.vy;
        uniforms[22] = cache->origin.vz;
        uniforms[18] = (float)scene_views[player].road_cluts[16];
        hd_scene_select(cache, &scene_state.resources[slot], scene_views[player].checker_valid ? &scene_views[player].checker : NULL);
        vid_uniforms(uniforms, 8);
        vid_pass(render_resources.world[HD_PASS_OPAQUE]);
        if (cache->decal_first && !vid_submit(cache->mesh, cache->indices, 0, cache->decal_first))
            return 0;
        vid_pass(render_resources.road_marks);
        if (cache->count > cache->decal_first && !vid_submit(cache->mesh, cache->indices, cache->decal_first, cache->count - cache->decal_first))
            return 0;
    }
    for (uint32 row = 0; row < 3; ++row)
    {
        for (uint32 column = 0; column < 3; ++column)
        {
            uniforms[row * 4 + column] = rotation.m[row][column];
        }
        uniforms[row * 4 + 3] = -(rotation.m[row][0] * camera.position.vx + rotation.m[row][1] * camera.position.vy + rotation.m[row][2] * camera.position.vz) / 1024.0f;
    }
    uniforms[20] = uniforms[21] = uniforms[22] = 0;
    if (!hd_shadows_draw(player, phase, uniforms))
        return 0;
    if (!hd_models_draw(player, phase, uniforms))
        return 0;
    if (!hd_effects_draw(player, phase, uniforms))
        return 0;
    return 1;
}

void hd_og_capture(void)
{
    PSX_RECT display;
    size_t pixels;
    uint32 *storage;
    if (!gpu_get_scanout_rect(&display))
        return;
    XASSERT(display.w > 0 && display.h > 0);
    pixels = (size_t)display.w * display.h;
    if (pixels > og_image.capacity)
    {
        storage = (uint32 *)realloc(og_image.pixels, pixels * sizeof(*storage));
        XASSERT(storage);
        og_image.pixels = storage;
        og_image.capacity = pixels;
    }
    gpu_read_display(og_image.pixels, og_image.capacity, &og_image.width, &og_image.height);
}

sint32 hd_og_present(void)
{
    if (!og_image.width || !og_image.height)
        return xport_poll();
    return xport_present(og_image.pixels, og_image.width, og_image.height, 0, 0, og_image.width, og_image.height, WND_TITLE);
}

static void hd_frame_cancel(void)
{
    vid_cancel();
    for (uint32 player = 0; player < CAMERA_COUNT; ++player)
    {
        hd_sun_invalidate_samples(player);
    }
}

static sint32 hd_frame_render(float phase, uint32 offscreen)
{
    sint32 width = 0, height = 0;
    sint32 selected;
    uint32 player;
    if (!xport_window_init())
        return 0;
    vid_resize(&width, &height);
    hd_drawable_changed(width, height);
    if (width <= 0 || height <= 0)
        return 1;
    hd_resources_init();
    if (!complete_frame.target)
        complete_frame.target = vid_target_create_masked();
    XASSERT(complete_frame.target);
    if (complete_frame.scene_world && !hd_source_pages_ready())
    {
        if (!vid_begin(0, 0, 0))
            return 0;
        if (!vid_blit_target(complete_frame.target, 0))
        {
            vid_cancel();
            return 0;
        }
        return vid_end();
    }
    if (complete_frame.scene_world && !hd_actor_shadows_capture(phase))
        return 0;
    if (!vid_begin(0, 0, 0))
    {
        hd_frame_cancel();
        return 0;
    }
    selected = complete_frame.scene_world ? vid_target_select_offscreen_size(render_resources.world_target, (uint32)width, (uint32)height) : offscreen ? vid_target_select_offscreen_size(complete_frame.target, (uint32)width, (uint32)height) : vid_target_select(complete_frame.target);
    if (!selected)
    {
        hd_frame_cancel();
        return 0;
    }
    if (complete_frame.scene_world)
    {
        for (player = 0; player < complete_frame.views; ++player)
        {
            sun_views[player].visible = 0;
            const PSX_RECT *clip = &scene_views[player].clip;
            uint32 source_width = scene_views[player].frame_width;
            uint32 source_height = scene_views[player].frame_height;
            if (!source_width || !source_height)
                continue;
            sint32 left = (sint32)((sint64)width * clip->x / source_width);
            sint32 top = (sint32)((sint64)height * clip->y / source_height);
            sint32 right = (sint32)((sint64)width * (clip->x + clip->w) / source_width);
            sint32 bottom = (sint32)((sint64)height * (clip->y + clip->h) / source_height);
            if (right > left && bottom > top && !hd_scene_draw(player, phase, (VID_RECT){left, top, right - left, bottom - top}))
            {
                hd_frame_cancel();
                return 0;
            }
        }
    }
    if (complete_frame.scene_world)
    {
        if (!vid_end())
        {
            hd_frame_cancel();
            return 0;
        }
        for (player = 0; player < complete_frame.views; ++player)
        {
            if (!hd_sun_resolve(player, vid_target_texture(render_resources.world_target), width, height, offscreen))
            {
                hd_frame_cancel();
                return 0;
            }
        }
        if (!vid_begin(0, 0, 0))
        {
            hd_frame_cancel();
            return 0;
        }
        selected = offscreen ? vid_target_select_offscreen_size(complete_frame.target, (uint32)width, (uint32)height) : vid_target_select(complete_frame.target);
        if (!selected || !vid_blit_target(render_resources.world_target, 0))
        {
            hd_frame_cancel();
            return 0;
        }
        for (player = 0; player < complete_frame.views; ++player)
        {
            if (!sun_views[player].visible || !sun_views[player].visibility)
                continue;
            vid_viewport(sun_views[player].viewport);
            if (!hd_sun_foreground(player))
            {
                hd_frame_cancel();
                return 0;
            }
        }
    }
    if (!hd_ui_draw(width, height))
    {
        hd_frame_cancel();
        return 0;
    }
    sint32 rendered = vid_end();
    for (player = 0; player < complete_frame.views; ++player)
    {
        hd_flares_finish(sun_views[player].flares, rendered);
    }
    if (rendered && !offscreen)
        ++sun_presentation_stamp;
    if (!rendered)
    {
        for (uint32 player = 0; player < CAMERA_COUNT; ++player)
        {
            hd_sun_invalidate_samples(player);
        }
    }
    return rendered;
}

void hd_frame_scene(uint32 world)
{
    pause_frame.valid = 0;
    complete_frame.next_world = world != 0;
    complete_frame.scene_pending = 1;
    complete_frame.hold = 1;
    complete_frame.og_warmup = 0;
}

void hd_frame_begin(void)
{
    uint32 requested = xport_hd != 0;
    if (complete_frame.build_mode != requested)
    {
        hd_history_reset();
        complete_frame.og_warmup = 0;
    }
    complete_frame.build_mode = requested;
    gpu_set_raster(!requested);
    if (requested)
        hd_ui_capture_begin();
    complete_frame.hold = complete_frame.active_mode != requested || complete_frame.scene_pending;
}

uint32 hd_frame_commit(void)
{
    uint32 previous = complete_frame.active_mode;
    if (!complete_frame.build_mode && previous && ++complete_frame.og_warmup < 2)
    {
        /* Refill both software pages before publishing the first new OG display */
        complete_frame.hold = 1;
        return 0;
    }
    complete_frame.scene_world = complete_frame.next_world;
    complete_frame.views = cur_session->player_count;
    XASSERT(complete_frame.views <= CAMERA_COUNT);
    complete_frame.active_mode = complete_frame.build_mode;
    if (complete_frame.active_mode && complete_frame.scene_world)
        hd_model_effects_capture();
    complete_frame.scene_pending = 0;
    complete_frame.hold = 0;
    if (complete_frame.active_mode && (!complete_frame.target || previous != complete_frame.active_mode))
    {
        /* Seed the retained image before another catch-up step can wait for I/O */
        sint32 rendered = hd_frame_render(1.0f, 1);
        complete_frame.failed = !rendered;
        complete_frame.seeded = rendered && complete_frame.target && complete_frame.drawable_width > 0 && complete_frame.drawable_height > 0;
        XASSERT(rendered);
    }
    return previous != complete_frame.active_mode;
}

sint32 hd_frame_hold(void)
{
    sint32 width = 0, height = 0;
    if (complete_frame.failed)
        return 0;
    if (hd_pause_ready() && !loading_frame.mode && complete_frame.scene_world && (!complete_frame.active_mode || pause_frame.step == model_step))
        return complete_frame.active_mode ? hd_frame_render(1.0f, 0) : hd_pause_og_redraw();
    if (!complete_frame.active_mode)
        return hd_og_present();
    if (!xport_poll())
        return 0;
    vid_resize(&width, &height);
    hd_drawable_changed(width, height);
    if (width <= 0 || height <= 0 || !complete_frame.target)
        return 1;
    if (!vid_begin(0, 0, 0))
        return 0;
    if (loading_frame.mode)
    {
        if (!loading_frame.target)
            loading_frame.target = vid_target_create_masked();
        XASSERT(loading_frame.target);
        if (!vid_target_select(loading_frame.target))
        {
            vid_cancel();
            return 0;
        }
    }
    vid_viewport((VID_RECT){0, 0, width, height});
    sint32 background_ready = loading_frame.mode == 1 ? hd_ui_draw(width, height) : vid_blit_target(complete_frame.target, loading_frame.mode ? 1 : 0);
    if (!background_ready || (loading_frame.mode && !hd_loading_draw(width, height)))
    {
        vid_cancel();
        return 0;
    }
    return vid_end();
}

sint32 hd_frame_present(float phase)
{
    if (complete_frame.failed)
        return 0;
    if (hd_pause_ready() && !loading_frame.mode && complete_frame.scene_world)
    {
        complete_frame.seeded = 0;
        return complete_frame.active_mode ? hd_frame_render(1.0f, 0) : hd_pause_og_redraw();
    }
    if (!complete_frame.active_mode)
        return hd_og_present();
    if (complete_frame.hold || complete_frame.seeded)
    {
        complete_frame.seeded = 0;
        return hd_frame_hold();
    }
    return hd_frame_render(phase, 0);
}

void hd_free(void)
{
    hd_pause_free();
    hd_loading_free();
    hd_sun_free();
    for (uint32 mask = 0; mask < 2; ++mask)
    {
        for (uint32 pass = 0; pass < HD_PASS_COUNT; ++pass)
        {
            vid_mat_free(shadow_materials[mask][pass]);
            shadow_materials[mask][pass] = NULL;
        }
    }
    hd_effects_free();
    hd_background_reset();
    hd_models_reset();
    hd_ui_free();
    hd_resources_free();
    hd_scene_reset();
    vid_target_free(complete_frame.target);
    complete_frame.target = NULL;
    complete_frame.active_mode = complete_frame.build_mode = 0;
    hd_history_reset();
    free(og_image.pixels);
    og_image.pixels = NULL;
    og_image.capacity = 0;
    og_image.width = og_image.height = 0;
}
