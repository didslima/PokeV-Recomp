// PokeV-Recomp Android ARM64 application build.
// Builds libmain.so via CMake (src/main/cpp/CMakeLists.txt) and packages pinned prebuilt
// arm64-v8a libraries from android/deps/out (built by android/deps/build_deps.sh).
// Adapted from peiikai/LASRecomp (MIT).
plugins {
    id("com.android.application")
}

val repo: File = rootDir.resolve("..").canonicalFile
val deps: File = repo.resolve("android/deps/out")
val gen = layout.buildDirectory.dir("generated/pokevrecomp")

android {
    namespace = "com.pokevrecomp"
    compileSdk = 36
    ndkVersion = System.getenv("ANDROID_NDK_VERSION") ?: "29.0.14206865"

    defaultConfig {
        applicationId = "com.pokevrecomp.android"
        minSdk = 30
        targetSdk = 36
        // Monotonic versionCode for updates / RecompLauncher (override via CI env var)
        versionCode = System.getenv("LARECOMP_VERSION_CODE")?.toInt() ?: 1
        versionName = System.getenv("LARECOMP_VERSION_NAME") ?: "0.1.0-android-dev"
        ndk {
            abiFilters += "arm64-v8a"
        }
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_static")
            }
        }
    }

    // Release signing via environment variables only (never commit keystores or passwords).
    signingConfigs {
        System.getenv("LARECOMP_KEYSTORE")?.let { ks ->
            create("release") {
                storeFile = file(ks)
                storePassword = System.getenv("LARECOMP_KEYSTORE_PASSWORD")
                keyAlias = System.getenv("LARECOMP_KEY_ALIAS") ?: "pokevrecomp"
                keyPassword = System.getenv("LARECOMP_KEYSTORE_PASSWORD")
            }
        }
    }
    buildTypes {
        getByName("release") {
            signingConfig = signingConfigs.findByName("release")
            isMinifyEnabled = false
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = System.getenv("ANDROID_CMAKE_VERSION") ?: "3.30.4"
        }
    }

    sourceSets {
        getByName("main") {
            java.srcDirs("src/main/java", deps.resolve("java"))
            jniLibs.srcDirs(gen.get().asFile.resolve("jniLibs"))
            assets.srcDirs(gen.get().asFile.resolve("assets"))
        }
    }

    packaging {
        jniLibs {
            // Legacy extraction into nativeLibraryDir enables exec'ing helper libs & adrenotools hooks.
            useLegacyPackaging = true
            pickFirsts += listOf("**/libSDL3.so", "**/libshaderc_shared.so")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

val preparePokeVAssets by tasks.registering {
    val libs = listOf(
        "libSDL3.so", "libshaderc_shared.so",
        "libavcodec.so", "libavformat.so", "libavutil.so", "libswscale.so"
    ).map { deps.resolve("lib/$it") }
    val notices = repo.resolve("LICENSE")
    inputs.files(libs, notices)
    outputs.dir(gen)
    doLast {
        val out = gen.get().asFile
        val jni = out.resolve("jniLibs/arm64-v8a")
        val res = out.resolve("assets/res")
        jni.mkdirs()
        res.mkdirs()
        for (lib in libs) {
            if (!lib.exists()) error("Missing dependency library: $lib (run android/deps/build_deps.sh)")
            lib.copyTo(jni.resolve(lib.name), overwrite = true)
        }
        // Copy bundled fonts if present in repo
        val fontPairs = listOf(
            "DejaVuSans.ttf" to "third_party/fonts/DejaVu/DejaVuSans.ttf",
            "DejaVuSans-Bold.ttf" to "third_party/fonts/DejaVu/DejaVuSans-Bold.ttf",
            "Baloo2-SemiBold.ttf" to "third_party/fonts/Baloo2/Baloo2-SemiBold.ttf",
            "BIZUDPGothic-Regular.ttf" to "third_party/fonts/BIZUDPGothic/BIZUDPGothic-Regular.ttf"
        )
        for ((name, rel) in fontPairs) {
            val f = repo.resolve(rel)
            if (f.exists()) f.copyTo(res.resolve(name), overwrite = true)
        }
        val icon = repo.resolve("docs/icon/icon_1024.png")
        if (icon.exists()) icon.copyTo(res.resolve("icon.png"), overwrite = true)
        notices.copyTo(res.resolve("LICENSE"), overwrite = true)
    }
}

tasks.named("preBuild") { dependsOn(preparePokeVAssets) }
