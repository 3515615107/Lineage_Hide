plugins {
    id("com.android.application")
}

android {
    namespace = "com.lineage_hide.module"
    compileSdk = 36
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "com.lineage_hide.module.stub"
        minSdk = 26
        targetSdk = 36
        versionCode = 1
        versionName = "1.0.0"

        externalNativeBuild {
            cmake {
                cppFlags += listOf("-std=c++20", "-Wall", "-Wextra", "-fvisibility=hidden")
                arguments += listOf("-DANDROID_STL=c++_static")
                abiFilters += listOf("arm64-v8a", "armeabi-v7a")
            }
        }
    }

    sourceSets {
        getByName("main") {
            manifest.srcFile("zygisk/main/AndroidManifest.xml")
            // package.sh takes classes.dex out of the APK.
            java.srcDir("zygisk/main/java")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("zygisk/main/cpp/CMakeLists.txt")
        }
    }
}
