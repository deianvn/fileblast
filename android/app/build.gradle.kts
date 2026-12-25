plugins {
    id("com.android.application") version "9.3.1"
}

val kit2dAndroidJava = rootProject.file("../.deps/kit2d-android/java")
val kit2dProguard = rootProject.file("../.deps/kit2d-android/kit2d-events.pro")

android {
    namespace = "com.fileblast.app"
    compileSdk = 36
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "com.fileblast.app"
        minSdk = 24
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"

        ndk {
            abiFilters += setOf("arm64-v8a", "armeabi-v7a")
        }

        externalNativeBuild {
            cmake {
                targets += "fileblast"
                arguments += listOf(
                    "-DANDROID_STL=c++_static",
                    "-DFILEBLAST_BUILD_TESTS=OFF",
                    "-DKITFS_ENABLE_CURL=ON",
                    "-DKITFS_FETCH_CURL=ON"
                )
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = rootProject.file("../CMakeLists.txt")
            version = "4.1.2+"
        }
    }

    sourceSets.named("main") {
        java.directories.add(kit2dAndroidJava.path)
        assets.directories.add(rootProject.file("../../kitfs/assets").path)
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            if (kit2dProguard.exists()) {
                proguardFiles(
                    getDefaultProguardFile("proguard-android-optimize.txt"),
                    kit2dProguard
                )
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
