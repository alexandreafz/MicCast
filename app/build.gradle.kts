import java.util.Properties

plugins {
    id("com.android.application")
}

android {
    namespace = "com.alexandre.miccast"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.alexandre.miccast"
        minSdk = 29
        targetSdk = 35
        versionCode = 11
        versionName = "1.8.2"
    }

    signingConfigs {
        // Chave própria em keystore/ (fora do git). Perder a chave impede atualizar o app.
        val ks = rootProject.file("keystore/miccast.jks")
        val props = rootProject.file("keystore/keystore.properties")
        if (ks.exists() && props.exists()) {
            val p = Properties().apply { props.inputStream().use { load(it) } }
            create("release") {
                storeFile = ks
                storePassword = p.getProperty("storePassword")
                keyAlias = p.getProperty("keyAlias")
                keyPassword = p.getProperty("storePassword")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfigs.findByName("release")?.let { signingConfig = it }
        }
    }

    lint {
        checkReleaseBuilds = false
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
