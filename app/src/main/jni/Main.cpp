#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <mutex>
#include <atomic>

static std::mutex g_addrMutex;
static std::vector<uintptr_t> g_foundAddresses;
static std::atomic<int> g_currentGoldInput(0);
static std::atomic<bool> g_freezeMaxGold(false);

static constexpr size_t MAX_SCAN_RESULTS = 200000;
static constexpr size_t SAFE_WRITE_LIMIT = 50;
static constexpr int TARGET_GOLD = 999999;

static bool IsSafeRegion(const std::string &perms, const std::string &path, uintptr_t start, uintptr_t end) {
    if (perms.size() < 4 || perms[0] != 'r' || perms[1] != 'w' || perms[3] != 'p') {
        return false;
    }
    if (end <= start) {
        return false;
    }
    size_t regionSize = end - start;
    if (regionSize < 4096 || regionSize > 512ULL * 1024ULL * 1024ULL) {
        return false;
    }
    if (path.empty()) {
        return true;
    }
    if (path.find("stronghold") != std::string::npos) {
        return true;
    }
    if (path.find("[anon:") == 0) {
        if (path.find("dalvik") != std::string::npos ||
            path.find("kgsl") != std::string::npos ||
            path.find("dmabuf") != std::string::npos ||
            path.find("stack") != std::string::npos) {
            return false;
        }
        return true;
    }
    return false;
}

static void ScanMemoryInt32(int targetValue) {
    std::vector<uintptr_t> results;
    std::ifstream maps("/proc/self/maps");
    if (!maps.is_open()) {
        return;
    }

    int fds[2];
    if (pipe(fds) != 0) {
        return;
    }

    std::string line;
    const size_t pageSize = 4096;
    char drainBuf[4];

    while (std::getline(maps, line) && results.size() < MAX_SCAN_RESULTS) {
        std::istringstream iss(line);
        std::string range, perms, offset, dev, inode, path;
        if (!(iss >> range >> perms >> offset >> dev >> inode)) {
            continue;
        }
        std::getline(iss, path);
        size_t firstChar = path.find_first_not_of(" \t");
        if (firstChar != std::string::npos) {
            path = path.substr(firstChar);
        } else {
            path.clear();
        }

        size_t dash = range.find('-');
        if (dash == std::string::npos) {
            continue;
        }

        uintptr_t start = static_cast<uintptr_t>(std::strtoull(range.substr(0, dash).c_str(), nullptr, 16));
        uintptr_t end = static_cast<uintptr_t>(std::strtoull(range.substr(dash + 1).c_str(), nullptr, 16));

        if (!IsSafeRegion(perms, path, start, end)) {
            continue;
        }

        for (uintptr_t page = start; page < end && results.size() < MAX_SCAN_RESULTS; page += pageSize) {
            size_t chunk = (end - page < pageSize) ? (end - page) : pageSize;
            if (write(fds[1], reinterpret_cast<const void *>(page), 4) != 4) {
                continue;
            }
            (void)read(fds[0], drainBuf, 4);

            const int32_t *ptr = reinterpret_cast<const int32_t *>(page);
            size_t count = chunk / sizeof(int32_t);
            for (size_t i = 0; i < count; ++i) {
                if (ptr[i] == targetValue) {
                    results.push_back(page + i * sizeof(int32_t));
                    if (results.size() >= MAX_SCAN_RESULTS) {
                        break;
                    }
                }
            }
        }
    }

    close(fds[0]);
    close(fds[1]);

    std::lock_guard<std::mutex> lock(g_addrMutex);
    g_foundAddresses.swap(results);
}

static void RefineMemoryInt32(int targetValue) {
    std::lock_guard<std::mutex> lock(g_addrMutex);
    if (g_foundAddresses.empty()) {
        return;
    }

    int fds[2];
    if (pipe(fds) != 0) {
        return;
    }
    char drainBuf[4];

    std::vector<uintptr_t> refined;
    refined.reserve(g_foundAddresses.size());
    for (uintptr_t addr : g_foundAddresses) {
        if (write(fds[1], reinterpret_cast<const void *>(addr), 4) != 4) {
            continue;
        }
        (void)read(fds[0], drainBuf, 4);
        if (*reinterpret_cast<const int32_t *>(addr) == targetValue) {
            refined.push_back(addr);
        }
    }

    close(fds[0]);
    close(fds[1]);
    g_foundAddresses.swap(refined);
}

static void ApplyGold(int newGold) {
    std::lock_guard<std::mutex> lock(g_addrMutex);
    if (g_foundAddresses.empty() || g_foundAddresses.size() > SAFE_WRITE_LIMIT) {
        return;
    }

    int fds[2];
    if (pipe(fds) != 0) {
        return;
    }
    char drainBuf[4];

    for (uintptr_t addr : g_foundAddresses) {
        if (write(fds[1], reinterpret_cast<const void *>(addr), 4) != 4) {
            continue;
        }
        (void)read(fds[0], drainBuf, 4);
        *reinterpret_cast<int32_t *>(addr) = newGold;
    }

    close(fds[0]);
    close(fds[1]);
}

static void *hack_thread(void *) {
    while (true) {
        if (g_freezeMaxGold.load()) {
            ApplyGold(TARGET_GOLD);
        }
        usleep(500000);
    }
    return nullptr;
}

jobjectArray GetFeatureList(JNIEnv *env, jobject context) {
    (void)context;
    const char *features[] = {
        "Category_Cheat Emas Stronghold",
        "InputValue_1_Masukkan Angka Emas Saat Ini",
        "Button_2_1. Scan Awal Emas",
        "Button_3_2. Saring Ulang (Setelah Belanja)",
        "Button_4_3. Ubah Emas Jadi 999.999",
        "Toggle_5_Kunci Emas 999.999 (Anti Berkurang)"
    };

    int totalFeature = static_cast<int>(sizeof(features) / sizeof(features[0]));
    jclass strClass = env->FindClass("java/lang/String");
    if (!strClass) {
        return nullptr;
    }
    jobjectArray ret = env->NewObjectArray(totalFeature, strClass, env->NewStringUTF(""));
    for (int i = 0; i < totalFeature; i++) {
        env->SetObjectArrayElement(ret, i, env->NewStringUTF(features[i]));
    }
    return ret;
}

static void HandleChanges(jint featNum, jint value, jlong Lvalue, jboolean boolean) {
    switch (featNum) {
        case 1: {
            int val = (value != 0) ? static_cast<int>(value) : static_cast<int>(Lvalue);
            g_currentGoldInput.store(val);
            break;
        }
        case 2:
            ScanMemoryInt32(g_currentGoldInput.load());
            break;
        case 3:
            RefineMemoryInt32(g_currentGoldInput.load());
            break;
        case 4:
            ApplyGold(TARGET_GOLD);
            break;
        case 5:
            g_freezeMaxGold.store(boolean == JNI_TRUE);
            break;
        default:
            break;
    }
}

void Changes(JNIEnv *env, jclass clazz, jobject obj,
             jint featNum, jstring featName, jint value,
             jlong Lvalue, jboolean boolean, jstring text) {
    (void)env;
    (void)clazz;
    (void)obj;
    (void)featName;
    (void)text;
    HandleChanges(featNum, value, Lvalue, boolean);
}

void Changes(JNIEnv *env, jclass clazz, jobject obj,
             jint featNum, jstring featName, jint value,
             jboolean boolean, jstring text) {
    (void)env;
    (void)clazz;
    (void)obj;
    (void)featName;
    (void)text;
    HandleChanges(featNum, value, 0, boolean);
}

__attribute__((constructor))
void lib_main() {
    pthread_t ptid;
    pthread_create(&ptid, nullptr, hack_thread, nullptr);
}
