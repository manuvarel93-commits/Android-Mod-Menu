#include <list>
#include <vector>
#include <cstring>
#include <pthread.h>
#include <thread>
#include <cstring>
#include <jni.h>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <dlfcn.h>
#include <sys/mman.h>
#include "Includes/Logger.h"
#include "Includes/obfuscate.h"
#include "Includes/Utils.hpp"
#include "Menu/Menu.hpp"
#include "Menu/Jni.hpp"

// Variabel kontrol fitur
int currentGoldInput = 2000;
bool triggerAddGold = false;
bool freezeMaxGold = false;
std::vector<uintptr_t> foundAddresses;

// Pemindai memori internal (berjalan di dalam proses game, tanpa root)
void ScanMemoryInt32(int targetValue) {
    foundAddresses.clear();
    FILE *fp = fopen("/proc/self/maps", "r");
    if (!fp) return;

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        uintptr_t start, end;
        char perms[5];
        if (sscanf(line, "%lx-%lx %4s", &start, &end, perms) == 3) {
            if (perms[0] == 'r' && perms[1] == 'w' && strstr(line, "[anon:") != nullptr) {
                for (uintptr_t addr = start; addr <= end - sizeof(int); addr += 4) {
                    if (*(int *)addr == targetValue) {
                        foundAddresses.push_back(addr);
                    }
                }
            }
        }
    }
    fclose(fp);
}

void RefineMemoryInt32(int newValue) {
    std::vector<uintptr_t> refined;
    for (uintptr_t addr : foundAddresses) {
        if (*(int *)addr == newValue) {
            refined.push_back(addr);
        }
    }
    foundAddresses = refined;
}

void *hack_thread(void *) {
    while (true) {
        if (freezeMaxGold && !foundAddresses.empty()) {
            for (uintptr_t addr : foundAddresses) {
                *(int *)addr = 999999;
            }
        }
        usleep(200000); // Cek tiap 0.2 detik
    }
    return nullptr;
}

jobjectArray GetFeatureList(JNIEnv *env, jobject context) {
    jobjectArray ret;
    const char *features[] = {
        OBFUSCATE("Category_Cheat Emas Stronghold"),
        OBFUSCATE("InputValue_1_Masukkan Angka Emas Saat Ini"),
        OBFUSCATE("Button_2_1. Scan Awal Emas"),
        OBFUSCATE("Button_3_2. Saring Ulang (Setelah Belanja)"),
        OBFUSCATE("Button_4_3. Ubah Emas Jadi 999.999"),
        OBFUSCATE("Toggle_5_Kunci Emas 999.999 (Anti Berkurang)")
    };

    int Total_Feature = (sizeof features / sizeof features[0]);
    ret = (jobjectArray) env->NewObjectArray(Total_Feature, env->FindClass(OBFUSCATE("java/lang/String")), env->NewStringUTF(""));
    for (int i = 0; i < Total_Feature; i++)
        env->SetObjectArrayElement(ret, i, env->NewStringUTF(features[i]));
    return (ret);
}

void Changes(JNIEnv *env, jclass clazz, jobject obj, jint featNum, jstring featName, jint value, jboolean boolean, jstring str) {
    switch (featNum) {
        case 1:
            currentGoldInput = value;
            break;
        case 2:
            ScanMemoryInt32(currentGoldInput);
            break;
        case 3:
            RefineMemoryInt32(currentGoldInput);
            break;
        case 4:
            for (uintptr_t addr : foundAddresses) {
                *(int *)addr = 999999;
            }
            break;
        case 5:
            freezeMaxGold = boolean;
            break;
    }
}
int RegisterPreferences(JNIEnv *env) {
    JNINativeMethod methods[] = {
            {OBFUSCATE("Changes"), OBFUSCATE("(Landroid/content/Context;ILjava/lang/String;IZLjava/lang/String;)V"), reinterpret_cast<void *>(Changes)},
    };
    jclass clazz = env->FindClass(OBFUSCATE("com/android/support/Preferences"));
    if (!clazz)
        return JNI_ERR;
    if (env->RegisterNatives(clazz, methods, sizeof(methods) / sizeof(methods[0])) != 0)
        return JNI_ERR;
    return JNI_OK;
}

__attribute__((constructor))
void lib_main() {
    pthread_t ptid;
    pthread_create(&ptid, nullptr, hack_thread, nullptr);
}
