# FidelityFX SDK 1.1.4 (MIT)

Vulkan optical flow and frame interpolation from [AMD](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/v1.1.4),
via [Savage Wind](https://github.com/Revivedx/SavageWindRecomp/tree/3d278a69af4bdbffe62b23a0a39aa60f25a0b08f/third_party/FidelityFX).
Includes its portability and alignment changes, shader builder, SPIR-V tables and adapted framegen.cpp/h wrapper.
Both MIT notices are included here. The application owns the swapchain. FSR 2 remains a separate SDK.
Rebuild the embedded shaders with glslangValidator on PATH using
`python3 tools/ffx_shaders.py third_party/FidelityFX/sdk third_party/FidelityFX/spirv/ffx_shaders_vk.h`.
