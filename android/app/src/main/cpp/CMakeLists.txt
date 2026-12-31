# libmain.so: PokeV-Recomp native runtime shared library for Android arm64-v8a.
# Uses volk (VK_NO_PROTOTYPES), SDL3, shaderc, FFmpeg (LGPL), static libopus,
# libadrenotools (BSD-2), and ImGui. All outputs aligned to 16 KB pages (Android 15+).
# Desktop-only GPU/updater modules (DLAA, XeSS, FSR2, FSR3 FrameGen, updater, win_zip)
# are excluded cleanly (android_stubs.c provides no-op entry points).
cmake_minimum_required(VERSION 3.22)
project(pokevrecomp C CXX)

get_filename_component(R ${CMAKE_CURRENT_SOURCE_DIR}/../../../../.. ABSOLUTE)
set(DEPS ${R}/android/deps/out)
if(NOT EXISTS ${DEPS}/lib/libSDL3.so)
    message(FATAL_ERROR "Missing Android deps: run android/deps/build_deps.sh first")
endif()

# Compute TRANSLATOR_ID (same formula as Makefile)
function(pokev_id out len)
    set(t "")
    foreach(f ${ARGN})
        if(EXISTS ${R}/${f})
            file(READ ${R}/${f} c)
            string(APPEND t "${c}")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${R}/${f})
        else()
            string(APPEND t "${f}")
        endif()
    endforeach()
    string(SHA256 h "${t}")
    string(SUBSTRING ${h} 0 ${len} h)
    set(${out} ${h} PARENT_SCOPE)
endfunction()
pokev_id(TRANSLATOR_ID 12 runtime/nvn/maxwell/translate.c runtime/nvn/maxwell/shader.h)

# Embed SMAA.hlsl and shader_variants.txt as C strings
function(pokev_c_string in out)
    file(READ ${in} t)
    string(REPLACE "\r" "" t "${t}")
    string(REPLACE "\\" "\\\\" t "${t}")
    string(REPLACE "\"" "\\\"" t "${t}")
    string(REGEX REPLACE "\n$" "" t "${t}")
    string(REPLACE "\n" "\\n\"\n\"" t "${t}")
    file(WRITE ${out} "\"${t}\\n\"\n${ARGN}")
endfunction()
set(INC ${CMAKE_BINARY_DIR}/inc)
file(MAKE_DIRECTORY ${INC})
pokev_c_string(${R}/third_party/smaa/SMAA.hlsl ${INC}/smaa_hlsl.inc)
pokev_c_string(${R}/runtime/nvn/shader_variants.txt ${INC}/shader_variants.inc "\"\"\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${R}/third_party/smaa/SMAA.hlsl ${R}/runtime/nvn/shader_variants.txt)

add_library(SDL3 SHARED IMPORTED)
set_target_properties(SDL3 PROPERTIES IMPORTED_LOCATION ${DEPS}/lib/libSDL3.so)
add_library(shaderc_shared SHARED IMPORTED)
set_target_properties(shaderc_shared PROPERTIES IMPORTED_LOCATION ${DEPS}/lib/libshaderc_shared.so)
add_library(opus STATIC IMPORTED)
set_target_properties(opus PROPERTIES IMPORTED_LOCATION ${DEPS}/lib/libopus.a)
foreach(lib avcodec avformat avutil swscale)
    add_library(${lib} SHARED IMPORTED)
    set_target_properties(${lib} PROPERTIES IMPORTED_LOCATION ${DEPS}/lib/lib${lib}.so)
endforeach()

# libadrenotools (BSD-2) for optional custom Turnip driver loading on Adreno GPUs
add_subdirectory(${DEPS}/adrenotools ${CMAKE_BINARY_DIR}/adrenotools)

file(GLOB RT_SRC
    ${R}/runtime/*.c
    ${R}/runtime/*.cpp
    ${R}/runtime/hle/*.c
    ${R}/runtime/services/*.c
    ${R}/runtime/nvn/*.c
    ${R}/runtime/nvn/maxwell/*.c
)
file(GLOB VK_SRC ${R}/runtime/nvn/vulkan/*.c ${R}/runtime/nvn/vulkan/*.cpp)
# Exclude desktop-only FSR2/FSR3 FrameGen/XeSS sources (stubbed in android_stubs.c)
list(REMOVE_ITEM VK_SRC
    ${R}/runtime/nvn/vulkan/framegen.cpp
    ${R}/runtime/nvn/vulkan/fsr2.cpp
    ${R}/runtime/nvn/vulkan/fsr2_shaders.cpp
    ${R}/runtime/nvn/vulkan/xess.cpp
)

file(GLOB UI_MM ${R}/runtime/ui/*.mm ${R}/runtime/ui/launcher/infra/*.mm)
file(GLOB UI_CPP ${R}/runtime/ui/*.cpp ${R}/runtime/ui/design/*.cpp ${R}/runtime/ui/launcher/*/*.cpp)
file(GLOB COOP_SRC ${R}/third_party/pokopia-coop/*.c)

set(IMGUI ${R}/third_party/imgui)
set(IMGUI_SRC
    ${IMGUI}/imgui.cpp
    ${IMGUI}/imgui_draw.cpp
    ${IMGUI}/imgui_tables.cpp
    ${IMGUI}/imgui_widgets.cpp
    ${IMGUI}/backends/imgui_impl_sdl3.cpp
    ${IMGUI}/backends/imgui_impl_vulkan.cpp
)

add_library(main SHARED
    ${RT_SRC}
    ${R}/runtime/platform/linux.c
    ${R}/runtime/platform/android.c
    ${VK_SRC}
    ${UI_MM}
    ${UI_CPP}
    ${COOP_SRC}
    ${IMGUI_SRC}
    ${DEPS}/volk/volk.c
)

set_source_files_properties(${UI_MM} PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xc++")
set_source_files_properties(${COOP_SRC} PROPERTIES COMPILE_DEFINITIONS "_GNU_SOURCE" COMPILE_OPTIONS "-std=c11;-Wno-format-truncation")
set_source_files_properties(${R}/runtime/nvn/shader_prep.c PROPERTIES COMPILE_DEFINITIONS "SHADER_TRANSLATOR_ID=\"${TRANSLATOR_ID}\"")
set_source_files_properties(${R}/runtime/nvn/maxwell/translate.c PROPERTIES COMPILE_DEFINITIONS "SHADER_TRANSLATOR_ID=\"${TRANSLATOR_ID}\"")
set_source_files_properties(${R}/runtime/gamelib.c PROPERTIES COMPILE_DEFINITIONS "GAMELIB_ID=\"android-dev\"")
set_source_files_properties(${R}/runtime/gamebuild.c PROPERTIES COMPILE_DEFINITIONS "GAMELIB_ID=\"android-dev\"")
set_source_files_properties(${R}/runtime/ui/launcher.mm PROPERTIES COMPILE_DEFINITIONS "GAMELIB_ID=\"android-dev\"")

target_include_directories(main PRIVATE
    ${R}/runtime
    ${R}/runtime/nvn
    ${IMGUI}
    ${IMGUI}/backends
    ${DEPS}/include
    ${DEPS}/volk
    ${INC}
    ${R}/third_party/smaa/Textures
)

target_compile_definitions(main PRIVATE
    VK_USE_PLATFORM_ANDROID_KHR
    VK_NO_PROTOTYPES
    IMGUI_IMPL_VULKAN_USE_VOLK
    VMA_STATIC_VULKAN_FUNCTIONS=0
    VMA_DYNAMIC_VULKAN_FUNCTIONS=1
)

target_compile_options(main PRIVATE
    -O3 -g -DNDEBUG -fno-strict-aliasing -fno-plt -march=armv8.2-a -Wall -Wno-unused-function -Wno-format
    $<$<COMPILE_LANGUAGE:CXX>:-std=c++17>
)

target_link_libraries(main PRIVATE
    SDL3 shaderc_shared avcodec avformat avutil swscale opus adrenotools
    android log dl m
)
# -z nostart-stop-gc preserves __start_hle_impls / __start_resets / __start_ipc linker sections.
target_link_options(main PRIVATE -Wl,-z,nostart-stop-gc -Wl,-z,max-page-size=16384 -Wl,-Bsymbolic-functions)
