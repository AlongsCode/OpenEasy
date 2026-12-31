pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}

rootProject.name = "OpenEasyMobileRT"
include(":core")
include(":ui")
include(":stdlib")
include(":demo-app")
include(":generated-app")
include(":posturelab-easy")
