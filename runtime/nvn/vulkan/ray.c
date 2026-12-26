// Optional hardware ray query smoke test. Run once before the game starts.
// Use the actual game's device, queue and shader compiler. No guest data.
#include "vk.h"
#include "ray_scene.h"
#include "ray_view.h"
#include <stdatomic.h>
#include <stdio.h>
#include "record.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    VkBuffer buffer;
    VmaAllocation allocation;
    VkDeviceAddress addr;
    void *mapped;
} RayBuffer;

typedef struct {
    RayBuffer storage, scratch;
    VkAccelerationStructureKHR handle;
} RayAccel;

#define RAY_COMMANDS(X) X(vkGetBufferDeviceAddress) X(vkCreateAccelerationStructureKHR) \
    X(vkDestroyAccelerationStructureKHR) X(vkGetAccelerationStructureDeviceAddressKHR) \
    X(vkGetAccelerationStructureBuildSizesKHR) X(vkCmdBuildAccelerationStructuresKHR)
#define DECLARE(fn) static PFN_##fn ray_##fn;
RAY_COMMANDS(DECLARE)
#undef DECLARE

static bool ray_buffer(RayBuffer *buf, VkDeviceSize size, VkBufferUsageFlags usage, bool host) {
    VkBufferCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
        .usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT};
    VmaAllocationCreateInfo ai = {.usage = host ? VMA_MEMORY_USAGE_CPU_TO_GPU : VMA_MEMORY_USAGE_GPU_ONLY,
        .flags = host ? VMA_ALLOCATION_CREATE_MAPPED_BIT : 0};
    VmaAllocationInfo info;
    if (vmaCreateBuffer(g_vk.vma, &ci, &ai, &buf->buffer, &buf->allocation, &info) != VK_SUCCESS) return false;
    buf->mapped = info.pMappedData;
    VkBufferDeviceAddressInfo addr = {.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buf->buffer};
    buf->addr = ray_vkGetBufferDeviceAddress(g_vk.dev, &addr);
    return buf->addr && (!host || buf->mapped);
}

static void ray_free(RayBuffer *b) {
    if (b->buffer) vmaDestroyBuffer(g_vk.vma, b->buffer, b->allocation);
}

static void ray_drop(RayAccel *a) {
    if (a->handle) ray_vkDestroyAccelerationStructureKHR(g_vk.dev, a->handle, NULL);
    ray_free(&a->storage);
    ray_free(&a->scratch);
}

static bool ray_build(VkCommandBuffer cmd, RayAccel *out, const VkAccelerationStructureGeometryKHR *geometry,
                      uint32_t count, VkDeviceSize alignment) {
    VkAccelerationStructureBuildGeometryInfoKHR build = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
        .type = geometry->geometryType == VK_GEOMETRY_TYPE_INSTANCES_KHR ?
                VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
        .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, .geometryCount = 1, .pGeometries = geometry};
    VkAccelerationStructureBuildSizesInfoKHR size = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    ray_vkGetAccelerationStructureBuildSizesKHR(g_vk.dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                                &build, &count, &size);
    if (!ray_buffer(&out->storage, size.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false) ||
        !ray_buffer(&out->scratch, size.buildScratchSize + alignment, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false)) return false;
    VkAccelerationStructureCreateInfoKHR ci = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR,
        .buffer = out->storage.buffer, .size = size.accelerationStructureSize, .type = build.type};
    if (ray_vkCreateAccelerationStructureKHR(g_vk.dev, &ci, NULL, &out->handle) != VK_SUCCESS) return false;
    build.dstAccelerationStructure = out->handle;
    build.scratchData.deviceAddress = (out->scratch.addr + alignment - 1) & ~(alignment - 1);
    VkAccelerationStructureBuildRangeInfoKHR range = {.primitiveCount = count};
    const VkAccelerationStructureBuildRangeInfoKHR *ranges[] = {&range};
    ray_vkCmdBuildAccelerationStructuresKHR(cmd, 1, &build, ranges);
    VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
        .dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                         VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 1, &barrier, 0, NULL, 0, NULL);
    return true;
}

static bool ray_scene_build(VkCommandBuffer cmd, RayAccel *blas, RayAccel *tlas, RayBuffer *instances,
                            VkDeviceAddress vertices, uint32_t stride, uint32_t count, float offset) {
    VkPhysicalDeviceAccelerationStructurePropertiesKHR prop = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 props = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &prop};
    vkGetPhysicalDeviceProperties2(g_vk.phys, &props);
    VkDeviceSize alignment = prop.minAccelerationStructureScratchOffsetAlignment;
    VkAccelerationStructureGeometryKHR triangles = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
        .geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR, .flags = VK_GEOMETRY_OPAQUE_BIT_KHR,
        .geometry.triangles = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR,
            .vertexFormat = VK_FORMAT_R32G32B32_SFLOAT, .vertexData.deviceAddress = vertices,
            .vertexStride = stride, .maxVertex = count * 3 - 1, .indexType = VK_INDEX_TYPE_NONE_KHR}};
    if (!ray_build(cmd, blas, &triangles, count, alignment)) return false;
    VkAccelerationStructureDeviceAddressInfoKHR address = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, .accelerationStructure = blas->handle};
    VkAccelerationStructureInstanceKHR instance = {
        .transform.matrix = {{1,0,0,0},{0,1,0,0},{0,0,1,offset}}, .mask = 255,
        .accelerationStructureReference = ray_vkGetAccelerationStructureDeviceAddressKHR(g_vk.dev, &address)};
    if (!instance.accelerationStructureReference) return false;
    memcpy(instances->mapped, &instance, sizeof instance);
    if (vmaFlushAllocation(g_vk.vma, instances->allocation, 0, VK_WHOLE_SIZE) != VK_SUCCESS) return false;
    VkAccelerationStructureGeometryKHR scene = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
        .geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR,
        .geometry.instances = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,
            .data.deviceAddress = instances->addr}};
    return ray_build(cmd, tlas, &scene, 1, alignment);
}

static const char probe_shader[] =
    "#version 460\n"
    "#extension GL_EXT_ray_query : require\n"
    "layout(local_size_x=2) in;\n"
    "layout(set=0,binding=0) uniform accelerationStructureEXT scene;\n"
    "layout(set=0,binding=1,std430) buffer Results { float distanceT[2]; };\n"
    "void main(){\n"
    "  uint i=gl_LocalInvocationID.x;\n"
    "  rayQueryEXT q;\n"
    "  rayQueryInitializeEXT(q,scene,gl_RayFlagsOpaqueEXT,255,vec3(float(i)*2.0,0,0),.001,vec3(0,0,1),10.0);\n"
    "  while(rayQueryProceedEXT(q)){}\n"
    "  distanceT[i]=rayQueryGetIntersectionTypeEXT(q,true)==gl_RayQueryCommittedIntersectionTriangleEXT\n"
    "    ? rayQueryGetIntersectionTEXT(q,true) : -1.0;\n"
    "}\n";

bool vk_ray_probe(void) {
    VkDevice dev = g_vk.dev;
    bool ok = false;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    RayBuffer vertices = {0}, instances = {0}, result = {0};
    RayAccel blas = {0}, tlas = {0};
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VkPipelineLayout pl = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkShaderModule shader = VK_NULL_HANDLE;
#define LOAD(fn) ray_##fn = (PFN_##fn)vkGetDeviceProcAddr(dev, #fn); if (!ray_##fn) goto done;
    RAY_COMMANDS(LOAD)
#undef LOAD
#define TRY(call) do { VkResult r = (call); if (r != VK_SUCCESS) { LOG("[ray] %s failed (%d)\n", #call, r); goto done; } } while (0)
    VkCommandBufferAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = g_vk.pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    TRY(vkAllocateCommandBuffers(dev, &alloc, &cmd));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    TRY(vkBeginCommandBuffer(cmd, &begin));
    const float tri[] = {-1,-1,0, 1,-1,0, 0,1,0};
    VkBufferUsageFlags input = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    if (!ray_buffer(&vertices, sizeof tri, input, true) ||
        !ray_buffer(&instances, sizeof(VkAccelerationStructureInstanceKHR), input, true) ||
        !ray_buffer(&result, 2 * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true)) goto done;
    // Reject stale readback memory if no invocation wrote the expected pair.
    memset(result.mapped, 0, 2 * sizeof(float));
    TRY(vmaFlushAllocation(g_vk.vma, result.allocation, 0, VK_WHOLE_SIZE));
    memcpy(vertices.mapped, tri, sizeof tri);
    TRY(vmaFlushAllocation(g_vk.vma, vertices.allocation, 0, VK_WHOLE_SIZE));
    if (!ray_scene_build(cmd, &blas, &tlas, &instances, vertices.addr, 12, 1, 2.0f)) goto done;
    VkDescriptorType as = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, ssbo = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    VkDescriptorSetLayoutBinding bindings[] = {{0, as, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL},
                                                {1, ssbo, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL}};
    VkDescriptorSetLayoutCreateInfo li = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2, .pBindings = bindings};
    TRY(vkCreateDescriptorSetLayout(dev, &li, NULL, &layout));
    VkPipelineLayoutCreateInfo pi = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &layout};
    TRY(vkCreatePipelineLayout(dev, &pi, NULL, &pl));
    shader = vk_compile_glsl(probe_shader, STAGE_COMPUTE, "ray probe");
    if (!shader) goto done;
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = pl,
        .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                  .module = shader, .pName = "main"}};
    TRY(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &pipeline));
    VkDescriptorPoolSize sizes[] = {{as, 1}, {ssbo, 1}};
    VkDescriptorPoolCreateInfo poolinfo = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1, .poolSizeCount = 2, .pPoolSizes = sizes};
    TRY(vkCreateDescriptorPool(dev, &poolinfo, NULL, &pool));
    VkDescriptorSet ds;
    VkDescriptorSetAllocateInfo di = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &layout};
    TRY(vkAllocateDescriptorSets(dev, &di, &ds));
    VkWriteDescriptorSetAccelerationStructureKHR acc = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,
        .accelerationStructureCount = 1, .pAccelerationStructures = &tlas.handle};
    VkDescriptorBufferInfo bi = {result.buffer, 0, 2 * sizeof(float)};
    VkWriteDescriptorSet writes[] = {
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .pNext = &acc, .descriptorType = as, .descriptorCount = 1},
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 1, .descriptorType = ssbo,
         .descriptorCount = 1, .pBufferInfo = &bi}};
    vkUpdateDescriptorSets(dev, 2, writes, 0, NULL);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
    vkCmdDispatch(cmd, 1, 1, 1);
    VkMemoryBarrier read = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                            .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &read, 0, NULL, 0, NULL);
    TRY(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
    TRY(vkQueueSubmit(g_vk.queue, 1, &submit, VK_NULL_HANDLE));
    TRY(vkQueueWaitIdle(g_vk.queue));
    TRY(vmaInvalidateAllocation(g_vk.vma, result.allocation, 0, VK_WHOLE_SIZE));
    float *out = result.mapped;
    ok = out[0] > 1.999f && out[0] < 2.001f && out[1] == -1;
    LOG("[ray] probe hit=%.4f miss=%.4f %s\n", out[0], out[1], ok ? "PASS" : "FAIL");
done:
    if (cmd) vkFreeCommandBuffers(dev, g_vk.pool, 1, &cmd);
    if (pool) vkDestroyDescriptorPool(dev, pool, NULL);
    if (pipeline) vkDestroyPipeline(dev, pipeline, NULL);
    if (shader) vkDestroyShaderModule(dev, shader, NULL);
    if (pl) vkDestroyPipelineLayout(dev, pl, NULL);
    if (layout) vkDestroyDescriptorSetLayout(dev, layout, NULL);
    ray_drop(&tlas);
    ray_drop(&blas);
    ray_free(&result);
    ray_free(&instances);
    ray_free(&vertices);
    if (!ok) LOG("[ray] probe failed, keeping raster lighting\n");
    return ok;
#undef TRY
}

// Single diagnostic frame. Keep the descriptor valid for the lifetime of the
// renderer, including when a previously seen program is replayed.
uint64_t vk_ray_capture_frame;
static RayBuffer capture;
static uint64_t captured_seq;
static bool refresh;
bool vk_ray_sun, vk_ray_ao, vk_ray_world;
uint64_t vk_world_from, vk_world_pair = UINT64_MAX;
static bool initialized;
static bool world_init(void);
static uint64_t world_build(const float *camera,VkImageView depth);
static void world_present(uint64_t frame);
static void world_reset(void);
static _Atomic uint64_t target;
static RayView current, last_attempt;
static uint64_t retry_after;

bool vk_ray_capture_due(uint64_t frame) {
    if (vk_ray_world) return initialized;
    return frame && frame == atomic_load_explicit(&target, memory_order_relaxed);
}
enum { WORLD_MAX = 2500000, WATER_MAX = 65536, WORLD_HEADER = 64, CAPACITY = 524288, HEADER_BYTES = 16, TRI_BYTES = 48 };

void vk_ray_capture_init(void) {
    const char *opt = ENV("LARECOMP_RAY_CAPTURE_FRAME");
    const char *ao = ENV("LARECOMP_RAY_AO"), *follow = ENV("LARECOMP_RAY_REFRESH");
    vk_ray_ao = ao && atoi(ao);
    vk_ray_sun = ENV("LARECOMP_RAY_SUN") && atoi(ENV("LARECOMP_RAY_SUN"));
    if (ENV("LARECOMP_RAY_WORLD") && atoi(ENV("LARECOMP_RAY_WORLD")) && g_vk.gs) {
        if (world_init()) {
            if (ENV("LARECOMP_WORLD_PAIR")) vk_world_pair = strtoull(ENV("LARECOMP_WORLD_PAIR"),NULL,10);
            vk_world_from = ENV("LARECOMP_SUN_FROM") ? strtoull(ENV("LARECOMP_SUN_FROM"), NULL, 10) : 0;
            vk_ray_world = vk_ray_sun = true;
            vk_ray_ao = false;
            vk_ray_capture_frame = 1;
            return;
        }
        LOG("[world] initialization failed, using regular renderer\n");
    }
    refresh = vk_ray_sun || (vk_ray_ao && follow && atoi(follow));
    long long frame = opt && *opt ? strtoll(opt, NULL, 10) : 0;
    if (frame <= 0 && !refresh) return;
    if (frame <= 0) frame = 1;
    VkPhysicalDeviceFeatures f;
    vkGetPhysicalDeviceFeatures(g_vk.phys, &f);
    if (!f.vertexPipelineStoresAndAtomics) return;
    VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                               VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    if (!ray_buffer(&capture, HEADER_BYTES + CAPACITY * TRI_BYTES, usage, true)) goto fail;
    uint32_t header[4] = {0, CAPACITY, 0, 0};
    memcpy(capture.mapped, header, sizeof header);
    if (vmaFlushAllocation(g_vk.vma, capture.allocation, 0, HEADER_BYTES) != VK_SUCCESS) goto fail;
    vk_ray_capture_frame = (uint64_t)frame;
    target = vk_ray_capture_frame;
    LOG("[ray] geometry capture scheduled at frame %lld\n", frame);
    return;
fail:
    ray_free(&capture);
    capture = (RayBuffer){0};
    LOG("[ray] could not allocate triangle capture\n");
}

VkDescriptorBufferInfo vk_ray_capture_info(void) {
    return (VkDescriptorBufferInfo){capture.buffer, 0, vk_ray_world ? WORLD_HEADER + (WORLD_MAX + WATER_MAX) * TRI_BYTES : HEADER_BYTES + CAPACITY * TRI_BYTES};
}

typedef struct {
    RayAccel blas, tlas;
    VkDeviceAddress address;
    RayView view;
} World;

typedef struct {
    World world;
    RayBuffer instance;
    VkCommandPool pool;
    uint64_t seq;
} WorldBuild;

static World active, retiring;
static WorldBuild building;
static uint64_t retire_seq;

uint64_t vk_ray_scene_address(const float *camera,VkImageView depth) {
    if (!vk_ray_capture_frame || !(vk_ray_ao || vk_ray_sun)) return 0;
    if (vk_ray_world) return world_build(camera,depth);
    if (!ray_view_update(&current, vk_frame_counter() + 1, camera)) return 0;
    if (active.view.frame && ray_distance2(&active.view, &current) > 24 * 24) return 0;
    return active.address;
}

static void drop_world(World *w) {
    ray_drop(&w->tlas);
    ray_drop(&w->blas);
    *w = (World){0};
}

static void release_build(void) {
    if (building.pool) vkDestroyCommandPool(g_vk.dev, building.pool, NULL);
    ray_free(&building.instance);
    drop_world(&building.world);
    building = (WorldBuild){0};
}

static bool clear_count(void) {
    memset(capture.mapped, 0, sizeof(uint32_t));
    return vmaFlushAllocation(g_vk.vma, capture.allocation, 0, HEADER_BYTES) == VK_SUCCESS;
}

// backend_reset already drained both the recorder and the GPU.
void vk_ray_scene_reset(void) {
    if (vk_ray_world) { world_reset(); return; }
    drop_world(&active);
    drop_world(&retiring);
    release_build();
    retire_seq = captured_seq = retry_after = 0;
    current = last_attempt = (RayView){0};
    target = capture.mapped && clear_count() ? vk_ray_capture_frame : 0;
}

// Record into a private secondary and hand it to the normal submit path.
// The recorder copies the command buffer handle. Keep the pool, instance
// and scratch buffers alive until this submission's timeline value passes.
static bool ray_build_world(uint32_t count) {
    VkDevice dev = g_vk.dev;
    World *w = &building.world;
    w->view = last_attempt;
    VkCommandPoolCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = g_vk.qfam, .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT};
    if (vkCreateCommandPool(dev, &ci, NULL, &building.pool) != VK_SUCCESS) return false;
    VkCommandBufferAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = building.pool, .level = VK_COMMAND_BUFFER_LEVEL_SECONDARY, .commandBufferCount = 1};
    VkCommandBuffer cmd;
    if (vkAllocateCommandBuffers(dev, &ai, &cmd) != VK_SUCCESS) goto fail;
    VkCommandBufferInheritanceInfo inherit = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, .pInheritanceInfo = &inherit};
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) goto fail;
    VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_GEOMETRY_SHADER_BIT,
                         VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, 0, 1, &barrier, 0, NULL, 0, NULL);
    if (!ray_buffer(&building.instance, sizeof(VkAccelerationStructureInstanceKHR),
                    VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true)) goto fail;
    if (!ray_scene_build(cmd, &w->blas, &w->tlas, &building.instance, capture.addr + HEADER_BYTES,
                         16, count, 0.0f)) goto fail;
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) goto fail;
    VkAccelerationStructureDeviceAddressInfoKHR address = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, .accelerationStructure = w->tlas.handle};
    w->address = ray_vkGetAccelerationStructureDeviceAddressKHR(dev, &address);
    if (!w->address) goto fail;
    rec_CmdExecuteCommands(vk_cmd(), 1, &cmd);
    building.seq = vk_pending_seq();
    return true;
fail:
    release_build();
    return false;
}

static void publish_world(void) {
    retiring = active;
    // The old structure may still be read by lighting earlier in this frame.
    if (retiring.address) retire_seq = vk_pending_seq();
    active = building.world;
    building.world = (World){0};
    release_build();
    ray_free(&active.blas.scratch);
    ray_free(&active.tlas.scratch);
    active.blas.scratch = active.tlas.scratch = (RayBuffer){0};
    LOG("[ray] scene ready from frame %llu\n", (unsigned long long)active.view.frame);
}

void vk_ray_capture_present(uint64_t frame) {
    if (vk_ray_world) { world_present(frame); return; }
    uint64_t done = (retire_seq || building.seq || captured_seq) ? vk_completed_seq() : 0;
    if (retire_seq) {
        if (done < retire_seq) return;
        drop_world(&retiring);
        retire_seq = 0;
    }
    if (building.seq) {
        if (done >= building.seq) publish_world();
        return;
    }
    if (!captured_seq) {
        uint64_t due = target;
        if (!due) {
            if (refresh && frame >= retry_after && current.frame == frame + 1 &&
                ray_needs_refresh(&last_attempt, &current) && clear_count()) {
                target = frame + 2;
            }
            return;
        }
        if (frame + 1 < due) return;
        target = 0;
        last_attempt = current;
        retry_after = frame + 24;
        VkMemoryBarrier2 b = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_GEOMETRY_SHADER_BIT, .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT};
        VkDependencyInfo di = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &b};
        rec_CmdPipelineBarrier2(vk_cmd(), &di);
        captured_seq = vk_pending_seq();
        return;
    }
    if (done < captured_seq) return;
    captured_seq = 0;
    // Automatic refresh only needs the counter. Reading megabytes of
    // write-combined vertex memory back on every turn can block the CPU.
    VkDeviceSize read_size = refresh ? HEADER_BYTES : VK_WHOLE_SIZE;
    if (vmaInvalidateAllocation(g_vk.vma, capture.allocation, 0, read_size) != VK_SUCCESS) return;
    uint32_t count = *(uint32_t *)capture.mapped;
    uint32_t kept = count < CAPACITY ? count : CAPACITY;
    if (!kept) {
        last_attempt = (RayView){0};
        LOG("[ray] no captured triangles\n");
        return;
    }
    if (refresh) {
        LOG("[ray] captured %u/%u triangles\n", kept, count);
    } else {
        float *pos = (float *)capture.mapped + 4;
        float low[3] = {1e5f,1e5f,1e5f}, high[3] = {-1e5f,-1e5f,-1e5f};
        for (uint32_t i = 0; i < kept * 3; i++)
            for (int j = 0; j < 3; j++) {
                float x = pos[i * 4 + j];
                if (x < low[j]) low[j] = x;
                if (x > high[j]) high[j] = x;
            }
        LOG("[ray] captured %u/%u triangles bounds (%.3f %.3f %.3f) to (%.3f %.3f %.3f)\n",
            kept, count, low[0], low[1], low[2], high[0], high[1], high[2]);
    }
    if ((vk_ray_ao || vk_ray_sun) && !ray_build_world(kept)) LOG("[ray] scene build failed\n");
}

// World mode uses a single ordered GPU queue. A reset fills unused entries
// with NaN (inactive primitives per Vulkan). No CPU readback on the build
// path and no additional frame of latency for animated vertices.
static struct {
    VkCommandPool pool;
    VkCommandBuffer clear, build, initialize;
    World scene;
    RayBuffer instance, stats, index, history;
    VkPipelineLayout layout;
    VkPipeline resolve,hidden,color,distribution;
    bool unique, light_grid;
    VkPipelineLayout color_layout;
    VkDescriptorSetLayout colors;
    bool retain, audit, patches, patch_history;
    float eye[4],inverse[16];
    uint64_t seq, sampled;
    bool built;
} live;

static void world_reset(void) {
    initialized = live.built = false;
    live.seq = 0;
    memset(live.eye,0,sizeof live.eye);
}

static void world_sync(VkCommandBuffer cmd) {
    VkMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 1, &b, 0, NULL, 0, NULL);
}

// Mesh light table offsets in uvec4 units. Two header rows, 7168
// proposals, two audit and two fine-mask rows per proposal, then
// 65536 three-row history buckets. The spatial grid follows at 232450.
// 13-bit IDs 7169..7232 encode overflow mask owners, never proposals.
enum { AUDIT_BYTES = 7168*32 };
enum { HISTORY_SLOTS = 1u<<22, HISTORY_MAX = 3000000 };
static const char history_source[] =
    "#version 460\n"
    "#extension GL_EXT_buffer_reference2 : require\n"
    "#extension GL_EXT_buffer_reference_uvec2 : require\n"
    "layout(local_size_x=128) in;\n"
    "layout(buffer_reference,std430,buffer_reference_align=16) buffer Data {uvec4 v[];};\n"
    "layout(buffer_reference,std430,buffer_reference_align=16) buffer Mesh {\n"
    "    uint count,cap,stats[14];uvec4 v[];\n"
    "};\n"
    "layout(push_constant) uniform Params {\n"
    "    uvec2 mesh,indexTable,history;\n"
    "    uint first,capacity;\n"
    "    vec4 eye;mat4 relativeVP;float radius;\n"
    "} pc;\n"
    "#ifdef WORLD_OCCLUDED\n"
    "layout(binding=0) uniform sampler2D cameraDepth;\n"
    "int depthCoverage(vec4 h){\n"
    "    vec2 uv=h.xy/h.w*vec2(.5,-.5)+.5;\n"
    "    vec4 depth=textureGather(cameraDepth,uv);\n"
    "    // Reverse Z. Reject sky and nearly coincident LODs.\n"
    "    bvec4 blocked=greaterThan(depth*(h.w-.08),vec4(h.z*1.004));\n"
    "    return int(dot(vec4(blocked),vec4(1.)));\n"
    "}\n"
    "bool hiddenTip(vec4 tip,vec4 center){\n"
    "    // A gather right on a silhouette may straddle a single sky texel.\n"
    "    // Retry just inside this triangle, at most 1.5 pixels along its median.\n"
    "    vec2 span=(center.xy/center.w-tip.xy/tip.w)*.5*vec2(textureSize(cameraDepth,0));\n"
    "    float t=min(.125,1.5/max(1e-6,length(span)));\n"
    "    // Convert screen interpolation to homogeneous interpolation for depth.\n"
    "    float u=t*tip.w/mix(center.w,tip.w,t);\n"
    "    return depthCoverage(mix(tip,center,u))==4;\n"
    "}\n"
    "#endif\n"
    "void main(){\n"
    "    uint slot=gl_GlobalInvocationID.x;\n"
    "    Data table=Data(pc.indexTable);\n"
    "    uvec4 entry=table.v[slot];\n"
    "    if(entry.x==0u||entry.x==0xffffffffu)return;\n"
    "    Mesh mesh=Mesh(pc.mesh);\n"
    "    Data cache=Data(pc.history);\n"
    "    bool fresh=entry.y!=0u;\n"
    "    uint from=fresh?3u*(entry.y-1u):3u*slot;\n"
    "    vec3 anchor=uintBitsToFloat(fresh?mesh.v[from].xyz:cache.v[from].xyz);\n"
    "    // Retain offscreen scenery while the camera remains in the neighborhood.\n"
    "    // Each sparse slot stores its owner and two 128-bit masks.\n"
    "    uint bucket=gl_NumWorkGroups.x*128u+35842u+3u*(slot&65535u);\n"
    "    vec3 delta=anchor-pc.eye.xyz;\n"
    "    float radius2=pc.radius*pc.radius;\n"
    "    if(dot(delta,delta)>radius2){\n"
    "        // A wall or hillside may still reach the camera neighborhood\n"
    "        // even if its first vertex has moved outside it. Reject only\n"
    "        // when the entire bounding box lies beyond the radius.\n"
    "        vec3 b=uintBitsToFloat(fresh?mesh.v[from+1].xyz:cache.v[from+1].xyz);\n"
    "        vec3 c=uintBitsToFloat(fresh?mesh.v[from+2].xyz:cache.v[from+2].xyz);\n"
    "        delta=clamp(pc.eye.xyz,min(anchor,min(b,c)),max(anchor,max(b,c)))-pc.eye.xyz;\n"
    "    }\n"
    "    if(dot(delta,delta)>radius2){\n"
    "        if(pc.eye.w>=8.)atomicCompSwap(table.v[bucket].x,slot+1u,0u);\n"
    "        table.v[slot]=uvec4(0xffffffffu,0,0,0);\n"
    "        return;\n"
    "    }\n"
    "    // Low byte: 0 fresh, 255 retained, otherwise consecutive visible misses.\n"
    "    uint age=entry.z&255u, glow=entry.z&0xffffff00u;\n"
    "    uint target=from;\n"
    "    if(fresh){\n"
    "        for(uint i=0;i<3;i++)cache.v[3u*slot+i]=mesh.v[from+i];\n"
    "        table.v[slot]=uvec4(entry.x,0,glow,entry.w);\n"
    "    }else{\n"
    "        mat4 vp=pc.relativeVP;\n"
    "        bool inside=true;\n"
    "        for(uint i=0;i<3;i++){\n"
    "            vec4 h=vp*vec4(uintBitsToFloat(cache.v[from+i].xyz)-pc.eye.xyz,1.);\n"
    "            inside=inside&&h.z>=0.&&h.z<=h.w&&all(lessThan(abs(h.xy),vec2(.995*h.w)));\n"
    "        }\n"
    "#ifdef WORLD_OCCLUDED\n"
    "        if(inside){\n"
    "            vec4 center=vec4(0);\n"
    "            vec4 tip=vec4(0);\n"
    "            int missing=0;\n"
    "            for(uint i=0;i<3;i++){\n"
    "                vec4 h=vp*vec4(uintBitsToFloat(cache.v[from+i].xyz)-pc.eye.xyz,1.);\n"
    "                center+=h;\n"
    "                int coverage=depthCoverage(h);\n"
    "                missing+=4-coverage;\n"
    "                if(coverage==3)tip=h;\n"
    "                if(missing>1)break;\n"
    "            }\n"
    "            center/=3.;\n"
    "            if(missing<=1&&depthCoverage(center)==4&&(missing==0||hiddenTip(tip,center))){\n"
    "                inside=false;\n"
    "                atomicAdd(table.v[gl_NumWorkGroups.x*128u+1u].x,1u);\n"
    "            }\n"
    "        }\n"
    "#endif\n"
    "        if(inside){\n"
    "            // Offscreen time is not evidence that a surface disappeared.\n"
    "            uint misses=age==255u?1u:age+1u;\n"
    "            if(misses>=16u){\n"
    "                if(pc.eye.w>=8.)atomicCompSwap(table.v[bucket].x,slot+1u,0u);\n"
    "                table.v[slot]=uvec4(0xffffffffu,0,0,0);\n"
    "            }else table.v[slot].z=glow|misses;\n"
    "            return;\n"
    "        }\n"
    "        table.v[slot].z=glow|255u;\n"
    "        uint dst=atomicAdd(mesh.stats[11],1u);\n"
    "        if(dst>=pc.capacity)return;\n"
    "        if(entry.w!=0u){\n"
    "            cache.v[from].w=(cache.v[from].w&0xff000000u)|(entry.w&0xffffffu);\n"
    "            atomicAdd(table.v[gl_NumWorkGroups.x*128u].y,1u);\n"
    "        }\n"
    "        target=3u*(pc.first+dst);\n"
    "        for(uint i=0;i<3;i++)mesh.v[target+i]=cache.v[from+i];\n"
    "    }\n"
    "    // Only opaque triangles have a spare mask. The cache always keeps\n"
    "    // the original so emission can disappear when a lamp switches off.\n"
    "    uint finish=entry.w>>24;\n"
    "    if((glow!=0u || finish>1u) && (mesh.v[target].w>>24)==255u &&\n"
    "       mesh.v[target+1].w==~0u && mesh.v[target+2].w==~0u){\n"
    "        mesh.v[target].w=(mesh.v[target].w&0xffffffu)|0xfe000000u;\n"
    "        // A 4x4 triangular emission mask occupies the spare high bytes.\n"
    "        // Zero retains the old full-face encoding.\n"
    "        uint cells=0u;\n"
    "        if(glow!=0u && pc.eye.w>=4.)\n"
    "            cells=cache.v[3u*gl_NumWorkGroups.x*128u+slot/4u][slot&3u];\n"
    "        bool fine=(cells&65536u)!=0u;\n"
    "        cells&=65535u;\n"
    "        if(fine&&atomicAdd(table.v[bucket].x,0u)!=slot+1u)glow=0u;\n"
    "        mesh.v[target+1].w=(glow>>8)|((cells&255u)<<24);\n"
    "        mesh.v[target+2].w=finish|((cells>>8)<<24);\n"
    "        if(glow!=0u){\n"
    "            uint base=gl_NumWorkGroups.x*128u;\n"
    "            uint id=atomicAdd(table.v[base].w,1u);\n"
    "            if(pc.eye.w>0.&&id<7168u){\n"
    "                vec3 a=uintBitsToFloat(mesh.v[target].xyz);\n"
    "                vec3 b=uintBitsToFloat(mesh.v[target+1].xyz)-a;\n"
    "                vec3 c=uintBitsToFloat(mesh.v[target+2].xyz)-a;\n"
    "                float area=.5*length(cross(b,c));\n"
    "                if(fine){\n"
    "                    uvec4 left=table.v[bucket+1u],right=table.v[bucket+2u];\n"
    "                    uint offset=base+21506u+2u*id;\n"
    "                    table.v[offset]=left;\n"
    "                    table.v[offset+1u]=right;\n"
    "                    mesh.v[target+2].w|=0x400000u;\n"
    "                    ivec4 counts=bitCount(left)+bitCount(right);\n"
    "                    area*=float(counts.x+counts.y+counts.z+counts.w)/256.;\n"
    "                }else if(cells!=0u)area*=float(bitCount(cells))/16.;\n"
    "                uint g=glow>>8;\n"
    "                vec3 rgb=vec3(g&63u,(g>>6)&63u,(g>>12)&63u)*(exp2(float(g>>18)-32.)/63.);\n"
    "                float power=area*dot(rgb,vec3(.2126,.7152,.0722));\n"
    "                table.v[base+2u+id]=uvec4(target,floatBitsToUint(area),floatBitsToUint(power),0u);\n"
    "                if((int(pc.eye.w)&2)!=0){\n"
    "                    vec3 center=a+(b+c)/3.;\n"
    "                    vec4 h=pc.relativeVP*vec4(center-pc.eye.xyz,1.);\n"
    "                    vec2 st=h.w>0.?h.xy/h.w*vec2(.5,-.5)+.5:vec2(-1);\n"
    "                    uint dst=base+7170u+2u*id;\n"
    "                    table.v[dst]=floatBitsToUint(vec4(center,area));\n"
    "                    table.v[dst+1u]=uvec4(floatBitsToUint(st),floatBitsToUint(power),entry.w);\n"
    "                }\n"
    "                mesh.v[target+2].w|=(id+1u)<<8;\n"
    "            }else if(fine){\n"
    "                // No proposal remains. Carry the history owner instead of a\n"
    "                // coarse mask, otherwise a tiny pane can light a whole wall.\n"
    "                // IDs above 7168 have no light-sampling PDF.\n"
    "                mesh.v[target+1].w=(glow>>8)|((slot&255u)<<24);\n"
    "                mesh.v[target+2].w=finish|0x400000u|((7169u+(slot>>16))<<8)|((slot&65280u)<<16);\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "}\n";

static const char color_source[] =
    "#version 460\n"
    "#extension GL_EXT_buffer_reference2 : require\n"
    "#extension GL_EXT_buffer_reference_uvec2 : require\n"
    "layout(local_size_x=128) in;\n"
    "layout(buffer_reference,std430,buffer_reference_align=16) buffer Data {uvec4 v[];};\n"
    "layout(push_constant) uniform Params {uvec2 indexTable,history; mat4 invVP; uint flags,audit;uvec2 current;} pc;\n"
    "layout(binding=0) uniform sampler2D dep;\n"
    "layout(binding=1) uniform sampler2D albedo;\n"
    "layout(binding=2) uniform sampler2D radiance;\n"
    "layout(binding=3) uniform sampler2D normals;\n"
    "uint packEmission(vec3 v){\n"
    "    float peak=max(v.x,max(v.y,v.z));\n"
    "    if(!(peak>1e-5 && peak<65504.))return 0u;\n"
    "    float e=ceil(log2(peak));\n"
    "    uvec3 rgb=uvec3(round(clamp(v*exp2(-e),0.,1.)*63.));\n"
    "    return (uint(e+32.)<<26)|(rgb.b<<20)|(rgb.g<<14)|(rgb.r<<8);\n"
    "}\n"
    "vec3 unpackEmission(uint bits){\n"
    "    uint g=bits>>8;\n"
    "    return vec3(g&63u,(g>>6)&63u,(g>>12)&63u)*(exp2(float(g>>18)-32.)/63.);\n"
    "}\n"
    "void publish(Data table,Data cache,uint index,uint glow,uint finish,uint material,vec3 center,vec2 uv,\n"
    "             uint cells,uint occupied,uvec4 fine0,uvec4 fine1,bool screenOnly){\n"
    "    if(glow==0u)return;\n"
    "    uint offset=gl_NumWorkGroups.x*128u;\n"
    "    uint id=atomicAdd(table.v[offset].w,1u);\n"
    "    uint g=glow>>8;\n"
    "    cache.v[index].w=(cache.v[index].w&0xffffffu)|0xfe000000u;\n"
    "    cache.v[index+1].w=g|((cells&255u)<<24);\n"
    "    cache.v[index+2].w=finish|((cells>>8)<<24)|(screenOnly?0x800000u:0u);\n"
    "    if(id>=7168u)return;\n"
    "    vec3 a=uintBitsToFloat(cache.v[index].xyz);\n"
    "    vec3 b=uintBitsToFloat(cache.v[index+1].xyz)-a;\n"
    "    vec3 c=uintBitsToFloat(cache.v[index+2].xyz)-a;\n"
    "    float area=.5*length(cross(b,c));\n"
    "    if(occupied!=0u){\n"
    "        // Fine masks follow the proposal table and optional audit records.\n"
    "        uint base=offset+21506u+2u*id;\n"
    "        table.v[base]=fine0;\n"
    "        table.v[base+1]=fine1;\n"
    "        cache.v[index+2].w|=0x400000u;\n"
    "        area*=float(occupied)/256.;\n"
    "    }else if(cells!=0u)area*=float(bitCount(cells))/16.;\n"
    "    vec3 rgb=vec3(g&63u,(g>>6)&63u,(g>>12)&63u)*(exp2(float(g>>18)-32.)/63.);\n"
    "    float power=area*dot(rgb,vec3(.2126,.7152,.0722));\n"
    "    if(pc.audit!=0u){\n"
    "        uint dst=offset+7170u+2u*id;\n"
    "        table.v[dst]=floatBitsToUint(vec4(center,area));\n"
    "        table.v[dst+1u]=uvec4(floatBitsToUint(uv),floatBitsToUint(power),material);\n"
    "    }\n"
    "    table.v[offset+2u+id]=uvec4(index-4u,floatBitsToUint(area),floatBitsToUint(power),0u);\n"
    "    cache.v[index+2].w|=(id+1u)<<8;\n"
    "}\n"
    "void observe(uint slot,bool current){\n"
    "    Data table=Data(pc.indexTable);\n"
    "    Data cache=Data(current?pc.current:pc.history);\n"
    "    // Indoor shades are identified by their geometry, independent of\n"
    "    // depth visibility. Only inspect the live draw stream in this mode.\n"
    "    uint shadeGain=pc.flags>>8;\n"
    "    if(shadeGain!=0u&&!current)return;\n"
    "    bool detail=current||(pc.flags&32u)!=0u;\n"
    "    uint index=3u*slot+(current?4u:0u);\n"
    "    if(current){\n"
    "        // Some opaque surfaces lack a depth-validated static sample.\n"
    "        // Never replace a cutout mask or an already published light.\n"
    "        if(slot>=min(cache.v[0].x,cache.v[0].y))return;\n"
    "        uint marker=cache.v[index].w>>24;\n"
    "        bool opaque=marker==255u&&cache.v[index+1].w==~0u&&cache.v[index+2].w==~0u;\n"
    "        bool unlit=marker==254u&&cache.v[index+1].w==0u;\n"
    "        if(!opaque&&!unlit)return;\n"
    "    }else{\n"
    "        uvec4 entry=table.v[slot];\n"
    "        if(entry.x==0u||entry.x==0xffffffffu||(entry.z&255u)!=0u)return;\n"
    "    }\n"
    "    vec3 center=vec3(0);\n"
    "    for(uint i=0;i<3;i++)center+=uintBitsToFloat(cache.v[index+i].xyz)/3.;\n"
    "    mat4 vp=inverse(pc.invVP);\n"
    "    vec4 clip=vp*vec4(center,1.);\n"
    "    if(shadeGain!=0u){\n"
    "        uint kind=cache.v[index+2].w;\n"
    "        if((cache.v[index].w>>24)!=254u||cache.v[index+1].w!=0u||(kind!=6u&&kind!=7u))return;\n"
    "        vec3 power=kind==6u?vec3(2.15,1.96,1.72):vec3(2.8,2.52,2.17);\n"
    "        uint glow=packEmission(power*(float(shadeGain)/4096.));\n"
    "        vec2 uv=clip.w>0.?clip.xy/clip.w*vec2(.5,-.5)+.5:vec2(-1.);\n"
    "        atomicAdd(table.v[gl_NumWorkGroups.x*128u].z,1u);\n"
    "        publish(table,cache,index,glow,79u,cache.v[index].w,center,uv,0u,0u,uvec4(0),uvec4(0),false);\n"
    "        return;\n"
    "    }\n"
    "    if(!(clip.w>0.)||any(greaterThanEqual(abs(clip.xy),vec2((detail?2.:1.)*clip.w)))){\n"
    "        // A nearby shop facade can span the view even with its centroid\n"
    "        // behind the eye. Reject only if all three corners miss one plane.\n"
    "        if(!detail||(pc.flags&9u)!=9u||(cache.v[index].w>>24)!=255u)return;\n"
    "        vec4 reach=vec4(-1e30);\n"
    "        for(uint i=0u;i<3u;i++){\n"
    "            vec4 h=vp*vec4(uintBitsToFloat(cache.v[index+i].xyz),1.);\n"
    "            reach=max(reach,h.wwww+vec4(h.xy,-h.xy));\n"
    "        }\n"
    "        if(any(lessThanEqual(reach,vec4(0.))))return;\n"
    "    }\n"
    "    vec2 uv=clip.w>0.?clip.xy/clip.w*vec2(.5,-.5)+.5:vec2(-1);\n"
    "    ivec2 pixel=min(ivec2(clamp(uv,0.,1.)*vec2(textureSize(dep,0))),textureSize(dep,0)-1);\n"
    "    float z=texelFetch(dep,pixel,0).r;\n"
    "    vec4 h=pc.invVP*vec4(clip.xy/max(clip.w,1e-6),z,1.);\n"
    "    bool valid=all(lessThan(abs(clip.xy),vec2(clip.w)))&&z>0.&&abs(h.w)>=1e-6&&distance(h.xyz/h.w,center)<=.012+.001*clip.w;\n"
    "    if(!valid&&!detail)return;\n"
    "    vec4 base=texelFetch(albedo,pixel,0);\n"
    "    uint finish=1u; // 0 empty, 1 color only. Roughness 2..15, metal and specular 0..3.\n"
    "    if((pc.flags&2u)!=0u){\n"
    "        vec4 mat=texelFetch(radiance,pixel,0);\n"
    "        float metal=(pc.flags&4u)!=0u?mat.a:mat.g;\n"
    "        float spec=texelFetch(normals,pixel,0).a;\n"
    "        uvec3 code=uvec3(round(clamp(vec3(base.a,metal,spec),0.,1.)*vec3(13.,3.,3.)));\n"
    "        finish=(2u+code.x)|(code.y<<4)|(code.z<<6);\n"
    "    }\n"
    "    uint material=packUnorm4x8(vec4(base.rgb,0.))|(finish<<24);\n"
    "    uint glow=0u,cells=0u;bool screenOnly=false;\n"
    "    uvec4 fine0=uvec4(0),fine1=uvec4(0);\n"
    "    uint occupied=0u;\n"
    "    if((pc.flags&1u)!=0u){\n"
    "        glow=valid?packEmission(texelFetch(radiance,pixel,0).rgb):0u;\n"
    "        vec3 a=uintBitsToFloat(cache.v[index].xyz);\n"
    "        vec3 b=uintBitsToFloat(cache.v[index+1].xyz);\n"
    "        vec3 c=uintBitsToFloat(cache.v[index+2].xyz);\n"
    "        float extent=max(dot(a-center,a-center),max(dot(b-center,b-center),dot(c-center,c-center)));\n"
    "        if(extent>4.)glow=0u;\n"
    "        if((pc.flags&8u)!=0u){\n"
    "            // Keep compact bulbs intact. Probe larger faces that are visible\n"
    "            // at useful resolution, including those with a dark center.\n"
    "            screenOnly=detail && (extent>.25||!valid);\n"
    "            if(extent<=(detail?1600.:4.) && extent>.0064 && (glow!=0u || extent>.000049*clip.w*clip.w) &&\n"
    "               (current||(cache.v[index].w>>24)==255u)){\n"
    "                vec3 total=vec3(0);\n"
    "                uint res=screenOnly?(extent>4.&&clip.w<20.?64u:extent>4.?32u:16u):4u;\n"
    "                for(uint k=0u;k<res*res;k++){\n"
    "                    vec2 cell=(vec2(k%res,k/res)+1./3.)/float(res);\n"
    "                    if(cell.x+cell.y>1.)cell=1.-cell;\n"
    "                    vec3 pt=a+cell.x*(b-a)+cell.y*(c-a);\n"
    "                    vec4 q=vp*vec4(pt,1.);\n"
    "                    if(!(q.w>0.)||any(greaterThanEqual(abs(q.xy),vec2(q.w))))continue;\n"
    "                    ivec2 s=min(ivec2((q.xy/q.w*vec2(.5,-.5)+.5)*vec2(textureSize(dep,0))),textureSize(dep,0)-1);\n"
    "                    vec3 e=texelFetch(radiance,s,0).rgb;\n"
    "                    if(!any(greaterThan(e,vec3(1e-5))))continue;\n"
    "                    float depth=texelFetch(dep,s,0).r;\n"
    "                    vec4 world=pc.invVP*vec4(q.xy/q.w,depth,1.);\n"
    "                    if(depth<=0.||abs(world.w)<1e-6||distance(world.xyz/world.w,pt)>.012+.001*q.w)continue;\n"
    "                    if(!valid&&cells==0u){\n"
    "                        material=packUnorm4x8(vec4(texelFetch(albedo,s,0).rgb,0.))|0x01000000u;\n"
    "                        finish=1u;\n"
    "                    }\n"
    "                    total+=e;\n"
    "                    vec2 uv4=cell*4.;\n"
    "                    uvec2 sub=uvec2(uv4);\n"
    "                    if(fract(uv4.x)+fract(uv4.y)>1.)sub=3u-sub;\n"
    "                    cells|=1u<<(sub.x+4u*sub.y);\n"
    "                    if(screenOnly){\n"
    "                        vec2 f=cell*16.;\n"
    "                        uvec2 bin=uvec2(f);\n"
    "                        if(fract(f.x)+fract(f.y)>1.)bin=15u-bin;\n"
    "                        uint n=bin.x+16u*bin.y;\n"
    "                        if(n<128u)fine0[n>>5]|=1u<<(n&31u);\n"
    "                        else fine1[(n>>5)-4u]|=1u<<(n&31u);\n"
    "                    }\n"
    "                }\n"
    "                ivec4 counts=bitCount(fine0)+bitCount(fine1);\n"
    "                occupied=uint(counts.x+counts.y+counts.z+counts.w);\n"
    "                float fraction=occupied!=0u?float(occupied)/256.:float(bitCount(cells))/16.;\n"
    "                glow=fraction<=0.?0u:packEmission(total/(float(res*res)*fraction));\n"
    "                if(cells==65535u)cells=0u;\n"
    "            }\n"
    "            if(!current){\n"
    "                // The center and part of the footprint can be visible while\n"
    "                // a tree, actor or the edge of the frame hides the rest.\n"
    "                // Retire missing cells individually only after seeing the\n"
    "                // surface itself. Never import another slot's mask.\n"
    "                uint previous=table.v[slot].z;\n"
    "                uint old=gl_NumWorkGroups.x*128u+35842u+3u*(slot&65535u);\n"
    "                bool prior=detail&&screenOnly&&(previous>>8)!=0u&&atomicAdd(table.v[old].x,0u)==slot+1u;\n"
    "                if(!valid&&glow==0u){\n"
    "                    if(!prior)return;\n"
    "                    material=table.v[slot].w;\n"
    "                }\n"
    "                if(prior){\n"
    "                    uint keep=0u;\n"
    "                    for(uint j=0u;j<8u;j++){\n"
    "                        uint seen=j<4u?fine0[j]:fine1[j-4u];\n"
    "                        uint bits=table.v[old+1u+(j>>2)][j&3u]&~seen;\n"
    "                        while(bits!=0u){\n"
    "                            uint k=j*32u+uint(findLSB(bits));\n"
    "                            bits&=bits-1u;\n"
    "                            vec2 cell=(vec2(k&15u,k>>4)+1./3.)/16.;\n"
    "                            if(cell.x+cell.y>1.)cell=1.-cell;\n"
    "                            vec3 pt=a+cell.x*(b-a)+cell.y*(c-a);\n"
    "                            vec4 q=vp*vec4(pt,1.);\n"
    "                            if(q.w>0.&&all(lessThan(abs(q.xy),vec2(q.w)))){\n"
    "                                ivec2 s=min(ivec2((q.xy/q.w*vec2(.5,-.5)+.5)*vec2(textureSize(dep,0))),textureSize(dep,0)-1);\n"
    "                                float depth=texelFetch(dep,s,0).r;\n"
    "                                vec4 world=pc.invVP*vec4(q.xy/q.w,depth,1.);\n"
    "                                if(depth>0.&&abs(world.w)>=1e-6&&distance(world.xyz/world.w,pt)<=.012+.001*q.w)continue;\n"
    "                            }\n"
    "                            if(j<4u)fine0[j]|=1u<<(k&31u);\n"
    "                            else fine1[j-4u]|=1u<<(k&31u);\n"
    "                            keep++;\n"
    "                        }\n"
    "                    }\n"
    "                    if(keep!=0u){\n"
    "                        if(occupied==0u)glow=previous;\n"
    "                        else{\n"
    "                            vec3 before=unpackEmission(previous);\n"
    "                            vec3 now=unpackEmission(glow);\n"
    "                            glow=packEmission(mix(now,before,float(keep)/float(keep+occupied)));\n"
    "                        }\n"
    "                        occupied+=keep;\n"
    "                    }\n"
    "                }\n"
    "                if(detail){\n"
    "                    uint bucket=gl_NumWorkGroups.x*128u+35842u+3u*(slot&65535u);\n"
    "                    if(occupied!=0u&&glow!=0u){\n"
    "                        uint owner=atomicCompSwap(table.v[bucket].x,0u,slot+1u);\n"
    "                        if(owner==0u||owner==slot+1u){\n"
    "                            table.v[bucket+1u]=fine0;\n"
    "                            table.v[bucket+2u]=fine1;\n"
    "                            cells|=65536u;\n"
    "                        }else glow=0u; // Collision falls back to live proposals.\n"
    "                    }else atomicCompSwap(table.v[bucket].x,slot+1u,0u);\n"
    "                }\n"
    "                if(glow!=0u)cache.v[3u*gl_NumWorkGroups.x*128u+slot/4u][slot&3u]=cells;\n"
    "            }\n"
    "        }\n"
    "        if(glow!=0u)atomicAdd(table.v[gl_NumWorkGroups.x*128u].z,1u);\n"
    "    }\n"
    "    if(current){\n"
    "        publish(table,cache,index,glow,finish,material,center,uv,cells,occupied,fine0,fine1,screenOnly);\n"
    "        return;\n"
    "    }\n"
    "    table.v[slot].w=material;\n"
    "    table.v[slot].z=glow;\n"
    "    atomicAdd(table.v[gl_NumWorkGroups.x*128u].x,1u);\n"
    "}\n"
    "void main(){\n"
    "    uint slot=gl_GlobalInvocationID.x;\n"
    "    observe(slot,false);\n"
    "    if((pc.flags&16u)!=0u)observe(slot,true);\n"
    "}\n";

static bool color_init(VkDevice dev) {
    VkDescriptorSetLayoutBinding bindings[4];
    for (int i=0;i<4;i++) bindings[i]=(VkDescriptorSetLayoutBinding){
        i,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    VkDescriptorSetLayoutCreateInfo di={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=4,.pBindings=bindings};
    if (vkCreateDescriptorSetLayout(dev,&di,NULL,&live.colors)!=VK_SUCCESS) return false;
    VkPushConstantRange range={VK_SHADER_STAGE_COMPUTE_BIT,0,96};
    VkPipelineLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&live.colors,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
    if (vkCreatePipelineLayout(dev,&li,NULL,&live.color_layout)!=VK_SUCCESS) return false;
    VkShaderModule shader=vk_compile_glsl(color_source,STAGE_COMPUTE,"world albedo");
    if (!shader) return false;
    VkComputePipelineCreateInfo ci={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=live.color_layout,
        .stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,
                .module=shader,.pName="main"}};
    VkResult r=vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&ci,NULL,&live.color);
    vkDestroyShaderModule(dev,shader,NULL);
    return r==VK_SUCCESS;
}

// Read only the G-buffer, before post processing. Store the validated
// intrinsic color for a future frame, never illuminated screen color.
void vk_ray_remember_color(VkImageView dep,VkImageView albedo,VkImageView surface,VkImageView normals,unsigned flags,const float *inverse) {
    if (!live.built || !live.retain || !dep || !albedo) return;
    VkCommandBuffer cmd=vk_cmd();
    vk_full_barrier(cmd);
    VkDescriptorSet ds=vk_alloc_set(live.colors);
    VkWriteDescriptorSet writes[4];
    VkDescriptorImageInfo views[4];
    VkImageView sources[]={dep,albedo,surface,normals};
    for (int i=0;i<4;i++) {
        views[i]=(VkDescriptorImageInfo){vk_default_sampler(false),sources[i],VK_IMAGE_LAYOUT_GENERAL};
        writes[i]=(VkWriteDescriptorSet){.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=ds,.dstBinding=i,
            .descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,.pImageInfo=&views[i]};
    }
    rec_UpdateDescriptorSets(4,writes);
    struct { VkDeviceAddress index,history;float inv[16];uint32_t flags,audit;VkDeviceAddress current; }
        pc={live.index.addr,live.history.addr,{0},flags,live.audit,capture.addr};
    if (live.patches) pc.flags|=8u;
    if (live.patch_history && live.distribution) pc.flags|=32u;
    if ((live.patches || (flags>>8)) && live.distribution && (flags&1u)) pc.flags|=16u;
    memcpy(pc.inv,inverse,sizeof pc.inv);
    rec_CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,live.color);
    rec_CmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,live.color_layout,0,1,&ds,0,NULL);
    rec_CmdPushConstants(cmd,live.color_layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof pc,&pc);
    rec_CmdDispatch(cmd,HISTORY_SLOTS/128,1,1);
    if (pc.flags&16u) {
        vk_full_barrier(cmd);
        VkDeviceAddress addresses[4]={live.unique?vk_ray_vertices():0,vk_ray_mesh_lights()};
        rec_CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,live.distribution);
        rec_CmdPushConstants(cmd,live.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof addresses,addresses);
        rec_CmdDispatch(cmd,1,1,1);
        vk_full_barrier(cmd);
        if (live.light_grid) {
            // Reserve a complete table per cell after the sparse mask cache.
            struct { VkDeviceAddress mesh,index; float eye[4]; } grid={vk_ray_vertices(),vk_ray_mesh_lights(),{0}};
            memcpy(grid.eye,live.eye,sizeof grid.eye);
            bool fabric=(flags>>8)!=0;
            rec_CmdPushConstants(cmd,live.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof grid,&grid);
            rec_CmdDispatch(cmd,fabric?256:64,1,1);
            vk_full_barrier(cmd);
        }
    }
}

// One workgroup constructs a discrete distribution over the active
// emissive triangles. Keep its header adjacent to the history counters.
static const char distribution_source[] =
            "#version 460\n"
            "#extension GL_EXT_buffer_reference2 : require\n"
            "#extension GL_EXT_buffer_reference_uvec2 : require\n"
            "layout(local_size_x=128) in;\n"
            "layout(buffer_reference,std430,buffer_reference_align=16) buffer Data {uvec4 v[];};\n"
            "layout(push_constant) uniform Params {uvec2 mesh,indexTable;vec4 eye;} pc;\n"
            "shared float laneSum[128];\n"
            "// A moving camera may submit the same static face under another draw\n"
            "// identity. Merge repeated light proposals, leaving the BVH intact.\n"
            "// Two 16-bit list links per word keep shared memory below 16 KiB.\n"
            "shared uint heads[256], links[3584];\n"
            "uint bucket(Data mesh,uint v){\n"
            "    vec3 a=uintBitsToFloat(mesh.v[v].xyz);\n"
            "    vec3 b=uintBitsToFloat(mesh.v[v+1].xyz);\n"
            "    vec3 c=uintBitsToFloat(mesh.v[v+2].xyz);\n"
            "    uvec3 p=uvec3(ivec3(floor((a+b+c)*(4./3.)+.5)));\n"
            "    return (p.x*73856093u ^ p.y*19349663u ^ p.z*83492791u)&255u;\n"
            "}\n"
            "bool sameFace(Data mesh,uint a,uint b){\n"
            "    // Identical vertex order also preserves the barycentric patch layout.\n"
            "    for(uint k=0u;k<3u;k++){\n"
            "        vec3 delta=uintBitsToFloat(mesh.v[a+k].xyz)-uintBitsToFloat(mesh.v[b+k].xyz);\n"
            "        if(!(dot(delta,delta)<.00000625))return false;\n"
            "    }\n"
            "    return true;\n"
            "}\n"
            "void mergeFaces(Data lights,uint count,uint lane){\n"
            "    Data mesh=Data(pc.mesh);\n"
            "    for(uint k=lane;k<256u;k+=128u)heads[k]=0u;\n"
            "    if(lane==0u)lights.v[1].w=0u;\n"
            "    memoryBarrierBuffer();\n"
            "    barrier();\n"
            "    for(uint k=lane*2u;k<count;k+=256u){\n"
            "        uint packed=0u;\n"
            "        for(uint j=k;j<min(count,k+2u);j++){\n"
            "            uint h=bucket(mesh,lights.v[j+2u].x);\n"
            "            packed|=atomicExchange(heads[h],j+1u)<<((j&1u)*16u);\n"
            "        }\n"
            "        links[k>>1]=packed;\n"
            "    }\n"
            "    barrier();\n"
            "    for(uint k=lane;k<count;k+=128u){\n"
            "        uint v=lights.v[k+2u].x;\n"
            "        uint best=k,lowest=v;\n"
            "        uint cursor=heads[bucket(mesh,v)];\n"
            "        for(uint step=0u;cursor!=0u&&step<count;step++){\n"
            "            uint j=cursor-1u,other=lights.v[j+2u].x;\n"
            "            // Prefer a complete observation to a sliver near the screen edge.\n"
            "            uint area=lights.v[j+2u].y,prior=lights.v[best+2u].y;\n"
            "            bool first=other<lowest||(other==lowest&&j<best);\n"
            "            if((area>prior||(area==prior&&first))&&sameFace(mesh,v,other)){\n"
            "                best=j;lowest=other;\n"
            "            }\n"
            "            cursor=(links[j>>1]>>((j&1u)*16u))&65535u;\n"
            "        }\n"
            "        lights.v[k+2u].w=best;\n"
            "    }\n"
            "    memoryBarrierBuffer();\n"
            "    barrier();\n"
            "    for(uint k=lane;k<count;k+=128u){\n"
            "        uint v=lights.v[k+2u].x,best=lights.v[k+2u].w;\n"
            "        uint lowest=lights.v[best+2u].x;\n"
            "        // Near equality is not transitive. Only copy from a face that\n"
            "        // survives this pass, so no lane reads another lane's writes.\n"
            "        if(best!=k&&lights.v[best+2u].w==best){\n"
            "            lights.v[k+2u].z=0u;\n"
            "            if(v!=lowest){\n"
            "                // The PDF, fine/coarse mask, projection requirement and\n"
            "                // radiance must describe the same emitting patch.\n"
            "                mesh.v[v+1u].w=mesh.v[lowest+1u].w;\n"
            "                uint flags=mesh.v[lowest+2u].w&~0x1fffffu;\n"
            "                mesh.v[v+2u].w=flags|((best+1u)<<8)|(mesh.v[v+2u].w&255u);\n"
            "            }\n"
            "            atomicAdd(lights.v[1].w,1u);\n"
            "        }\n"
            "    }\n"
            "    memoryBarrierBuffer();\n"
            "    barrier();\n"
            "}\n"
            "void main(){\n"
            "    Data lights=Data(pc.indexTable);\n"
            "    uint lane=gl_LocalInvocationID.x;\n"
            "    uint count=min(lights.v[0].w,7168u);\n"
            "    bool grid=gl_NumWorkGroups.x>1u;\n"
            "    if(!grid&&any(notEqual(pc.mesh,uvec2(0))))mergeFaces(lights,count,lane);\n"
            "    uint cell=gl_WorkGroupID.x;\n"
            "    // Fit 16x16 tables of at most 1023 faces into the 64x7169\n"
            "    // existing entries. Fall back to the full-capacity grid on overflow.\n"
            "    bool fine=gl_NumWorkGroups.x==256u&&count<1024u;\n"
            "    if(!fine&&cell>=64u)return;\n"
            "    uint base=grid?232450u+cell*(fine?1024u:7169u)+1u:2u;\n"
            "    uint span=(count+127u)/128u;\n"
            "    uint first=lane*span,last=min(count,first+span);\n"
            "    precise float sum=0.;\n"
            "    if(grid){\n"
            "        Data mesh=Data(pc.mesh);\n"
            "        // Localized shade lights need a finer PDF than street lamps.\n"
            "        float size=fine?2.:6.;\n"
            "        float soft=fine?1.75:16.;\n"
            "        int side=fine?16:8;\n"
            "        vec3 center=size*(floor(pc.eye.xyz/size)+vec3(int(cell)%side-side/2,0,int(cell)/side-side/2)+.5);\n"
            "        for(uint i=first;i<last;i++){\n"
            "            uvec4 e=lights.v[i+2u];\n"
            "            vec3 a=uintBitsToFloat(mesh.v[e.x].xyz);\n"
            "            vec3 b=uintBitsToFloat(mesh.v[e.x+1u].xyz);\n"
            "            vec3 c=uintBitsToFloat(mesh.v[e.x+2u].xyz);\n"
            "            vec3 delta=((a-center)+(b-center)+(c-center))/3.;\n"
            "            // Soften the proposal over one cell. Actual geometry, intensity\n"
            "            // and visibility are evaluated at the shading point as usual.\n"
            "            float power=uintBitsToFloat(e.z)/clamp(soft+dot(delta,delta),soft,16384.);\n"
            "            sum+=power;\n"
            "            lights.v[base+i]=uvec4(e.xy,floatBitsToUint(power),0u);\n"
            "        }\n"
            "    }else for(uint i=first;i<last;i++)sum+=uintBitsToFloat(lights.v[i+2u].z);\n"
            "    laneSum[lane]=sum;\n"
            "    barrier();\n"
            "    // Scan the lane totals in a fixed order. Regrouping float sums\n"
            "    // across lanes can decrease the CDF or give a zero-weight face\n"
            "    // a nonempty interval after a bright panel and many small lamps.\n"
            "    if(lane==0u){\n"
            "        precise float running=0.;\n"
            "        for(uint i=0u;i<128u;i++){\n"
            "            running+=laneSum[i];\n"
            "            laneSum[i]=running;\n"
            "        }\n"
            "    }\n"
            "    barrier();\n"
            "    float basePower=lane==0u?0.:laneSum[lane-1u];\n"
            "    precise float localPrefix=0.;\n"
            "    for(uint i=first;i<last;i++){\n"
            "        localPrefix+=uintBitsToFloat(lights.v[base+i].z);\n"
            "        lights.v[base+i].w=floatBitsToUint(basePower+localPrefix);\n"
            "    }\n"
            "    if(lane==0u){\n"
            "        if(grid){\n"
            "            lights.v[base-1u].z=floatBitsToUint(laneSum[127]);\n"
            "            if(cell==0u)lights.v[1].w|=fine?0xc0000000u:0x80000000u;\n"
            "        }else{\n"
            "            lights.v[1].y=count;\n"
            "            lights.v[1].z=floatBitsToUint(laneSum[127]);\n"
            "            if(all(equal(pc.mesh,uvec2(0))))lights.v[1].w=0u;\n"
            "        }\n"
            "    }\n"
            "}\n";

static bool history_init(VkDevice dev) {
    if (!color_init(dev)) return false;
    VkPushConstantRange range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 120};
    VkPipelineLayoutCreateInfo li = {.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&live.colors,.pushConstantRangeCount=1, .pPushConstantRanges=&range};
    if (vkCreatePipelineLayout(dev,&li,NULL,&live.layout)!=VK_SUCCESS) return false;
    VkShaderModule shader = vk_compile_glsl(history_source, STAGE_COMPUTE, "world history");
    if (!shader) return false;
    VkComputePipelineCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout=live.layout,
        .stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage=VK_SHADER_STAGE_COMPUTE_BIT,
                .module=shader, .pName="main"}};
    VkResult r = vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&ci,NULL,&live.resolve);
    vkDestroyShaderModule(dev,shader,NULL);
    if (r!=VK_SUCCESS) return false;
    if (!ENV("LARECOMP_WORLD_OCCLUDED") || atoi(ENV("LARECOMP_WORLD_OCCLUDED"))) {
        char source[sizeof(history_source)+64];
        snprintf(source,sizeof source,"#version 460\n#define WORLD_OCCLUDED\n%s",strchr(history_source,'\n')+1);
        ci.stage.module=vk_compile_glsl(source,STAGE_COMPUTE,"world occluded history");
        if (!ci.stage.module) return false;
        r=vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&ci,NULL,&live.hidden);
        vkDestroyShaderModule(dev,ci.stage.module,NULL);
    }
    if (r!=VK_SUCCESS) return false;
    // Prefer measured surface emission to authored fill volumes in isolated mode.
    const char *mesh_option=ENV("LARECOMP_WORLD_MESH_LIGHTS");
    if (mesh_option ? atoi(mesh_option) : (ENV("LARECOMP_WORLD_RELIGHT") && atoi(ENV("LARECOMP_WORLD_RELIGHT")))) {
        ci.stage.module=vk_compile_glsl(distribution_source,STAGE_COMPUTE,"mesh lights");
        if (!ci.stage.module) return false;
        r=vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&ci,NULL,&live.distribution);
        vkDestroyShaderModule(dev,ci.stage.module,NULL);
    }
    return r==VK_SUCCESS &&
        ray_buffer(&live.index, HISTORY_SLOTS*16+(live.light_grid?(232450+64*7169)*16:
            32+7168*16+(live.patches?2*AUDIT_BYTES:(live.audit?AUDIT_BYTES:0))+(live.patch_history?65536*48:0)), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT, false) &&
        ray_buffer(&live.history, HISTORY_SLOTS*(TRI_BYTES+(live.patches?4:0)), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
}

static void history_resolve(VkCommandBuffer cmd,VkImageView depth) {
    struct {
        VkDeviceAddress mesh,index,history;
        uint32_t first,capacity;
        float eye[4],relativeVP[16],radius,pad;
    } pc = {capture.addr,live.index.addr,live.history.addr,WORLD_MAX+WATER_MAX,HISTORY_MAX,{0},{0},72.f,0};
    const char *radius=ENV("LARECOMP_WORLD_HISTORY_RADIUS");
    if (radius) {
        float distance=strtof(radius,NULL);
        if (distance>=8.f && distance<=256.f) pc.radius=distance;
    }
    memcpy(pc.eye, live.eye, sizeof pc.eye);
    pc.eye[3]=live.distribution ? (live.audit ? 2.f : 1.f)+(live.patches ? 4.f : 0.f)+(live.patch_history ? 8.f : 0.f) : 0.f;
    // A single well-conditioned projection for all stale casters. On a
    // singular view, keep nearby geometry rather than evicting it.
    float to_world[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, pc.eye[0],pc.eye[1],pc.eye[2],1};
    if (!ray_clip_transform(pc.relativeVP,live.inverse,to_world))
        memset(pc.relativeVP,0,sizeof pc.relativeVP);
    vk_full_barrier(cmd);
    bool hidden=depth && live.hidden;
    rec_CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,hidden ? live.hidden : live.resolve);
    if (hidden) {
        VkDescriptorSet ds=vk_alloc_set(live.colors);
        VkDescriptorImageInfo image={vk_default_sampler(false),depth,VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet write={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=ds,.dstBinding=0,
            .descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,.pImageInfo=&image};
        rec_UpdateDescriptorSets(1,&write);
        rec_CmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,live.layout,0,1,&ds,0,NULL);
    }
    rec_CmdPushConstants(cmd,live.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof pc,&pc);
    rec_CmdDispatch(cmd,HISTORY_SLOTS/128,1,1);
    if (live.distribution) {
        vk_full_barrier(cmd);
        pc.index=vk_ray_mesh_lights();
        pc.mesh=live.unique?vk_ray_vertices():0;
        rec_CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,live.distribution);
        rec_CmdPushConstants(cmd,live.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,32,&pc);
        rec_CmdDispatch(cmd,1,1,1);
    }
}

static bool world_init(void) {
    VkDevice dev = g_vk.dev;
    VkCommandPoolCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = g_vk.qfam};
    if (vkCreateCommandPool(dev, &ci, NULL, &live.pool) != VK_SUCCESS) return false;
    VkCommandBufferAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = live.pool, .level = VK_COMMAND_BUFFER_LEVEL_SECONDARY, .commandBufferCount = 1};
    VkCommandBufferInheritanceInfo inherit = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT, .pInheritanceInfo = &inherit};
    VkBufferUsageFlags input = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    live.retain = !ENV("LARECOMP_WORLD_HISTORY") || atoi(ENV("LARECOMP_WORLD_HISTORY"));
    live.unique = ENV("LARECOMP_WORLD_UNIQUE_LIGHTS") && atoi(ENV("LARECOMP_WORLD_UNIQUE_LIGHTS"));
    live.audit = live.retain && ENV("LARECOMP_WORLD_PAIR") && ENV("LARECOMP_WORLD_FIXTURE_DUMP") && atoi(ENV("LARECOMP_WORLD_FIXTURE_DUMP"));
    live.patches = ENV("LARECOMP_WORLD_EMISSION_PATCHES") && atoi(ENV("LARECOMP_WORLD_EMISSION_PATCHES"));
    live.patch_history = live.patches && ENV("LARECOMP_WORLD_PATCH_HISTORY") && atoi(ENV("LARECOMP_WORLD_PATCH_HISTORY"));
    live.light_grid=live.patches && ENV("LARECOMP_WORLD_LIGHT_GRID") && atoi(ENV("LARECOMP_WORLD_LIGHT_GRID"));
    if (live.retain && !history_init(dev)) goto fail;
    uint32_t slots = live.retain ? WORLD_MAX + WATER_MAX + HISTORY_MAX : WORLD_MAX;
    if (!ray_buffer(&capture, WORLD_HEADER + (slots + WATER_MAX) * TRI_BYTES, input | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                    VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, false) ||
        !ray_buffer(&live.stats, WORLD_HEADER+32+(live.audit?AUDIT_BYTES+7168*16:0), VK_BUFFER_USAGE_TRANSFER_DST_BIT, true) ||
        !ray_buffer(&live.instance, sizeof(VkAccelerationStructureInstanceKHR), input, true)) goto fail;
    // A water surface is submitted after lighting. Keep its vertices for the
    // next build only. A map/reset starts with an inactive tail, and fewer
    // submissions next frame cannot leave any old triangles in the scene.
    VkDeviceSize water_bytes = WATER_MAX * TRI_BYTES;
    VkDeviceSize late = WORLD_HEADER + WORLD_MAX * TRI_BYTES;
    if (vkAllocateCommandBuffers(dev, &ai, &live.initialize) != VK_SUCCESS ||
        vkBeginCommandBuffer(live.initialize, &begin) != VK_SUCCESS) goto fail;
    world_sync(live.initialize);
    if (live.retain) vkCmdFillBuffer(live.initialize,live.index.buffer,0,VK_WHOLE_SIZE,0);
    vkCmdFillBuffer(live.initialize, capture.buffer, late, water_bytes, 0x7fc00000);
    if (vkEndCommandBuffer(live.initialize) != VK_SUCCESS) goto fail;
    if (vkAllocateCommandBuffers(dev, &ai, &live.clear) != VK_SUCCESS ||
        vkBeginCommandBuffer(live.clear, &begin) != VK_SUCCESS) goto fail;
    world_sync(live.clear);
    uint32_t header[WORLD_HEADER/4] = {0, WORLD_MAX-WATER_MAX, [12] = WATER_MAX, [14] = live.retain ? HISTORY_SLOTS-1 : 0};
    if (live.retain) vkCmdFillBuffer(live.clear,live.index.buffer,HISTORY_SLOTS*16,32,0);
    memcpy(header+10,&live.index.addr,sizeof live.index.addr);
    if (live.retain) vkCmdFillBuffer(live.clear,capture.buffer,late+water_bytes,HISTORY_MAX*TRI_BYTES,0x7fc00000);
    vkCmdUpdateBuffer(live.clear, capture.buffer, 0, sizeof header, header);
    vkCmdFillBuffer(live.clear, capture.buffer, WORLD_HEADER, (WORLD_MAX-WATER_MAX)*TRI_BYTES, 0x7fc00000);
    VkBufferCopy tail = {late, late-water_bytes, water_bytes};
    vkCmdCopyBuffer(live.clear, capture.buffer, capture.buffer, 1, &tail);
    world_sync(live.clear);
    vkCmdFillBuffer(live.clear, capture.buffer, late, water_bytes, 0x7fc00000);
    world_sync(live.clear);
    if (vkEndCommandBuffer(live.clear) != VK_SUCCESS ||
        vkAllocateCommandBuffers(dev, &ai, &live.build) != VK_SUCCESS ||
        vkBeginCommandBuffer(live.build, &begin) != VK_SUCCESS) goto fail;
    world_sync(live.build);
    if (!ray_scene_build(live.build, &live.scene.blas, &live.scene.tlas, &live.instance,
                         capture.addr + WORLD_HEADER, 16, slots, 0) || vkEndCommandBuffer(live.build) != VK_SUCCESS) goto fail;
    VkAccelerationStructureDeviceAddressInfoKHR address = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, .accelerationStructure = live.scene.tlas.handle};
    live.scene.address = ray_vkGetAccelerationStructureDeviceAddressKHR(dev, &address);
    if (!live.scene.address) goto fail;
    LOG("[world] live BVH ready, %u primitive slots\n", slots);
    return true;
fail:
    vkDestroyCommandPool(dev, live.pool, NULL);
    drop_world(&live.scene);
    ray_free(&live.instance);
    ray_free(&live.stats);
    ray_free(&live.index);
    ray_free(&live.history);
    vkDestroyPipeline(dev,live.color,NULL);
    vkDestroyPipelineLayout(dev,live.color_layout,NULL);
    vkDestroyDescriptorSetLayout(dev,live.colors,NULL);
    vkDestroyPipeline(dev,live.resolve,NULL);
    vkDestroyPipeline(dev,live.hidden,NULL);
    vkDestroyPipeline(dev,live.distribution,NULL);
    vkDestroyPipelineLayout(dev,live.layout,NULL);
    ray_free(&capture);
    capture = (RayBuffer){0};
    memset(&live, 0, sizeof live);
    return false;
}

uint32_t vk_ray_history_first(void) { return WORLD_MAX + WATER_MAX; }
uint64_t vk_ray_mesh_lights(void) { return live.distribution ? live.index.addr+HISTORY_SLOTS*16 : 0; }
uint64_t vk_ray_vertices(void) { return capture.addr + WORLD_HEADER; }

static uint64_t world_build(const float *camera,VkImageView depth) {
    if (!initialized) return 0;
    // A local light can request the acceleration structure before the
    // directional pass supplies the camera. Use the last valid eye then.
    if (camera) {
        memcpy(live.eye, camera+16, 3*sizeof(float));
        memcpy(live.inverse,camera,16*sizeof(float));
    }
    if (!live.built) {
        if (live.retain) history_resolve(vk_cmd(),depth);
        rec_CmdExecuteCommands(vk_cmd(), 1, &live.build);
        live.built = true;
    }
    return live.scene.address;
}

// Read only the proposals sampled for the requested frame. No GPU wait.
static void save_mesh_sources(const uint32_t *p) {
    FILE *f=fopen("build/mesh_sources.csv","w");
    if (!f) return;
    fputs("x,y,z,area,u,v,power,rgb,finish,vertex,original_power\n",f);
    for (unsigned i=0;i<p[21] && i<7168;i++) {
        const uint32_t *src=p+24+i*8;
        float a[7];
        memcpy(a,src,sizeof a);
        const uint32_t *target=p+(WORLD_HEADER+32+AUDIT_BYTES)/4+4*i;
        float power;
        memcpy(&power,target+2,sizeof power);
        fprintf(f,"%.7f,%.7f,%.7f,%.8g,%.7g,%.7g,%.8g,%02X%02X%02X,%u,%u,%.8g\n",
                a[0],a[1],a[2],a[3],a[4],a[5],power,src[7]&255,(src[7]>>8)&255,(src[7]>>16)&255,src[7]>>24,target[0],a[6]);
    }
    fclose(f);
    LOG("[world] saved build/mesh_sources.csv at %llu\n",(unsigned long long)live.sampled);
}

static void world_present(uint64_t frame) {
    if (live.seq && vk_completed_seq() >= live.seq) {
        if (vmaInvalidateAllocation(g_vk.vma, live.stats.allocation, 0, VK_WHOLE_SIZE) == VK_SUCCESS) {
            uint32_t *p = live.stats.mapped;
            if (live.distribution) {
                if (live.unique) LOG("[world] duplicate emitter proposals %u/%u\n",p[23]&0x3fffffffu,p[21]);
                if (live.audit && live.sampled==vk_world_pair) save_mesh_sources(p);
                float power;
                memcpy(&power,p+22,sizeof power);
                LOG("[world] mesh lights %u/%u weight %.6g\n",p[21],p[19],power);
            }
            if (live.retain && live.hidden) LOG("[world] occluded casters %u\n",p[20]);
            if (live.retain && (p[18] || p[19])) LOG("[world] emission refreshed %u published %u\n",p[18],p[19]);
            if (live.retain) LOG("[world] albedo refreshed %u retained %u\n",p[16],p[17]);
            if (live.retain) LOG("[world] retained %u/%u index-misses %u%s\n",p[13],HISTORY_MAX,p[9],p[13]>HISTORY_MAX ? " OVERFLOW":"");
            LOG("[world] frame %llu triangles %u/%u terrain %u foliage %u other %u cascade %u grass %u actors %u water-next %u/%u%s\n",
                (unsigned long long)live.sampled, p[0], p[1], p[2], p[3], p[4], p[5], p[7], p[8], p[6], p[12], p[0]>p[1] || p[6]>p[12] ? " OVERFLOW" : "");
        }
        live.seq = 0;
    }
    bool audit=live.audit && live.distribution && frame==vk_world_pair;
    bool regular=frame%30==0 && !(live.audit && frame<vk_world_pair && vk_world_pair-frame<8);
    if (!live.seq && live.built && (audit || regular)) {
        // Water writes after the build barrier. Make those counters visible
        // to the transfer before asynchronously sampling the header.
        vk_full_barrier(vk_cmd());
        VkBufferCopy region = {0, 0, WORLD_HEADER};
        rec_CmdCopyBuffer(vk_cmd(), capture.buffer, live.stats.buffer, 1, &region);
        if (live.retain) {
            VkBufferCopy counters={HISTORY_SLOTS*16,WORLD_HEADER,32};
            rec_CmdCopyBuffer(vk_cmd(), live.index.buffer, live.stats.buffer, 1, &counters);
            if (audit) {
                VkBufferCopy records={HISTORY_SLOTS*16+32+7168*16,WORLD_HEADER+32,AUDIT_BYTES};
                rec_CmdCopyBuffer(vk_cmd(),live.index.buffer,live.stats.buffer,1,&records);
                VkBufferCopy final={HISTORY_SLOTS*16+32,WORLD_HEADER+32+AUDIT_BYTES,7168*16};
                rec_CmdCopyBuffer(vk_cmd(),live.index.buffer,live.stats.buffer,1,&final);
            }
        }
        live.seq = vk_pending_seq();
        live.sampled = frame;
    }
    if (!initialized || !live.built) rec_CmdExecuteCommands(vk_cmd(), 1, &live.initialize);
    rec_CmdExecuteCommands(vk_cmd(), 1, &live.clear);
    live.built = false;
    initialized = true;
}
