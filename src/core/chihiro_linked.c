/*
 * ChihiroStation - linked cabinets in splitscreen: two of the game's machines, each with a player, side by side.
 *
 * xbased is one machine for the whole program, so the app holds its core twice (tools/build-xbased.sh: xbased_retro_*
 * and xbased2_retro_*), as NaomiStation holds Flycast for F355's cabinets. What host.c drives as the core is here
 * (chihiro_retro_*): for one machine it hands everything on to the first copy; for two it runs both, gives each its
 * player's controller, draws their pictures into one, adds up their sound, and has them share the GPU's device and the
 * memory their media boards' link goes through (cores/xbased/compat/xbased_link.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#if defined(STATION_XBASED) /* (ChihiroStation's with xbased: no other Station app has the core) */
#include "chihiro_linked.h"

#include <libretro.h>
#include <libretro_vulkan.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>

#define COPY(p)                                                                                                        \
    void p##retro_set_environment(retro_environment_t);                                                                \
    void p##retro_set_video_refresh(retro_video_refresh_t);                                                            \
    void p##retro_set_audio_sample(retro_audio_sample_t);                                                              \
    void p##retro_set_audio_sample_batch(retro_audio_sample_batch_t);                                                  \
    void p##retro_set_input_poll(retro_input_poll_t);                                                                  \
    void p##retro_set_input_state(retro_input_state_t);                                                                \
    void p##retro_init(void);                                                                                          \
    bool p##retro_load_game(const struct retro_game_info *);                                                           \
    void p##retro_unload_game(void);                                                                                   \
    void p##retro_run(void);                                                                                           \
    size_t p##retro_chihiro_link_size(void);                                                                           \
    void p##retro_chihiro_link_make(void *block);                                                                      \
    void p##retro_chihiro_link_join(void *block, int id);                                                              \
    void p##retro_chihiro_vulkan_share(VkDevice device);                                                               \
    void p##retro_chihiro_free_play(bool on);                                                                          \
    void p##retro_chihiro_render_scale(int scale);                                                                     \
    void p##retro_chihiro_button_set(int index, int choice);                                                           \
    void p##retro_chihiro_buttons_reset(void);                                                                         \
    bool p##retro_chihiro_booting(void);                                                                               \
    void p##retro_chihiro_loaded(uint64_t *done, uint64_t *total);
COPY(xbased_)
COPY(xbased2_)
#undef COPY
void xbased_retro_deinit(void);
void xbased_retro_get_system_av_info(struct retro_system_av_info *);
void xbased_retro_set_controller_port_device(unsigned, unsigned);
void xbased_retro_reset(void);
size_t xbased_retro_serialize_size(void);
bool xbased_retro_serialize(void *, size_t);
bool xbased_retro_unserialize(const void *, size_t);
void *xbased_retro_get_memory_data(unsigned);
size_t xbased_retro_get_memory_size(unsigned);
void xbased_retro_cheat_reset(void);
void xbased_retro_cheat_set(unsigned, bool, const char *);

/* the host's */
static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_cb;
static retro_input_state_t input_cb;
static retro_set_rumble_state_t rumble_cb;
static retro_log_printf_t log_cb;

static bool wanted, linked;

typedef struct
{
    struct retro_hw_render_callback hw;
    const struct retro_hw_render_context_negotiation_interface_vulkan *negotiation;
    struct retro_hw_render_interface_vulkan vulkan; /* the host's, with this machine's picture */
    struct retro_vulkan_image image;                /* its last picture; image_view null: none yet */
    unsigned w, h;
    bool fresh;
} Machine;
static Machine machines[2];
static const struct retro_hw_render_interface_vulkan *vk; /* the host's */

static void say(const char *fmt, ...)
{
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (log_cb)
        log_cb(RETRO_LOG_INFO, "linked: %s\n", line);
}

int chihiro_link_players(const char *game_path)
{
    const char *slash = game_path ? strrchr(game_path, '/') : NULL;
    const char *name = slash ? slash + 1 : game_path;
    static const char *const SETS[] = {"wangmid", "outr2", "ollie"}; /* Wangan Midnight Maximum Tune 1 and 2; OutRun 2, Special
                                                                    * Tours; Ollie King */
    for (size_t i = 0; name && i < sizeof(SETS) / sizeof(SETS[0]); ++i)
        if (!strncasecmp(name, SETS[i], strlen(SETS[i])))
            return 2;
    return 0;
}

void chihiro_link_want(bool on)
{
    wanted = on;
}

bool chihiro_linked(void)
{
    return linked;
}

/* ---------------------------------------------------------------- the two pictures in one
 * Side by side, each in its half as large as its shape (4:3) lets it be, by the GPU's own scaling (vkCmdBlitImage: the
 * core's pictures can be copied from), into one of a few images that the host then draws as it would the core's. */

#define PICTURES 4
static struct
{
    VkDevice device;
    PFN_vkQueueSubmit QueueSubmit;
    PFN_vkWaitForFences WaitForFences;
    PFN_vkResetFences ResetFences;
    PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
    PFN_vkCmdClearColorImage CmdClearColorImage;
    PFN_vkCmdBlitImage CmdBlitImage;
    VkCommandPool pool;
    struct
    {
        VkImage image;
        VkDeviceMemory memory;
        VkImageView view;
        VkCommandBuffer cmd;
        VkFence fence;
        bool used;
    } p[PICTURES];
    unsigned w, h, next;
    bool failed;
} split;

static bool split_make(unsigned w, unsigned h)
{
    if (split.failed)
        return false;
    if (split.device)
        return split.w == w && split.h == h;
    split.failed = true; /* until all of it is there */
    const VkDevice d = vk->device;
#define DEVICE(name) PFN_vk##name name = (PFN_vk##name)vk->get_device_proc_addr(d, "vk" #name)
#define KEEP(name) split.name = (PFN_vk##name)vk->get_device_proc_addr(d, "vk" #name)
    DEVICE(CreateCommandPool);
    DEVICE(AllocateCommandBuffers);
    DEVICE(CreateFence);
    DEVICE(CreateImage);
    DEVICE(GetImageMemoryRequirements);
    DEVICE(AllocateMemory);
    DEVICE(BindImageMemory);
    DEVICE(CreateImageView);
    KEEP(QueueSubmit);
    KEEP(WaitForFences);
    KEEP(ResetFences);
    KEEP(BeginCommandBuffer);
    KEEP(EndCommandBuffer);
    KEEP(CmdPipelineBarrier);
    KEEP(CmdClearColorImage);
    KEEP(CmdBlitImage);
#undef DEVICE
#undef KEEP
    PFN_vkGetPhysicalDeviceMemoryProperties memory_properties = (PFN_vkGetPhysicalDeviceMemoryProperties)
        vk->get_instance_proc_addr(vk->instance, "vkGetPhysicalDeviceMemoryProperties");
    VkPhysicalDeviceMemoryProperties types;
    memory_properties(vk->gpu, &types);
    const VkCommandPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                          .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                          .queueFamilyIndex = vk->queue_index};
    if (CreateCommandPool(d, &pool, NULL, &split.pool) != VK_SUCCESS)
        return false;
    for (int i = 0; i < PICTURES; ++i)
    {
        const VkCommandBufferAllocateInfo cmd = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                 .commandPool = split.pool,
                                                 .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                                 .commandBufferCount = 1};
        const VkFenceCreateInfo fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        const VkImageCreateInfo image = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .extent = {w, h, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        };
        if (AllocateCommandBuffers(d, &cmd, &split.p[i].cmd) != VK_SUCCESS ||
            CreateFence(d, &fence, NULL, &split.p[i].fence) != VK_SUCCESS ||
            CreateImage(d, &image, NULL, &split.p[i].image) != VK_SUCCESS)
            return false;
        VkMemoryRequirements need;
        GetImageMemoryRequirements(d, split.p[i].image, &need);
        uint32_t type = 0;
        while (type < types.memoryTypeCount &&
               !(need.memoryTypeBits >> type & 1 &&
                 types.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
            ++type;
        const VkMemoryAllocateInfo memory = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = need.size, .memoryTypeIndex = type};
        if (type == types.memoryTypeCount || AllocateMemory(d, &memory, NULL, &split.p[i].memory) != VK_SUCCESS ||
            BindImageMemory(d, split.p[i].image, split.p[i].memory, 0) != VK_SUCCESS)
            return false;
        const VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                            .image = split.p[i].image,
                                            .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                            .format = VK_FORMAT_R8G8B8A8_UNORM,
                                            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        if (CreateImageView(d, &view, NULL, &split.p[i].view) != VK_SUCCESS)
            return false;
    }
    split.device = d;
    split.w = w;
    split.h = h;
    split.failed = false;
    say("one picture of %ux%u for the two machines", w, h);
    return true;
}

static void barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to)
{
    const VkImageMemoryBarrier b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    split.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0,
                             NULL, 1, &b);
}

static void split_show(void)
{
    if ((!machines[0].fresh && !machines[1].fresh) || !vk)
    {
        video_cb(NULL, 0, 0, 0);
        return;
    }
    /* 16:9, as tall as two 4:3 pictures of the machines' own size side by side need: nothing is lost */
    unsigned tall = 480;
    for (int i = 0; i < 2; ++i)
        if (machines[i].image.image_view && machines[i].h > tall)
            tall = machines[i].h;
    if (!split.device && (!machines[0].image.image_view || !machines[1].image.image_view))
    {
        video_cb(NULL, 0, 0, 0); /* (its size comes with both machines' first pictures) */
        return;
    }
    const unsigned h = split.device ? split.h : tall * 3 / 2, w = split.device ? split.w : h * 16 / 9;
    if (!split_make(w, h))
    {
        static bool said;
        if (!said)
            say("the two pictures can't be drawn in one: machine 1's alone"), said = true;
        vk->set_image(vk->handle, &machines[0].image, 0, NULL, VK_QUEUE_FAMILY_IGNORED);
        video_cb(RETRO_HW_FRAME_BUFFER_VALID, machines[0].w, machines[0].h, 0);
        return;
    }
    const unsigned n = split.next;
    split.next = (n + 1) % PICTURES;
    if (split.p[n].used)
    {
        split.WaitForFences(split.device, 1, &split.p[n].fence, VK_TRUE, 1000000000ull);
        split.ResetFences(split.device, 1, &split.p[n].fence);
    }
    const VkCommandBuffer cmd = split.p[n].cmd;
    const VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    split.BeginCommandBuffer(cmd, &begin);
    barrier(cmd, split.p[n].image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const VkClearColorValue black = {.float32 = {0, 0, 0, 1}};
    const VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    split.CmdClearColorImage(cmd, split.p[n].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
    /* each half's picture: as wide as the half less a thin gap in the middle, 4:3 */
    const int gap = (int)w / 240, pw = (int)w / 2 - gap / 2, ph = pw * 3 / 4, top = ((int)h - ph) / 2;
    for (int i = 0; i < 2; ++i)
    {
        const Machine *m = &machines[i];
        if (!m->image.image_view)
            continue;
        const VkImage from = m->image.create_info.image;
        barrier(cmd, from, m->image.image_layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        const int x = i ? (int)w - pw : 0;
        const VkImageBlit blit = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                  .srcOffsets = {{0, 0, 0}, {(int)m->w, (int)m->h, 1}},
                                  .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                  .dstOffsets = {{x, top, 0}, {x + pw, top + ph, 1}}};
        split.CmdBlitImage(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, split.p[n].image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        barrier(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m->image.image_layout);
    }
    barrier(cmd, split.p[n].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    split.EndCommandBuffer(cmd);
    const VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
    vk->lock_queue(vk->handle);
    split.p[n].used = split.QueueSubmit(vk->queue, 1, &submit, split.p[n].fence) == VK_SUCCESS;
    vk->unlock_queue(vk->handle);
    struct retro_vulkan_image image;
    memset(&image, 0, sizeof(image));
    image.image_view = split.p[n].view;
    image.image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image.create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    image.create_info.image = split.p[n].image;
    image.create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    image.create_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    image.create_info.subresourceRange = all;
    vk->set_image(vk->handle, &image, 0, NULL, VK_QUEUE_FAMILY_IGNORED);
    video_cb(RETRO_HW_FRAME_BUFFER_VALID, w, h, 0);
}

/* ---------------------------------------------------------------- the machines' callbacks */

static void machine_set_image(void *handle, const struct retro_vulkan_image *image, uint32_t n,
                              const VkSemaphore *semaphores, uint32_t family)
{
    (void)n, (void)semaphores, (void)family;
    Machine *m = handle;
    if (image)
        m->image = *image;
}

static void machine_lock(void *handle)
{
    (void)handle;
    vk->lock_queue(vk->handle);
}
static void machine_unlock(void *handle)
{
    (void)handle;
    vk->unlock_queue(vk->handle);
}

static void machine_video(int i, const void *data, unsigned w, unsigned h)
{
    if (!data)
        return;
    machines[i].w = w;
    machines[i].h = h;
    machines[i].fresh = true;
}

/* The sound, added up: each machine gives what it has for the frame, and what one has more waits for the other */
#define SOUND_MAX 4096
static int16_t sound[2][SOUND_MAX * 2];
static size_t sound_has[2];

static size_t machine_sound(int i, const int16_t *data, size_t frames)
{
    const size_t room = SOUND_MAX - sound_has[i], n = frames < room ? frames : room;
    memcpy(sound[i] + sound_has[i] * 2, data, n * 4);
    sound_has[i] += n;
    return frames;
}

static void sound_out(void)
{
    static int16_t out[SOUND_MAX * 2];
    /* together what both have; one short of a frame's worth for long (still booting) doesn't hold the other up */
    size_t n = sound_has[0] < sound_has[1] ? sound_has[0] : sound_has[1];
    const size_t most = sound_has[0] > sound_has[1] ? sound_has[0] : sound_has[1];
    if (most > n + 1600)
        n = most - 1600;
    if (!n)
        return;
    for (size_t k = 0; k < n * 2; ++k)
    {
        const int32_t a = k < sound_has[0] * 2 ? sound[0][k] : 0, b = k < sound_has[1] * 2 ? sound[1][k] : 0;
        const int32_t v = (a + b) * 3 / 4;
        out[k] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    audio_cb(out, n);
    for (int i = 0; i < 2; ++i)
    {
        const size_t gone = sound_has[i] < n ? sound_has[i] : n;
        memmove(sound[i], sound[i] + gone * 2, (sound_has[i] - gone) * 4);
        sound_has[i] -= gone;
    }
}

static bool rumble2(unsigned port, enum retro_rumble_effect effect, uint16_t strength)
{
    return rumble_cb && rumble_cb(port + 1, effect, strength);
}

/* What a machine asks of the host: its own renderer's callbacks and picture; the rest is the host's */
static bool machine_environment(int i, unsigned cmd, void *data)
{
    Machine *m = &machines[i];
    switch (cmd)
    {
    case RETRO_ENVIRONMENT_SET_HW_RENDER:
        m->hw = *(const struct retro_hw_render_callback *)data;
        return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE:
        m->negotiation = data;
        return true;
    case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
        if (!vk)
            return false;
        m->vulkan = *vk;
        m->vulkan.handle = m;
        m->vulkan.set_image = machine_set_image;
        m->vulkan.lock_queue = machine_lock;
        m->vulkan.unlock_queue = machine_unlock;
        *(const struct retro_hw_render_interface **)data = (const struct retro_hw_render_interface *)&m->vulkan;
        return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
        return true; /* (the picture's shape is the split one's) */
    case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
        if (!environ_cb(cmd, data))
            return false;
        if (i)
        {
            rumble_cb = ((struct retro_rumble_interface *)data)->set_rumble_state;
            ((struct retro_rumble_interface *)data)->set_rumble_state = rumble2;
        }
        return true;
    default:
        return environ_cb(cmd, data);
    }
}

#define MACHINE(i)                                                                                                     \
    static bool RETRO_CALLCONV environment##i(unsigned cmd, void *data)                                                \
    {                                                                                                                  \
        return machine_environment(i, cmd, data);                                                                      \
    }                                                                                                                  \
    static void RETRO_CALLCONV video##i(const void *data, unsigned w, unsigned h, size_t pitch)                        \
    {                                                                                                                  \
        (void)pitch;                                                                                                   \
        machine_video(i, data, w, h);                                                                                  \
    }                                                                                                                  \
    static size_t RETRO_CALLCONV sound##i(const int16_t *data, size_t frames)                                          \
    {                                                                                                                  \
        return machine_sound(i, data, frames);                                                                         \
    }                                                                                                                  \
    /* a machine's player is its first controller; it has no second */                                                 \
    static int16_t RETRO_CALLCONV input##i(unsigned port, unsigned device, unsigned index, unsigned id)                \
    {                                                                                                                  \
        return port == 0 ? input_cb(i, device, index, id) : 0;                                                         \
    }
MACHINE(0)
MACHINE(1)
#undef MACHINE
static void RETRO_CALLCONV no_poll(void)
{
}
static void RETRO_CALLCONV no_sample(int16_t left, int16_t right)
{
    (void)left, (void)right;
}

/* ---------------------------------------------------------------- both machines' device */

static bool create_device(struct retro_vulkan_context *context, VkInstance instance, VkPhysicalDevice gpu,
                          VkSurfaceKHR surface, PFN_vkGetInstanceProcAddr gipa, const char **extensions,
                          unsigned extension_count, const char **layers, unsigned layer_count,
                          const VkPhysicalDeviceFeatures *features)
{
    if (!machines[0].negotiation->create_device(context, instance, gpu, surface, gipa, extensions, extension_count,
                                                layers, layer_count, features))
        return false;
    struct retro_vulkan_context second;
    xbased2_retro_chihiro_vulkan_share(context->device);
    if (!machines[1].negotiation->create_device(&second, instance, gpu, surface, gipa, extensions, extension_count,
                                                layers, layer_count, features))
    {
        say("machine 2 can't use machine 1's device");
        return false;
    }
    return true;
}

static const struct retro_hw_render_context_negotiation_interface_vulkan negotiation = {
    RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN,
    RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN_VERSION,
    NULL,
    create_device,
    NULL, /* destroy_device */
    NULL, NULL, /* (version 2's) */
};

static void context_reset(void)
{
    if (!environ_cb(RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE, (void *)&vk) || !vk)
    {
        vk = NULL;
        return;
    }
    for (int i = 0; i < 2; ++i)
        if (machines[i].hw.context_reset)
            machines[i].hw.context_reset();
}

static void context_destroy(void)
{
    /* (the device stays the cores' until the app restarts) */
}

/* ---------------------------------------------------------------- machine 2's shaders */

/* Each machine keeps the shaders and pipelines it has built in a folder of its own, and the first one's has those of
 * every game played alone: machine 2 built them again in the middle of a race (30-40 ms each). So before they start,
 * what machine 2 has less of it gets from machine 1's folder. */
static void seed_shaders(void)
{
    static const char BASE[] = "/data/local/tmp/native";
    static const char *const DIRS[] = {"hle_pipeline_cache", "hle_spirv"};
    char from[700], to[700], part[720];
    snprintf(to, sizeof(to), "%s/hle-link2", BASE);
    mkdir(to, 0755);
    for (int i = 0; i < 2; ++i)
    {
        snprintf(to, sizeof(to), "%s/hle-link2/%s", BASE, DIRS[i]);
        mkdir(to, 0700);
        snprintf(from, sizeof(from), "%s/hle/%s", BASE, DIRS[i]);
        DIR *d = opendir(from);
        for (struct dirent *e; d && (e = readdir(d));)
        {
            struct stat a, b;
            snprintf(from, sizeof(from), "%s/hle/%s/%s", BASE, DIRS[i], e->d_name);
            snprintf(to, sizeof(to), "%s/hle-link2/%s/%s", BASE, DIRS[i], e->d_name);
            if (stat(from, &a) != 0 || !S_ISREG(a.st_mode) || (stat(to, &b) == 0 && b.st_size >= a.st_size))
                continue;
            snprintf(part, sizeof(part), "%s.part", to);
            FILE *in = fopen(from, "rb"), *out = in ? fopen(part, "wb") : NULL;
            void *data = out ? malloc((size_t)a.st_size) : NULL;
            bool ok = data && fread(data, 1, (size_t)a.st_size, in) == (size_t)a.st_size &&
                      fwrite(data, 1, (size_t)a.st_size, out) == (size_t)a.st_size;
            free(data);
            if (in)
                fclose(in);
            if (out)
                ok = fclose(out) == 0 && ok;
            if (ok && rename(part, to) == 0)
                say("machine 2 starts with machine 1's %s/%s (%lld KB)", DIRS[i], e->d_name, (long long)a.st_size / 1024);
            else if (out)
                remove(part);
        }
        if (d)
            closedir(d);
    }
}

/* ---------------------------------------------------------------- the core host.c drives */

void chihiro_retro_set_environment(retro_environment_t cb)
{
    environ_cb = cb;
    struct retro_log_callback logging;
    if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging))
        log_cb = logging.log;
    xbased_retro_set_environment(cb);
}
void chihiro_retro_set_video_refresh(retro_video_refresh_t cb)
{
    video_cb = cb;
    if (!linked)
        xbased_retro_set_video_refresh(cb);
}
void chihiro_retro_set_audio_sample(retro_audio_sample_t cb)
{
    if (!linked)
        xbased_retro_set_audio_sample(cb);
}
void chihiro_retro_set_audio_sample_batch(retro_audio_sample_batch_t cb)
{
    audio_cb = cb;
    if (!linked)
        xbased_retro_set_audio_sample_batch(cb);
}
void chihiro_retro_set_input_poll(retro_input_poll_t cb)
{
    if (!linked)
        xbased_retro_set_input_poll(cb);
}
void chihiro_retro_set_input_state(retro_input_state_t cb)
{
    input_cb = cb;
    if (!linked)
        xbased_retro_set_input_state(cb);
}
void chihiro_retro_init(void)
{
    xbased_retro_init();
}
void chihiro_retro_deinit(void)
{
    xbased_retro_deinit();
}

bool chihiro_retro_load_game(const struct retro_game_info *game)
{
    if (!wanted || !game || chihiro_link_players(game->path) < 2)
        return xbased_retro_load_game(game);
    /* (kept for the app's life, as the machines are: a game's end starts the app again) */
    void *block = calloc(1, xbased_retro_chihiro_link_size());
    if (!block)
        return false;
    linked = true;
    say("two machines of %s", game->path);
    seed_shaders();
    xbased_retro_chihiro_link_make(block);
    xbased_retro_chihiro_link_join(block, 1);
    xbased2_retro_chihiro_link_join(block, 2);
    xbased_retro_set_environment(environment0);
    xbased2_retro_set_environment(environment1);
    xbased_retro_set_video_refresh(video0);
    xbased2_retro_set_video_refresh(video1);
    xbased_retro_set_audio_sample(no_sample);
    xbased2_retro_set_audio_sample(no_sample);
    xbased_retro_set_audio_sample_batch(sound0);
    xbased2_retro_set_audio_sample_batch(sound1);
    xbased_retro_set_input_poll(no_poll);
    xbased2_retro_set_input_poll(no_poll);
    xbased_retro_set_input_state(input0);
    xbased2_retro_set_input_state(input1);
    xbased2_retro_init();
    /* both loaded before either boots (context_reset): what each copy tries out with fault handlers of its own as it
     * loads must not meet the other's faults */
    if (!xbased_retro_load_game(game) || !xbased2_retro_load_game(game))
        return false;
    struct retro_hw_render_callback hw = machines[0].hw;
    hw.context_reset = context_reset;
    hw.context_destroy = context_destroy;
    if (!environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER, &hw))
        return false;
    environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE, (void *)&negotiation);
    return true;
}

void chihiro_retro_unload_game(void)
{
    xbased_retro_unload_game();
    if (linked)
        xbased2_retro_unload_game();
}

void chihiro_retro_get_system_av_info(struct retro_system_av_info *info)
{
    xbased_retro_get_system_av_info(info);
    if (linked)
    {
        info->geometry.base_width = 1280;
        info->geometry.base_height = 720;
        info->geometry.aspect_ratio = 16.0f / 9.0f;
    }
}

void chihiro_retro_set_controller_port_device(unsigned port, unsigned device)
{
    xbased_retro_set_controller_port_device(port, device);
}

/* A machine that didn't boot (it neither boots nor ever had a picture): the other would wait for it with the screen black.
 * The app goes back to the shelf and says the game stopped (host.c, SET_MESSAGE). */
static void check_started(void)
{
    static unsigned frames;
    static bool said;
    if (said || !vk || ++frames < 900)
        return;
    const bool booting[2] = {xbased_retro_chihiro_booting(), xbased2_retro_chihiro_booting()};
    for (int i = 0; i < 2 && !said; ++i)
        if (!booting[i] && !machines[i].image.image_view)
        {
            said = true;
            say("machine %d didn't start: its log says why", i + 1);
            struct retro_message message = {"ERROR: The game stopped: a linked machine didn't start", 300};
            environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
        }
}

void chihiro_retro_run(void)
{
    xbased_retro_run();
    if (!linked)
        return;
    xbased2_retro_run();
    check_started();
    split_show();
    machines[0].fresh = machines[1].fresh = false;
    sound_out();
}

void chihiro_retro_reset(void)
{
    xbased_retro_reset();
}
size_t chihiro_retro_serialize_size(void)
{
    return xbased_retro_serialize_size();
}
bool chihiro_retro_serialize(void *data, size_t size)
{
    return xbased_retro_serialize(data, size);
}
bool chihiro_retro_unserialize(const void *data, size_t size)
{
    return xbased_retro_unserialize(data, size);
}
void *chihiro_retro_get_memory_data(unsigned id)
{
    return xbased_retro_get_memory_data(id);
}
size_t chihiro_retro_get_memory_size(unsigned id)
{
    return xbased_retro_get_memory_size(id);
}
void chihiro_retro_cheat_reset(void)
{
    xbased_retro_cheat_reset();
}
void chihiro_retro_cheat_set(unsigned index, bool enabled, const char *code)
{
    xbased_retro_cheat_set(index, enabled, code);
}

/* Both machines' settings (host.c, the game menu), before the game loads or, the buttons, as it runs */
void chihiro_retro_free_play(bool on)
{
    xbased_retro_chihiro_free_play(on);
    xbased2_retro_chihiro_free_play(on);
}
void chihiro_retro_render_scale(int scale)
{
    xbased_retro_chihiro_render_scale(scale);
    xbased2_retro_chihiro_render_scale(scale);
}
void chihiro_retro_button_set(int index, int choice)
{
    xbased_retro_chihiro_button_set(index, choice);
    if (linked)
        xbased2_retro_chihiro_button_set(index, choice);
}
void chihiro_retro_buttons_reset(void)
{
    xbased_retro_chihiro_buttons_reset();
    if (linked)
        xbased2_retro_chihiro_buttons_reset();
}
/* from the boot until both games have a picture */
bool chihiro_retro_booting(void)
{
    return xbased_retro_chihiro_booting() || (linked && xbased2_retro_chihiro_booting());
}
/* what has been read from the disc for it, and what the last start read (0: not known), both machines' together */
void chihiro_retro_loaded(uint64_t *done, uint64_t *total)
{
    xbased_retro_chihiro_loaded(done, total);
    if (!linked)
        return;
    uint64_t done2, total2;
    xbased2_retro_chihiro_loaded(&done2, &total2);
    *done += done2;
    *total = *total && total2 ? *total + total2 : 0;
}
#endif /* STATION_XBASED */
