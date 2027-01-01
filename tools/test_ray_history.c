// Headless GPU regression test for the production history compute shader.
// One workgroup, one submitted triangle, 2,048 builds without resubmission.
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define CHECK(call)                                                                                                    \
    do {                                                                                                               \
        VkResult result = (call);                                                                                      \
        if (result != VK_SUCCESS) {                                                                                    \
            fprintf(stderr, "%s failed (%d)\n", #call, result);                                                        \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

enum { FRAMES = 2048, TABLE = 128, BYTES = 22 * 1024 * 1024 };
typedef struct {
    VkDeviceAddress mesh, index, history;
    uint32_t first, capacity;
    float eye[4], relativeVP[16], radius, pad;
} Params;

int main(int argc, char **argv) {
    assert(argc == 2 || argc == 3);
    bool temporal = argc == 3 && !strcmp(argv[2], "temporal");
    bool guide = argc == 3 && !strcmp(argv[2], "guide");
    bool gather = argc == 3 && !strcmp(argv[2], "gather");
    bool shadow = gather || guide || temporal || (argc == 3 && !strcmp(argv[2], "shadow"));
    bool gloss = argc == 3 && !strcmp(argv[2], "gloss");
    bool surface = argc == 3 && !strcmp(argv[2], "surface");
    bool persistent = argc == 3 && !strcmp(argv[2], "persistent");
    bool patches = persistent || (argc == 3 && !strcmp(argv[2], "patches"));
    bool glow = patches || (argc == 3 && !strcmp(argv[2], "emission"));
    bool finish = argc == 3 && !strcmp(argv[2], "finish");
    bool hidden = argc == 3 && !strcmp(argv[2], "hidden");
    bool cdf = argc == 3 && !strncmp(argv[2], "cdf", 3);
    bool full_merge=cdf && !strcmp(argv[2],"cdfmergefull");
    bool merge=full_merge || (cdf && !strcmp(argv[2],"cdfmerge"));
    unsigned pairs=full_merge ? 7168u : 128u;
    bool fine=cdf && !strcmp(argv[2],"cdffine");
    bool overflow=cdf && !strcmp(argv[2],"cdfoverflow");
    bool grid=fine || overflow || (cdf && !strcmp(argv[2],"cdfgrid"));
    bool hdr=cdf && !strcmp(argv[2],"cdfhdr");
    int entries = hdr ? 14336 : fine ? 1023 : overflow ? 1024 : (grid || full_merge) ? 14336 : merge ? 257 : cdf ? atoi(argv[2]+3) : 0;
    bool collision = !shadow && !surface && argc == 3 && !gloss && !glow && !finish && !hidden && !cdf;
    bool history = !shadow && !surface && !collision && !gloss && !cdf;
    bool saturated = collision && !strcmp(argv[2], "saturated");
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_2};
    VkInstanceCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    VkInstance instance;
    CHECK(vkCreateInstance(&ii, NULL, &instance));
    VkPhysicalDevice gpu = VK_NULL_HANDLE, devices[16];
    uint32_t n = 16, family = 0;
    CHECK(vkEnumeratePhysicalDevices(instance, &n, devices));
    for (uint32_t j = 0; j < n && !gpu; j++) {
        VkPhysicalDeviceBufferDeviceAddressFeatures addr = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        VkPhysicalDeviceFeatures2 f = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &addr};
        vkGetPhysicalDeviceFeatures2(devices[j], &f);
        if (!addr.bufferDeviceAddress)
            continue;
        VkQueueFamilyProperties props[64];
        uint32_t count = 64;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[j], &count, props);
        for (uint32_t i = 0; i < count; i++)
            if (props[i].queueFlags & VK_QUEUE_COMPUTE_BIT) {
                family = i;
                gpu = devices[j];
                break;
            }
    }
    assert(gpu);
    float priority = .1f;
    VkDeviceQueueCreateInfo qi = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                  .queueFamilyIndex = family,
                                  .queueCount = 1,
                                  .pQueuePriorities = &priority};
    VkPhysicalDeviceBufferDeviceAddressFeatures addr = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES, .bufferDeviceAddress = VK_TRUE};
    VkDeviceCreateInfo di = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                             .pNext = &addr,
                             .queueCreateInfoCount = 1,
                             .pQueueCreateInfos = &qi};
    VkDevice dev;
    CHECK(vkCreateDevice(gpu, &di, NULL, &dev));
    VkQueue q;
    vkGetDeviceQueue(dev, family, 0, &q);
    VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                             .size = BYTES,
                             .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT};
    VkBuffer buffer;
    CHECK(vkCreateBuffer(dev, &bi, NULL, &buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev, buffer, &req);
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    uint32_t mt = 0, flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (; mt < mem.memoryTypeCount; mt++)
        if ((req.memoryTypeBits & (1u << mt)) && (mem.memoryTypes[mt].propertyFlags & flags) == flags)
            break;
    assert(mt < mem.memoryTypeCount);
    VkMemoryAllocateFlagsInfo af = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
                                    .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    VkMemoryAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                               .pNext = &af,
                               .allocationSize = req.size,
                               .memoryTypeIndex = mt};
    VkDeviceMemory memory;
    CHECK(vkAllocateMemory(dev, &ai, NULL, &memory));
    CHECK(vkBindBufferMemory(dev, buffer, memory, 0));
    void *base;
    CHECK(vkMapMemory(dev, memory, 0, BYTES, 0, &base));
    memset(base, 0, BYTES);
    VkBufferDeviceAddressInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buffer};
    VkDeviceAddress start = vkGetBufferDeviceAddress(dev, &info);
    Params pc = {
        .mesh = start, .index = start + 1024 * 1024, .history = start + 6 * 1024 * 1024, .first = 1, .capacity = FRAMES, .radius = 72.f};
    for (int i = 0; i < 4; i++)
        pc.relativeVP[i * 5] = 1;
    uint32_t *mesh = base, *index = mesh + 1024 * 1024 / 4;
    // No cascade submissions, even the shadow camera culled this caster.
    float pos[12] = {2, 0, 0, 0, 3, 0, 0, 0, 2, .5f, 0, 0};
    memcpy(mesh + 16, pos, sizeof pos);
    mesh[19] = 0x90102030;
    mesh[23] = 0xabcdefab;
    mesh[27] = 12345;
    index[0] = 42;
    index[1] = 1;
    index[3] = 0xff778899;
    if (glow || finish) {
        mesh[19] = 0xff102030;
        mesh[23] = mesh[27] = UINT32_MAX;
        if (glow) { index[2] = 0x80abc000; pc.eye[3]=2.f; }
        if (patches) {
            pc.eye[3]=6.f;
            uint32_t *cache=mesh+(pc.history-start)/4;
            cache[TABLE*12]=0x8103;
            if (persistent) {
                pc.eye[3]=14.f;
                cache[TABLE*12]|=65536;
                uint32_t *record=index+(TABLE+71682)*4;
                record[0]=1;
                record[4]=3;
                record[11]=0xc0000000u;
            }
        }
        if (finish) index[3] = 0x72778899;
    }
    if (gloss) {
        // The middle interval vanished when the prefix was rounded.
        float cumulative[3]={1024.f,1024.f,1024.f+0x1p-13f};
        for (int j=0;j<3;j++) {
            uint32_t *light=mesh+(1032+j)*4;
            light[2]=0x38000000u;
            memcpy(light+3,cumulative+j,4);
        }
        // The last 22-bit history slot is also the last sparse bucket.
        // Another slot hashes to it but must not see the owner's mask.
        uint32_t *record=mesh+(71682+3*65535)*4;
        record[0]=1u<<22;
        record[4]=1;
        record[11]=0x80000000u;
        for (int j=0;j<2;j++) {
            uint32_t *face=mesh+(1024+3*j)*4;
            face[7]=0xff123456u;
            face[11]=0xff400000u|((14400u-j)<<8);
        }
    }
    if (cdf) {
        index[3]=entries;
        if (grid) {
            // Exercise the first and last vertex, table and cell. Eye at zero.
            pc.history=0;
            pc.first=pc.capacity=0;
            for (int i=0;i<14336;i++) {
                index[4*(i+2)]=3*(i&1);
                index[4*(i+2)+1]=1;
            }
            for (int i=0;i<6;i++) {
                float step=fine?1.f:3.f;
                float edge=(fine?15.f:7.f)*step;
                float v[3]={i<3?-edge:edge,step,i<3?-edge:edge};
                memcpy(mesh+4*i,v,sizeof v);
            }
        } else if (!merge) pc.mesh=0;
        else {
            // Distinct faces followed by their retained copies. The odd-sized
            // case ends with one matching anchor but a different edge.
            for (unsigned i=0;i<(unsigned)entries;i++) {
                float tri[12];
                memcpy(tri,pos,sizeof tri);
                for (int j=0;j<3;j++)
                    tri[j*4+2]=(float)(i%pairs)*.125f+(i>=pairs?.001f:0.f);
                if (i==2*pairs) tri[4]+=.015f;
                memcpy(mesh+12*i,tri,sizeof tri);
                index[4*(i+2)]=3*i;
                index[4*(i+2)+1]=(i==pairs?2:1);
                mesh[12*i+7]=0x12340000u+i;
                mesh[12*i+11]=(i<pairs?0x400000u:0xa0800000u)|((unsigned)(i+1)<<8)|(i&255);
            }
        }
        for (int i=0;i<14336;i++) {
            // The first lane contains a bright sign. Each lamp in the next
            // lane is below half a ULP at the sign's cumulative weight.
            float weight=hdr ? (i==0 ? 1024.f : i>=112 && i<224 ? 0x1p-15f : 0.f) : i%23+1;
            memcpy(index+4*(i+2)+2,&weight,sizeof weight);
        }
    }
    if (surface) {
        struct { VkDeviceAddress index,history; float inv[16]; uint32_t flags,audit; VkDeviceAddress current; }
            cp = {pc.index,pc.history,{0},63,1,pc.mesh};
        uint32_t *cache=mesh+(pc.history-start)/4;
        for (int j=0;j<4;j++) cp.inv[j*5]=1;
        memcpy(&pc,&cp,sizeof cp);
        index[0]=42;
        index[1]=0;
        mesh[0]=mesh[1]=3;
        float face[]={-.75f,-.75f,.5f,0,.75f,-.75f,.5f,0,-.75f,.75f,.5f,0};
        for (int i=0;i<3;i++) {
            uint32_t *v=mesh+16+i*12;
            memcpy(v,face,sizeof face);
            v[3]=i==1 ? 0xfdffffffu : 0xffffffffu;
            v[7]=i==2 ? 0xfffffff0u : 0xffffffffu;
            v[11]=0xffffffffu;
            if (!i) memcpy(cache,v,sizeof face);
        }
    }
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    size_t size = ftell(f);
    rewind(f);
    uint32_t *code = malloc(size);
    assert(code);
    size_t got = fread(code, 1, size, f);
    assert(got == size);
    fclose(f);
    VkShaderModuleCreateInfo si = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = code};
    VkShaderModule shader;
    CHECK(vkCreateShaderModule(dev, &si, NULL, &shader));
    free(code);
    VkPushConstantRange range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc};
    VkPipelineLayoutCreateInfo li = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                     .pushConstantRangeCount = 1,
                                     .pPushConstantRanges = &range};
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(dev, &li, NULL, &layout));
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                                      .layout = layout,
                                      .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                                                .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                                                .module = shader,
                                                .pName = "main"}};
    VkPipeline pipe;
    CHECK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &pipe));
    VkCommandPoolCreateInfo poolinfo = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                        .queueFamilyIndex = family,
                                        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    VkCommandPool pool;
    CHECK(vkCreateCommandPool(dev, &poolinfo, NULL, &pool));
    VkCommandBufferAllocateInfo alloc = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1};
    VkCommandBuffer cmd;
    CHECK(vkAllocateCommandBuffers(dev, &alloc, &cmd));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
    VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                               .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                               .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT};
    // Briefly cross the frustum edge after a long turn. The first
    // visible miss suppresses drawing, but must preserve the cache for
    // a return offscreen. Sixteen consecutive visible misses retire it.
    const int phases[] = {0, 1, 2, 1, 2, 2, 3, 4, 5};
    for (int pass = 0; pass < (history && !hidden ? 9 : history ? 6 : surface ? 10 : 1); pass++) {
        int test = history && !hidden ? phases[pass] : pass;
        if (collision) {
            // A long camera sweep can leave deleted markers in every slot.
            // Make all inserting threads compete for the same reusable hole.
            if (saturated)
                for (int k = 0; k < TABLE; k++)
                    index[k * 4] = UINT32_MAX;
            // Evict the home slot. The displaced key must still be found.
            index[0] = UINT32_MAX;
            index[1] = 0;
            index[4] = 128;
            index[5] = 2;
        }
        if (surface && test) {
            uint32_t phase=(uint32_t)(test+1);
            memcpy((char *)&pc+84,&phase,sizeof phase);
            mesh[0]=0;
            if (test>=8) {
                // w' = x + 1/8, so the center is behind the camera.
                // Keep depth 0.5 across the visible part of the face.
                float inverse[16]={8,0,-32,-64, 0,8,0,0, 0,0,1,0, 0,0,3.5f,8};
                memcpy((char *)&pc+16,inverse,sizeof inverse);
            } else if (test>=5) {
                // Magnify the triangle so its center projects to NDC -2.5.
                // Pan fully away and return with the panel switched off.
                float scale=.1f, offset=test==6 ? 2.f : 0.f;
                memcpy((char *)&pc+16,&scale,sizeof scale);
                memcpy((char *)&pc+64,&offset,sizeof offset);
            }
        } else if (test == 1) {
            // A crosses 72 m, B remains 71.5 m from the eye.
            pc.eye[0] = 74.5f;
            pc.relativeVP[0] = .1f;
            pc.relativeVP[14] = 2; // inside XY, clipped by the near plane
        }
        if (!surface && test == 2) pc.eye[0]=0.f;
        if (!surface && test == 2)
            pc.relativeVP[14] = .3f; // back in view, possibly behind an occluder
        if (history && test == 3) {
            index[0] = 42;
            index[1] = 1;
            pc.eye[0] = 100;
            pc.radius = 128;
            pc.relativeVP[14] = 2;
        }
        if (history && test == 5) pc.eye[0] = 200; // leave even the wider region
        if (persistent && test == 1) index[TABLE*4+3]=14336; // no remaining proposals
        if (!grid) mesh[13] = 0;
        CHECK(vkBeginCommandBuffer(cmd, &begin));
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
        vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, &pc);
        int repeats = !test && history ? FRAMES : history && !hidden && pass == 5 ? 14 : 0;
        for (int step = 0; step <= repeats; step++) {
            vkCmdDispatch(cmd, (fine || overflow)?256:grid?64:1, 1, 1);
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1,
                                 &barrier, 0, NULL, 0, NULL);
        }
        barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0,
                             NULL, 0, NULL);
        barrier.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        CHECK(vkEndCommandBuffer(cmd));
        CHECK(vkQueueSubmit(q, 1, &submit, VK_NULL_HANDLE));
        CHECK(vkQueueWaitIdle(q));
        if (surface) {
            // Full patch, left half hidden, visible right half turns
            // off, fully occluded, finally visible and entirely off.
            bool emitting=test!=4 && test!=7 && test!=9;
            assert((index[2]!=0)==emitting);
            const uint32_t *saved = index+(TABLE+71682)*4;
            assert(saved[0]==(emitting ? 1u : 0u));
            if (test<4) {
                // Half white, half 0.5. Allow one quantization step
                // for log2/exp2 rounding at the exponent boundary.
                uint32_t channel=(index[2]>>8)&63u;
                assert(test==0 ? channel==63u : (channel==47u || channel==48u));
                assert(index[2]==((32u<<26)|(channel<<20)|(channel<<14)|(channel<<8)));
                assert(saved[4]==(test<2 ? 0x00030003u : 0x00010001u));
                assert(saved[11]==(test<2 ? 0xc000c000u : 0x80008000u));
            }
            assert(index[4*TABLE+3]==1);
            assert(mesh[19]>>24==254 && (mesh[23]&0xffffffu)!=0 && (mesh[23]>>24)==1);
            assert(mesh[27]>>24==0 && ((mesh[27]>>8)&16383u)==1 && (mesh[27]&0x800000u));
            assert(mesh[31]==0xfdffffffu && mesh[43]==0xffffffffu && mesh[47]==0xfffffff0u);
            float area;
            memcpy(&area,index+TABLE*4+9,sizeof area);
            assert(area==1.125f*8.f/256.f);
            assert(mesh[27]&0x400000u);
            const uint32_t *mask=index+(TABLE+43010)*4;
            assert(mask[0]==0x00030003 && mask[7]==0xc000c000);
            for (int j=1;j<7;j++) assert(mask[j]==0);
        } else if (grid) {
            assert(index[7]==(fine?0xc0000000u:0x80000000u));
            int side=fine?16:8;
            for (int tile=0;tile<side*side;tile++) {
                unsigned row=268290+tile*(fine?1024:14337);
                float norm;
                memcpy(&norm,index+4*row+2,4);
                double sum=0;
                float last=0;
                for (int i=0;i<entries;i++) {
                    int d=(i&1)?side-1:0;
                    double size=fine?2.:6.,dx=size*((tile%side)-d),dz=size*((tile/side)-d);
                    double w=(i%23+1)/((fine?1.75:16.)+dx*dx+dz*dz);
                    sum+=w;
                    uint32_t *record=index+4*(row+i+1);
                    float power,prefix;
                    memcpy(&power,record+2,4);
                    memcpy(&prefix,record+3,4);
                    assert(record[0]==3u*(i&1) && record[1]==1);
                    assert(fabs(w-power)<1e-6);
                    assert(prefix>=last && fabs(prefix-sum)<sum*1e-5);
                    last=prefix;
                }
                assert(fabs(norm-sum)<sum*1e-5);
            }
        } else if (hdr) {
            float total,last=0;
            memcpy(&total,index+6,4);
            assert(total==1024.f+112*0x1p-15f);
            for (int i=0;i<entries;i++) {
                float prefix,weight;
                memcpy(&prefix,index+4*(i+2)+3,4);
                memcpy(&weight,index+4*(i+2)+2,4);
                assert(prefix>=last && prefix<=total);
                if (weight==0.f) assert(prefix==last);
                last=prefix;
            }
            assert(last==total);
        } else if (cdf) {
            unsigned count=entries>14336 ? 14336 : (unsigned)entries;
            assert(index[5]==count);
            float sum=0.f,total;
            memcpy(&total,index+6,sizeof total);
            for (unsigned i=0;i<count;i++) {
                float actual;
                if (!merge || (i>0 && i<=pairs) || i>=2*pairs) sum+=i%23+1;
                if (merge && (i==0 || (i>pairs && i<2*pairs))) {
                    assert(index[4*(i+2)+2]==0);
                    unsigned winner=i ? i-pairs : pairs;
                    assert(mesh[12*i+7]==0x12340000u+winner);
                    unsigned mask=winner<pairs?0x400000u:0xa0800000u;
                    assert(mesh[12*i+11]==(mask|((winner+1)<<8)|(i&255)));
                }
                memcpy(&actual,index+4*(i+2)+3,sizeof actual);
                assert(actual==sum);
            }
            assert(total==sum);
            if (merge) assert(index[7]==pairs);
        } else if (gather) {
            float result[8][4];
            memcpy(result,base,sizeof result);
            float expected[8]={2,1,1,1,2,2,5,1};
            for (int i=0;i<8;i++) {
                assert(fabsf(result[i][0]-expected[i])<1e-5f);
                assert(fabsf(result[i][3]-1.f)<1e-5f);
            }
        } else if (guide) {
            // Octahedral seam, wrong depth, roughness, albedo, no match,
            // sky, full-resolution lookup, odd-sized final pixel.
            float result[8][4];
            memcpy(result,base,sizeof result);
            float expected[8]={1,2,2,2,0,0,9,9};
            for (int i=0;i<8;i++) assert(result[i][0]==expected[i]);
        } else if (temporal) {
            float result[23][4];
            memcpy(result,base,sizeof result);
            // A bright neighbor may widen the clamp only on the same
            // receiver. Test both moments and the legacy AO path.
            for (int i=0;i<23;i++) {
                float value=result[i][0];
                assert(isfinite(value) && value>=.25f);
                if (i==17) assert(value<.27f && result[i][3]<.001f);
                else if (i>=18) assert(value>.95f && result[i][3]>.9f);
                else if (i==14 || i==16) assert(value>.5f);
                else if (i==0 || i==7 || i==12) assert(fabsf(value-.85f)<1e-5f);
                else if (i==4 || i==6 || (i>=8 && i<=10)) assert(value==.25f);
                else assert(value<.27f);
                if (i==5) assert(result[i][3]<.001f);
            }
        } else if (shadow) {
            float result[10][4];
            memcpy(result,base,sizeof result);
            // Reprojection with full or half valid coverage. Reject reset,
            // depth mismatch, normal mismatch, no local range, or offscreen.
            // Lanes 8 and 9 cross the fold in the history and in the clip box.
            for (int i=0;i<10;i++) {
                float expected=.25f+(i==0||i>=8?.86f:i==6?.43f:0.f)*.25f;
                assert(fabsf(result[i][0]-expected)<1e-5f);
                assert(result[i][3]==(i==7?0.f:.5f));
            }
        } else if (gloss) {
            // White furnace at alpha=1, F0=1 and N.V = 1 or 1/4.
            // Integral from 0 to 1 of x/(x + N.V). Last channel is a mirror.
            float result[512][4];
            memcpy(result, base, sizeof result);
            double moments[4]={0};
            for (int i=384;i<512;i++)
                for (int j=0;j<4;j++) moments[j]+=result[i][j]/128.;
            assert(hypot(moments[0],moments[1])<.02);
            assert(fabs(moments[2]-.5)<.005);
            assert(fabs(moments[3]-.25)<.005);
            printf("Diffuse phase coherence %.5f, radial mean %.5f, joint mean %.5f\n",
                   hypot(moments[0],moments[1]),moments[2],moments[3]);
            // A zero estimate and an occluded value of five leave
            // (0 + 1 + 2 + 0)/4 after the single visibility test.
            double estimate=0;
            for (int i=256;i<384;i++) estimate+=result[i][0]/128.;
            assert(estimate>.74 && estimate<.76);
            double split=0.;
            for (int i=256;i<384;i++) {
                assert(result[i][1]<1.e-5f);
                assert(result[i][3]<1.e-5f); // window PDF and MIS partition
                split+=result[i][2]/128.;
            }
            assert(split>.999 && split<1.001);
            double irradiance=0;
            for (int i=128;i<256;i++) {
                irradiance+=result[i][0]/128.;
                assert(result[i][1]<1e-5f);
                assert(result[i][2]<1e-5f && result[i][3]<1e-5f);
            }
            assert(irradiance>.999 && irradiance<1.001);
            double reference[] = {0.30685281944, 0.59764052189, 1.0, .5};
            for (int j = 0; j < 4; j++) {
                double mean = 0;
                for (int i = 0; i < 128; i++) {
                    assert(result[i][j] >= 0 && result[i][j] <= (j==3 ? 2. : 1.00001));
                    mean += result[i][j] / 128.;
                }
                assert(mean > reference[j] - .001 && mean < reference[j] + .001);
            }
        } else if (collision) {
            assert(index[0] == 256 && index[1] == 8);
            assert(index[4] == 128 && index[5] == 7);
            for (int k = 2; k < TABLE; k++)
                assert(index[4 * k] != 128 && index[4 * k] != 256);
            assert(index[4 * TABLE] == 1);
            // 32 simultaneous insertions sharing a home slot, once each.
            for (unsigned j = 1; j <= 32; j++) {
                unsigned matches = 0;
                for (int k = 0; k < TABLE; k++)
                    if (index[4 * k] == j * 128 + 64 && index[4 * k + 1] == j)
                        matches++;
                assert(matches == 1);
            }
        } else if (!test) {
            assert(mesh[13] == FRAMES && index[TABLE * 4 + 1] == FRAMES);
            if (glow) {
                assert(index[TABLE * 4 + 3] == FRAMES + 1);
                assert(mesh[19]==0xfe102030 && mesh[23]==(patches ? 0x0380abc0u : 0x80abc0u));
                assert(mesh[27]==(persistent ? 0x814001ffu : patches ? 0x810001ffu : 511u));
                float area, power;
                memcpy(&area,index+TABLE*4+9,sizeof area);
                memcpy(&power,index+TABLE*4+10,sizeof power);
                assert(index[TABLE*4+8]==0 && area==(persistent ? .25f/64.f : patches ? .0625f : .25f) && power>0.f);
                const uint32_t *record=index+(TABLE+14338)*4;
                float sample[7];
                memcpy(sample,record,sizeof sample);
                assert(sample[0]>2.333f && sample[0]<2.334f && sample[1]>.166f && sample[1]<.167f);
                assert(sample[2]==0.f && sample[3]==area && sample[6]==power);
                assert(sample[4]>1.666f && sample[4]<1.667f && sample[5]>.416f && sample[5]<.417f);
                assert(record[7]==0xff778899u);
                if (persistent) {
                    const uint32_t *mask=index+(TABLE+43010+FRAMES*2)*4;
                    assert(mask[0]==3 && mask[7]==0xc0000000u);
                }
                assert(index[2] == 0x80abc0ff);
            }
            if (finish) {
                assert(index[TABLE * 4 + 3] == 0);
                assert(mesh[19] == 0xfe102030 && mesh[23] == 0 && mesh[27] == 0x72);
                assert(index[2] == 255);
            }
            uint32_t material = (glow || finish) ? 0xfe778899u : 0x90778899u;
            for (int i = 1; i <= FRAMES; i++)
                for (int j = 0; j < 12; j++)
                    assert(mesh[16 + i * 12 + j] == (j == 3 ? material :
                        (glow && j == 11) ? (((i+1u)<<8)|255u|(persistent ? 0x81400000u : patches ? 0x81000000u : 0u)) : mesh[16+j]));
        } else if (test == 2 && !hidden && pass != 5) {
            assert(mesh[13] == 0 && index[0] == 42 && (index[2] & 255) == 1);
            if (glow) assert(index[2] == 0x80abc001);
            if (persistent) assert(index[(TABLE+71682)*4] == 1);
        } else if (test == 3) {
            assert(mesh[13] == 0 && index[0] == 42 && index[1] == 0);
        } else if (test == 1 || test == 4 || (test == 2 && hidden)) {
            assert(mesh[13] == 1 && index[0] == 42);
            if (test == 2) assert(index[TABLE * 4 + 4] == 1);
            if (persistent && test == 1) {
                assert(index[TABLE*4+3]==14337);
                assert(mesh[31]==0xfe778899u && mesh[35]==0x80abc0u);
                assert(mesh[39]==(0x400000u|(14337u<<8)|255u));
            }
        } else
            assert(mesh[13] == 0 && index[0] == UINT32_MAX);
    }
    if (persistent) assert(index[(TABLE+71682)*4]==0);
    vkDestroyCommandPool(dev, pool, NULL);
    vkDestroyPipeline(dev, pipe, NULL);
    vkDestroyPipelineLayout(dev, layout, NULL);
    vkDestroyShaderModule(dev, shader, NULL);
    vkUnmapMemory(dev, memory);
    vkDestroyBuffer(dev, buffer, NULL);
    vkFreeMemory(dev, memory, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(instance, NULL);
    if (surface)
        puts("GPU partial pane verified with an occluded center, cutout and proxy");
    else if (glow)
        puts("GPU emission, finish and albedo preserved through offscreen retention");
    else if (hidden)
        puts("GPU retained a previously visible triangle behind foreground depth");
    else if (finish)
        puts("GPU non-emissive material kept opaque through offscreen retention");
    else if (cdf)
        printf("GPU emitter distribution verified for %d sources\n", entries);
    else if (gather)
        puts("GPU material-aware reflection weights and independent diffuse weights verified");
    else if (guide)
        puts("GPU reflection hit guides verified across seams, material edges and odd extents");
    else if (temporal)
        puts("GPU indirect history and spatial filtering verified across geometry and finish edges");
    else if (shadow)
        puts("GPU shadow reprojection, reset, disocclusion and clipping verified");
    else if (gloss)
        puts("GPU GGX white furnace, sphere irradiance, water Fresnel, light occlusion, overlapping windows and emitter MIS verified");
    else if (collision)
        puts("GPU displaced key, slot reuse and concurrent collisions verified");
    else
        puts("GPU history verified through 2048 missed submissions, view return and distance eviction");
    return 0;
}
