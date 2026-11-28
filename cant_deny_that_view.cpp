#include <windows.h>
#include <intrin.h>
#include <cstdarg>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#undef near
#undef far

#define TLOU_PLUGIN
#include "tlou_plugin_sdk.h"


#pragma comment(lib, "user32.lib")

#ifdef _MSC_VER
#define VIEW_GUARD_TRY    __try
#define VIEW_GUARD_EXCEPT __except (EXCEPTION_EXECUTE_HANDLER)
#else
#define VIEW_GUARD_TRY    if (1)
#define VIEW_GUARD_EXCEPT else
#endif

static const char* const modBaseName = "cant_deny_that_view";


static char global_logPath[MAX_PATH];
static char global_iniPath[MAX_PATH];


#define VIEW_LOG_MOST_BYTES (1024u * 1024u)
#define VIEW_LOG_LINE_MOST  4096

static SRWLOCK global_logLock = SRWLOCK_INIT;

static void writeLog(const char* fmt, ...) {
    if (!global_logPath[0]) return;
    char line[VIEW_LOG_LINE_MOST];
    SYSTEMTIME now;
    GetLocalTime(&now);
    int used = sprintf_s(line, "%04u-%02u-%02u %02u:%02u:%02u.%03u  ",
                         now.wYear, now.wMonth, now.wDay, now.wHour,
                         now.wMinute, now.wSecond, now.wMilliseconds);
    if (used < 0) return;
    va_list ap;
    va_start(ap, fmt);
    const int text = _vsnprintf_s(line + used, sizeof(line) - used - 1,
                                  _TRUNCATE, fmt, ap);
    va_end(ap);
    used = text < 0 ? (int)strlen(line) : used + text;
    line[used++] = '\n';

    AcquireSRWLockExclusive(&global_logLock);
    char* out = (char*)malloc(VIEW_LOG_MOST_BYTES);
    if (out) {
        memcpy(out, line, (size_t)used);
        size_t total = (size_t)used;
        const HANDLE old = CreateFileA(global_logPath, GENERIC_READ,
                                       FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
        if (old != INVALID_HANDLE_VALUE) {
            DWORD got = 0;
            const DWORD room = (DWORD)(VIEW_LOG_MOST_BYTES - total);
            if (ReadFile(old, out + total, room, &got, nullptr)) {
                LARGE_INTEGER size;
                if (GetFileSizeEx(old, &size) && size.QuadPart > (LONGLONG)got)
                    while (got > 0 && out[total + got - 1] != '\n') --got;
                total += got;
            }
            CloseHandle(old);
        }
        char fresh[MAX_PATH];
        if (sprintf_s(fresh, "%s.new", global_logPath) > 0) {
            const HANDLE file = CreateFileA(fresh, GENERIC_WRITE, 0, nullptr,
                                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                            nullptr);
            if (file != INVALID_HANDLE_VALUE) {
                DWORD wrote = 0;
                const BOOL ok = WriteFile(file, out, (DWORD)total, &wrote, nullptr)
                             && wrote == (DWORD)total;
                CloseHandle(file);
                if (ok) MoveFileExA(fresh, global_logPath, MOVEFILE_REPLACE_EXISTING);
                else DeleteFileA(fresh);
            }
        }
        free(out);
    }
    ReleaseSRWLockExclusive(&global_logLock);
}

static int formatInto(char* out, size_t room, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int written = _vsnprintf_s(out, room, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (written >= 0) return 1;
    out[0] = 0;
    return 0;
}

static void writeStampDate(char* out, size_t room, uint32_t stamp) {
    const __time64_t seconds = stamp;
    struct tm when;
    if (_gmtime64_s(&when, &seconds) != 0) {
        formatInto(out, room, "an unknown date");
        return;
    }
    formatInto(out, room, "%04d-%02d-%02d %02d:%02d:%02d UTC",
               when.tm_year + 1900, when.tm_mon + 1, when.tm_mday,
               when.tm_hour, when.tm_min, when.tm_sec);
}


static int global_partTwo = 0;

static HRSRC findSettingsResource(HMODULE module, LPCSTR name, LPCSTR type) {
    if (global_partTwo && !IS_INTRESOURCE(name)
        && strcmp(name, "DEFAULT_SETTINGS") == 0)
        name = "PART_TWO_DEFAULT_SETTINGS";
    return FindResourceA(module, name, type);
}

#define FindResourceA findSettingsResource

extern "C" IMAGE_DOS_HEADER __ImageBase;

static const char utf8ByteOrderMark[] = "\xEF\xBB\xBF";

static const char missingSettingMark[] = "\x01missing\x01";

static const char* defaultSettingsText(HMODULE module, DWORD* length) {
    *length = 0;
    const HRSRC found = FindResourceA(module, "DEFAULT_SETTINGS",
                                      (LPCSTR)RT_RCDATA);
    const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
    const char* text = loaded ? (const char*)LockResource(loaded) : nullptr;
    if (!text) return nullptr;
    DWORD size = SizeofResource(module, found);
    if (size >= 3 && memcmp(text, utf8ByteOrderMark, 3) == 0) {
        text += 3;
        size -= 3;
    }
    if (!size) return nullptr;
    *length = size;
    return text;
}

static int settingIsPresent(const char* path, const char* section,
                            const char* key) {
    char held[sizeof(missingSettingMark) + 1];
    SetLastError(0);
    GetPrivateProfileStringA(section, key, missingSettingMark, held,
                             (DWORD)sizeof(held), path);
    const DWORD error = GetLastError();
    if (strcmp(held, missingSettingMark) != 0) return 1;
    if (error == ERROR_FILE_NOT_FOUND) return 0;
    SetLastError(error);
    return -1;
}

struct DefaultSetting {
    char section[256];
    char key[256];
    char value[512];
};

static int copyTrimmed(char* out, size_t room, const char* first,
                       const char* last) {
    while (first < last && (*first == ' ' || *first == '\t')) ++first;
    while (last > first && (last[-1] == ' ' || last[-1] == '\t')) --last;
    out[0] = 0;
    if ((size_t)(last - first) >= room) return 0;
    memcpy(out, first, (size_t)(last - first));
    out[last - first] = 0;
    return 1;
}

static int nextDefaultSetting(const char** at, const char* end,
                              DefaultSetting* setting) {
    while (*at < end) {
        const char* first = *at;
        const char* last = first;
        while (last < end && *last != '\r' && *last != '\n') ++last;
        *at = last;
        while (*at < end && (**at == '\r' || **at == '\n')) ++*at;

        while (first < last && (*first == ' ' || *first == '\t')) ++first;
        if (first == last || *first == ';') continue;
        if (*first == '[') {
            const char* close = (const char*)memchr(first, ']',
                                                    (size_t)(last - first));
            if (!close
                || !copyTrimmed(setting->section, sizeof(setting->section),
                                first + 1, close))
                setting->section[0] = 0;
            continue;
        }
        const char* equals = (const char*)memchr(first, '=',
                                                 (size_t)(last - first));
        if (!setting->section[0] || !equals
            || !copyTrimmed(setting->key, sizeof(setting->key), first, equals)
            || !setting->key[0]
            || !copyTrimmed(setting->value, sizeof(setting->value), equals + 1,
                            last))
            continue;
        return 1;
    }
    return 0;
}

static void addMissingSettings(const char* path, const char* text,
                               DWORD length) {
    const char* at = text;
    DefaultSetting setting = {};
    while (nextDefaultSetting(&at, text + length, &setting)) {
        const int present = settingIsPresent(path, setting.section,
                                             setting.key);
        if (present > 0) continue;
        if (present < 0) {
            const DWORD error = GetLastError();
            writeLog("SETTINGS %s could not be read (Windows error %lu), so "
                     "[%s] %s and the settings after it were not looked up, "
                     "and those it lacks take their default values", path,
                     error, setting.section, setting.key);
            return;
        }
        if (!WritePrivateProfileStringA(setting.section, setting.key,
                                        setting.value, path)) {
            const DWORD error = GetLastError();
            writeLog("SETTINGS [%s] %s could not be added to %s (Windows error "
                     "%lu), so it and the settings after it that the file "
                     "lacks take their default values", setting.section,
                     setting.key, path, error);
            return;
        }
    }
}

static void writeDefaultSettings(HMODULE module, const char* path) {
    if (!path || !path[0]) return;
    DWORD length = 0;
    const char* const text = defaultSettingsText(module, &length);
    if (!text) {
        writeLog("SETTINGS the default settings are not built into this DLL, "
                 "so none were written to %s", path);
        return;
    }

    int empty = 0;
    const HANDLE file = CreateFileA(path, GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE
                                        | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) {
            writeLog("SETTINGS %s could not be read (Windows error %lu), so "
                     "no settings were added to it, and those it lacks take "
                     "their default values", path, error);
            return;
        }
    } else {
        OVERLAPPED whole = {};
        LARGE_INTEGER size = {};
        char first[3] = {};
        DWORD got = 0;
        const BOOL locked = LockFileEx(file, 0, 0, MAXDWORD, MAXDWORD, &whole);
        const BOOL looked = locked && GetFileSizeEx(file, &size)
                            && ReadFile(file, first, (DWORD)sizeof(first),
                                        &got, nullptr);
        const DWORD error = looked ? ERROR_SUCCESS : GetLastError();
        if (locked) UnlockFileEx(file, 0, MAXDWORD, MAXDWORD, &whole);
        CloseHandle(file);
        if (!looked) {
            writeLog("SETTINGS %s could not be read (Windows error %lu), so "
                     "no settings were added to it, and those it lacks take "
                     "their default values", path, error);
            return;
        }
        if (size.QuadPart > 0) {
            if (got == sizeof(first)
                && memcmp(first, utf8ByteOrderMark, sizeof(first)) == 0)
                writeLog("SETTINGS %s starts with a UTF-8 byte-order mark, "
                         "which Windows reads as part of its first line, so no "
                         "settings were added to it", path);
            else
                addMissingSettings(path, text, length);
            return;
        }
        empty = 1;
    }

    char newPath[MAX_PATH];
    if (_snprintf_s(newPath, sizeof(newPath), _TRUNCATE, "%s.new", path) < 0) {
        writeLog("SETTINGS %s is too long a path to write the default "
                 "settings beside it", path);
        return;
    }
    const HANDLE out = CreateFileA(newPath, GENERIC_WRITE, 0, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                   nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        writeLog("SETTINGS %s could not be made (Windows error %lu), so the "
                 "default settings were not written to %s", newPath, error,
                 path);
        return;
    }
    DWORD written = 0;
    DWORD error = ERROR_SUCCESS;
    if (!WriteFile(out, text, length, &written, nullptr)) error = GetLastError();
    else if (written != length) error = ERROR_WRITE_FAULT;
    else if (!FlushFileBuffers(out)) error = GetLastError();
    if (!CloseHandle(out) && error == ERROR_SUCCESS) error = GetLastError();

    if (error == ERROR_SUCCESS) {

        DWORD kept = ERROR_SUCCESS;
        if (empty) {
            const HANDLE old = CreateFileA(path, DELETE | FILE_READ_ATTRIBUTES,
                                           0, nullptr, OPEN_EXISTING,
                                           FILE_ATTRIBUTE_NORMAL, nullptr);
            if (old == INVALID_HANDLE_VALUE) {
                if (GetLastError() != ERROR_FILE_NOT_FOUND) kept = GetLastError();
            } else {
                LARGE_INTEGER size = {};
                FILE_DISPOSITION_INFO gone = { TRUE };
                if (GetFileSizeEx(old, &size) && size.QuadPart == 0
                    && !SetFileInformationByHandle(old, FileDispositionInfo,
                                                   &gone, (DWORD)sizeof(gone)))
                    kept = GetLastError();
                CloseHandle(old);
            }
        }
        if (kept != ERROR_SUCCESS) {
            DeleteFileA(newPath);
            writeLog("SETTINGS %s is empty and could not be replaced (Windows "
                     "error %lu), so the default settings were not written to "
                     "it, and the settings take their default values", path,
                     kept);
            return;
        }
        if (MoveFileExA(newPath, path, 0)) return;
        error = GetLastError();
    }
    DeleteFileA(newPath);
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) {
        addMissingSettings(path, text, length);
        return;
    }
    writeLog("SETTINGS the default settings could not be written to %s "
             "(Windows error %lu), so the settings take their default values",
             path, error);
}

#ifndef FindResourceA
#error FindResourceA must stand for findSettingsResource to the end of writeDefaultSettings
#endif
#undef FindResourceA



#define VIEW_SMALLEST_POINTER 0x10000ull
#define VIEW_LARGEST_POINTER  0x00007FFFFFFFFFFFull

static int readQword(uint64_t address, uint64_t* out) {
    if (address < VIEW_SMALLEST_POINTER || address > VIEW_LARGEST_POINTER) return 0;
    int ok = 0;
    VIEW_GUARD_TRY { *out = *(const uint64_t*)address; ok = 1; }
    VIEW_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int readDword(uint64_t address, unsigned int* out) {
    if (address < VIEW_SMALLEST_POINTER || address > VIEW_LARGEST_POINTER) return 0;
    int ok = 0;
    VIEW_GUARD_TRY { *out = *(const unsigned int*)address; ok = 1; }
    VIEW_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int readByte(uint64_t address, unsigned char* out) {
    if (address < VIEW_SMALLEST_POINTER || address > VIEW_LARGEST_POINTER) return 0;
    int ok = 0;
    VIEW_GUARD_TRY { *out = *(const unsigned char*)address; ok = 1; }
    VIEW_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int writeByte(uint64_t address, unsigned char value) {
    if (address < VIEW_SMALLEST_POINTER || address > VIEW_LARGEST_POINTER) return 0;
    int ok = 0;
    VIEW_GUARD_TRY { *(unsigned char*)address = value; ok = 1; }
    VIEW_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int writeDword(uint64_t address, unsigned int value) {
    if (address < VIEW_SMALLEST_POINTER || address > VIEW_LARGEST_POINTER) return 0;
    int ok = 0;
    VIEW_GUARD_TRY { *(unsigned int*)address = value; ok = 1; }
    VIEW_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int textHolds(uint64_t address, const char* part) {
    char copy[256];
    size_t length = 0;
    for (; length + 1 < sizeof(copy); ++length) {
        unsigned char byte = 0;
        if (!readByte(address + length, &byte)) return 0;
        if (!byte) break;
        copy[length] = (char)byte;
    }
    copy[length] = 0;
    return strstr(copy, part) != nullptr;
}

static uint64_t global_moduleBase = 0;
static uint64_t global_moduleSize = 0;
static uint64_t global_textBase = 0;
static uint64_t global_textSize = 0;

static int inCode(uint64_t address) {
    return address >= global_textBase
        && address < global_textBase + global_textSize;
}

static int inData(uint64_t address) {
    return address >= global_moduleBase
        && address < global_moduleBase + global_moduleSize && !inCode(address);
}

static uint64_t idOfName(const char* text) {
    uint64_t hash = 0xCBF29CE484222325ull;
    for (const unsigned char* at = (const unsigned char*)text; *at; ++at) {
        hash ^= (uint64_t)*at;
        hash *= 0x100000001B3ull;
    }
    return hash;
}

#define VIEW_PATTERN_MOST_BYTES 64

static int parsePattern(const char* text, uint8_t* bytes, uint8_t* care,
                        int room, int* moved) {
    int length = 0;
    *moved = 0;
    for (const char* at = text; *at; ) {
        while (*at == ' ') ++at;
        if (!*at) break;
        if (*at == '|') {
            if (*moved || length < 5) return 0;
            *moved = length;
            ++at;
            continue;
        }
        if (length >= room) return 0;
        if (at[0] == '?' && at[1] == '?') {
            bytes[length] = 0;
            care[length++] = 0;
            at += 2;
            continue;
        }
        char* stop = nullptr;
        const unsigned long value = strtoul(at, &stop, 16);
        if (!stop || stop == at || value > 0xFF) return 0;
        bytes[length] = (uint8_t)value;
        care[length++] = 1;
        at = stop;
    }
    return length && care[0] ? length : 0;
}

static int codeMatches(uint64_t address, const char* pattern) {
    uint8_t bytes[VIEW_PATTERN_MOST_BYTES], care[VIEW_PATTERN_MOST_BYTES];
    int moved = 0;
    const int length = parsePattern(pattern, bytes, care,
                                    VIEW_PATTERN_MOST_BYTES, &moved);
    if (!length || !inCode(address)
        || !inCode(address + (uint64_t)length - 1))
        return 0;
    int matched = 1;
    VIEW_GUARD_TRY {
        const uint8_t* at = (const uint8_t*)(uintptr_t)address;
        const int jumped = moved && at[0] == 0xE9 && bytes[0] != 0xE9;
        for (int i = jumped ? 5 : 0; i < length; ++i) {
            if (jumped && i < moved) {
                if (at[i] != 0x90) matched = 0;
            } else if (care[i] && at[i] != bytes[i]) {
                matched = 0;
            }
        }
    } VIEW_GUARD_EXCEPT { matched = 0; }
    return matched;
}

static uint64_t displacementTarget(uint64_t at) {
    unsigned int word = 0;
    if (!at || !readDword(at, &word)) return 0;
    return at + 4 + (uint64_t)(int64_t)(int32_t)word;
}

static int global_originalBytesFromLoader = 0;

static int readGameBytes(uint64_t address, void* out, size_t length) {
    if (address < VIEW_SMALLEST_POINTER || address > VIEW_LARGEST_POINTER)
        return 0;
    if (global_originalBytesFromLoader)
        return loaderOriginalBytes((const void*)(uintptr_t)address, length, out);
    int ok = 0;
    VIEW_GUARD_TRY { memcpy(out, (const void*)(uintptr_t)address, length); ok = 1; }
    VIEW_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static uint64_t gameDisplacementTarget(uint64_t at) {
    int32_t word = 0;
    if (!at || !readGameBytes(at, &word, sizeof(word))) return 0;
    return at + 4 + (uint64_t)(int64_t)word;
}

static int gameCodeMatches(uint64_t address, const char* pattern) {
    uint8_t bytes[VIEW_PATTERN_MOST_BYTES], care[VIEW_PATTERN_MOST_BYTES];
    uint8_t held[VIEW_PATTERN_MOST_BYTES];
    int moved = 0;
    const int length = parsePattern(pattern, bytes, care,
                                    VIEW_PATTERN_MOST_BYTES, &moved);
    if (!length || !inCode(address) || !inCode(address + (uint64_t)length - 1)
        || !readGameBytes(address, held, (size_t)length))
        return 0;
    for (int i = 0; i < length; ++i)
        if (care[i] && held[i] != bytes[i]) return 0;
    return 1;
}

static int siteUsable(uint64_t site, const char* pattern) {
    return site && (gameCodeMatches(site, pattern) || codeMatches(site, pattern));
}

#define VIEW_PAIRS              65536
#define VIEW_SEARCH_BLOCK_BYTES (1024u * 1024u)

struct SearchedPattern {
    uint8_t  bytes[VIEW_PATTERN_MOST_BYTES];
    uint8_t  care[VIEW_PATTERN_MOST_BYTES];
    int      length;
    int      pairAt;
    int      count;
    uint64_t first;
    int      next;
};

static int readSearchedPattern(const char* text, SearchedPattern* out) {
    int moved = 0;
    out->length = parsePattern(text, out->bytes, out->care,
                               VIEW_PATTERN_MOST_BYTES, &moved);
    out->pairAt = -1;
    for (int i = 0; i + 1 < out->length && out->pairAt < 0; ++i)
        if (out->care[i] && out->care[i + 1]) out->pairAt = i;
    if (out->pairAt < 0) out->length = 0;
    return out->length != 0;
}

static int patternHeldAt(const uint8_t* at, const SearchedPattern* pattern) {
    for (int i = 0; i < pattern->length; ++i)
        if (pattern->care[i] && at[i] != pattern->bytes[i]) return 0;
    return 1;
}

static int findPatterns(SearchedPattern* patterns, int count) {
    for (int p = 0; p < count; ++p) {
        patterns[p].count = 0;
        patterns[p].first = 0;
        patterns[p].next = -1;
    }
    int* head = (int*)malloc(VIEW_PAIRS * sizeof(int));
    if (!head) return 0;
    for (int k = 0; k < VIEW_PAIRS; ++k) head[k] = -1;
    for (int p = count - 1; p >= 0; --p) {
        SearchedPattern* one = &patterns[p];
        if (!one->length) continue;
        const int pair = one->bytes[one->pairAt] | (one->bytes[one->pairAt + 1] << 8);
        one->next = head[pair];
        head[pair] = p;
    }

    const uint64_t size = global_textSize;
    const uint64_t margin = VIEW_PATTERN_MOST_BYTES;
    uint8_t* block = (uint8_t*)malloc(VIEW_SEARCH_BLOCK_BYTES + 2 * margin);
    int read = block != nullptr;
    for (uint64_t from = 0; read && from + 1 < size;
         from += VIEW_SEARCH_BLOCK_BYTES) {
        const uint64_t first = from > margin ? from - margin : 0;
        const uint64_t to = from + VIEW_SEARCH_BLOCK_BYTES < size - 1
                          ? from + VIEW_SEARCH_BLOCK_BYTES : size - 1;
        const uint64_t last = to + margin < size ? to + margin : size;
        if (!readGameBytes(global_textBase + first, block, (size_t)(last - first))) {
            read = 0;
            break;
        }
        for (uint64_t i = from; i < to; ++i) {
            const uint8_t* at = block + (i - first);
            for (int p = head[at[0] | (at[1] << 8)]; p >= 0; p = patterns[p].next) {
                SearchedPattern* one = &patterns[p];
                if (i < (uint64_t)one->pairAt) continue;
                const uint64_t start = i - (uint64_t)one->pairAt;
                if (start + (uint64_t)one->length > size
                    || !patternHeldAt(block + (start - first), one))
                    continue;
                if (!one->count) one->first = global_textBase + start;
                if (one->count < 2) ++one->count;
            }
        }
    }
    free(block);
    free(head);
    if (!read)
        for (int p = 0; p < count; ++p) patterns[p].count = 0;
    return read;
}

static uint64_t onlyPlace(const SearchedPattern* pattern) {
    return pattern->count == 1 ? pattern->first : 0;
}


#define VIEW_PART_ONE_STAMP 0x685BEBE1u
#define VIEW_PART_TWO_STAMP 0x687DF976u


#define VIEW_DEFINITION_SOUND          0x160


typedef void (*DisableCategoriesFn)(uint64_t, unsigned int, int);

static const char* const listenerUpdateSignature =
    "void __cdecl ScriptManager::ListenerUpdate(void)";

struct GameParts {
    const char* game;
    uint64_t    lookSoundAt;
    const char* lookSoundBytes;
    int         promptRegister;
    unsigned    hintFlag;
    unsigned    playedFlag;
    uint64_t    chimeAt;
    const char* chimeBytes;
    uint64_t    clickAt;
    const char* clickBytes;
    unsigned    clickInteracted;
    int         clickRegister;
    uint64_t    interactPromptsReadAt;
    const char* interactPromptsReadBytes;
    unsigned    interactPromptsPlace;
    unsigned    iconActionIcon;
    unsigned    iconDefinitionId;
    uint64_t    frameAt;
    const char* frameBytes;
    uint64_t    maskAt;
    const char* maskBytes;
    const char* disableOpening;
    uint64_t    disableSetsAt;
    const char* disableSetsBytes;
    uint64_t    glintAt;
    const char* glintBytes;
    int         glintRegister;
    uint64_t    shaderParameterAt;
    const char* shaderParameterBytes;
    uint64_t    sweepAt;
    const char* sweepBytes;
    uint64_t    sweepHideAt;
    const char* sweepHideBytes;
    uint64_t    spawnAt;
    const char* spawnBytes;
    int         spawnRootRegister;
    unsigned    widgetOwnCategories;
    unsigned    widgetFlags;
    uint64_t    optionsTableAt;
    uint64_t    optionSetterAt;
    const char* optionSetterBytes;
    unsigned    optionAddressSlot;
    const char* optionAddressBytes;
    unsigned    optionAvailableSlot;
    const char* optionAvailableBytes;
    uint64_t    gameInfoAt;
    const char* gameInfoBytes;
    uint64_t    difficultyAt;
    const char* difficultyBytes;
    uint64_t    keyboardStateAt;
    unsigned    lookCategory;
    unsigned    stealthKillCategory;
};


static const GameParts partOne = {
    "tlou-i.exe 1.1.5.0",
    0x01C1BFCAull, "48 8B 4C 24 40 | 48 85 C9 74 59", LOADER_REGISTER_R15, 0x581, 0x583,
    0x023A606Full, "48 8B 80 60 01 00 00 | 48 89 03",
    0x01C1656Cull,
    "44 38 A2 B3 00 00 00 | 0F 84 D8 00 00 00 48 B9 00 00 00 00 00 00 00 C0",
    0xB3, LOADER_REGISTER_RDI,
    0x01C16450ull, "83 B8 4C 45 00 00 00 | 74 12", 0x454C, 0x738, 0x778,
    0x01C319D5ull, "33 D2 48 8B 08 | 4C 8B 81 70 04 00 00 48 8B C8 41 FF D0",
    0x01C31A27ull, "48 8B 0D ?? ?? ?? ?? BA D5 EF DF FF 41 B8 01 00 00 00 E8",
    "4C 8B DC 49 89 5B 08 | 49 89 6B 10 49 89 73 18",
    0x2D, "48 8D A9 ?? ?? ?? ??",
    0x023A147Cull,
    "C4 C1 78 10 45 00 | C5 F8 54 35 ?? ?? ?? ?? 48 8D 8B 80 01 00 00",
    LOADER_REGISTER_R13,
    0x0235E40Cull,
    "48 8B C4 48 89 58 10 | 48 89 70 18 48 89 78 20 55 48 8D 68 A1 48 81 EC 90 00 00 00 "
    "C5 F8 29 70 E8 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 45 37 C5 F9 EF C0 33 C0 "
    "C7 44 24 20 03 00 00 00",
    0x01C171F5ull,"48 8B 4D 10 48 8B 01 | FF 90 18 03 00 00",
    0, nullptr,
    0x024395D0ull,
    "44 89 7D 98 4C 89 7D A0 | 48 85 DB 74 09 C5 F8 10 45 98 C5 FA 7F 03 48 8B C6 EB 3A",
    LOADER_REGISTER_RSI, 0x2E8, 0x299,
    0x02DAA390ull,
    0x01BFC308ull,
    "40 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1 48 81 EC F8 00 00 00 "
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 45 07 48 8B 59 08",
    0xF0, "48 83 EC 28 48 8B 41 08 49 B8",
    0xA8, "48 89 5C 24 10 | 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B D9 E8",
    0x011B9940ull, "48 8B 05 ?? ?? ?? ?? C3",
    0x01BF1B85ull, "83 B8 ?? ?? ?? ?? 05",
    0x07FE7E00ull,
    1u << 0, 1u << 11,
};

static const GameParts partTwo = {
    "tlou-ii.exe 1.6.0",
    0x00F5F6FCull, "80 BF 03 05 00 00 00 | 75 3F", LOADER_REGISTER_RDI, 0x501, 0x503,
    0x01BB8CF3ull, "48 8B 80 60 01 00 00 | 48 89 03",
    0x00F58C91ull, "80 BA AE 00 00 00 00 | 0F 84 BC 00 00 00 48 3B 05",
    0xAE, LOADER_REGISTER_RAX,
    0x00F58B49ull, "83 B8 CC 45 00 00 00 | 74 1B", 0x45CC, 0x6B8, 0x6F8,
    0x00F79BBEull, "33 D2 48 8B 08 | 4C 8B 81 48 04 00 00 48 8B C8 41 FF D0",
    0x00F79C13ull,
    "33 D2 8D 4A 17 E8 ?? ?? ?? ?? BA D5 EF BF FF 41 B8 01 00 00 00 48 8B C8 48 83 C4 28 E9",
    "48 89 5C 24 10 | 48 89 6C 24 20 56 57 41 56 48 83 EC 60",
    0x21, "4C 8D B1 ?? ?? ?? ??",
    0x01B15024ull,
    "C4 C1 78 10 04 24 | C5 F8 54 35 ?? ?? ?? ?? 49 8D 8E 00 01 00 00",
    LOADER_REGISTER_R12,
    0x00D5E080ull,
    "40 53 56 57 48 81 EC 90 00 00 00 | C5 F8 29 B4 24 80 00 00 00 "
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 78 48 8B D9",
    0x00F5984Dull,
    "C6 44 24 28 00 | C6 44 24 20 00 45 33 C9 45 33 C0 48 8B C8 E8",
    0x00F59874ull,
    "C5 F8 10 85 E0 00 00 00 | C5 F8 11 85 C0 00 00 00 C5 FB 10 8D F0 00 00 00",
    0x01BF074Dull,
    "44 89 A5 F0 01 00 00 | 4C 89 A5 F8 01 00 00 4D 85 FF 74 0D "
    "C5 F8 10 85 F0 01 00 00 C4 C1 78 11 07 49 8B C6",
    LOADER_REGISTER_R14, 0x278, 0x229,
    0x02D2B4F0ull,
    0x00F3E7D0ull,
    "40 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1 48 81 EC F8 00 00 00 "
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 45 07 48 8B 59 08",
    0xF8,
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F2 48 8B F9 33 D2 33 C9 E8",
    0xB0,
    "48 89 5C 24 10 | 57 48 81 EC A0 00 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 "
    "48 89 84 24 90 00 00 00 48 8B D9 E8",
    0, nullptr,
    0x00F31970ull, "83 B8 ?? ?? ?? ?? 05 0F 94 C1 8D 41 01 E9",
    0,
    1u << 0, 1u << 11,
};

static const char* const partTwoManagerGetterBytes =
    "8B C1 48 8D 0D ?? ?? ?? ?? 48 8B 04 C1 C3";
#define VIEW_PART_TWO_MANAGER_INDEX   0x17
#define VIEW_PART_TWO_GAME_INFO_INDEX 0

#define VIEW_PART_TWO_DIFFICULTY_GETTER_BEFORE 9
static const char* const partTwoDifficultyGetterBytes =
    "33 C9 E8 ?? ?? ?? ?? 33 C9";

#define VIEW_PART_TWO_RUN_TEST         0x00369D9Aull
#define VIEW_PART_TWO_RUN_KIND_TEST_AT 9
#define VIEW_RUN_KIND_DAILY            2
static const char* const partTwoRunTestBytes =
    "80 3D ?? ?? ?? ?? 00 74 09 83 3D ?? ?? ?? ?? 02 74 07";

#define VIEW_PART_ONE_SWEEP_SHOW_BEFORE 0xC9
static const char* const partOneSweepShowBytes = "B2 01 E9 ?? ?? ?? ??";

#define VIEW_PART_TWO_SHIMMER_ID_BEFORE 0x7B
#define VIEW_PART_TWO_OFF_ID_BEFORE     0x18
static const char* const partTwoAnimationIdBytes = "48 BA ?? ?? ?? ?? ?? ?? ?? ??";

#define VIEW_PART_TWO_SPECIAL_STYLE_BEFORE 0xFB
#define VIEW_PART_TWO_LAYER_SHOW_BEFORE    0x0F
#define VIEW_PART_TWO_LAYER_AT             0x38
#define VIEW_PART_TWO_STYLE_AT             0xE0
#define VIEW_PART_TWO_LAYER_VISIBLE        0x2E8
static const char* const partTwoSpecialStyleBytes = "48 B8 ?? ?? ?? ?? ?? ?? ?? ??";
static const char* const partTwoLayerShowBytes =
    "48 8B 4D 38 48 8B 01 B2 01 FF 90 E8 02 00 00";

struct SettingsCode {
    const char* writerPattern;
    unsigned    writerSiteAt;
    const char* writerSite;
    int         writerRegister;
    const char* writerEndPattern;
    unsigned    writerEndAt;
    const char* writerEnd;
    const char* readerPattern;
    unsigned    readerStoreAt;
    const char* readerStore;
    int         readerRegister;
    const char* readerLoadPattern;
    unsigned    readerStartAt;
    const char* readerStart;
    unsigned    copyBytes;
};

#define VIEW_PART_ONE_COPY_BYTES      0x48B4u
#define VIEW_PART_TWO_COPY_BYTES      0x4A1Cu
#define VIEW_SETTINGS_COPY_MOST_BYTES 0x4A40u

static_assert(VIEW_PART_ONE_COPY_BYTES <= VIEW_SETTINGS_COPY_MOST_BYTES
              && VIEW_PART_TWO_COPY_BYTES <= VIEW_SETTINGS_COPY_MOST_BYTES,
              "a game's copy of the game information must fit its buffer");

static const SettingsCode partOneSettingsCode = {
    "48 8B 35 ?? ?? ?? ?? 48 8B F9 48 8D 0D ?? ?? ?? ?? ?? ?? ?? ?? ?? E8",
    0x11, "BA 1A 00 00 00 |", LOADER_REGISTER_RSI,
    "48 63 96 B0 48 00 00 48 8B CF 48 8B 5C 24 50 48 8B 6C 24 58 48 8B 74 24 60 "
    "48 83 C4 20 41 5F 41 5E 41 5D 41 5C 5F E9",
    0x0A, "48 8B 5C 24 50 |",
    "45 39 B5 ?? ?? ?? ?? 75 09 45 39 B5 ?? ?? ?? ?? 74 03 44 8B F6 ?? ?? ?? ?? ?? ?? ?? "
    "E8",
    0x15, "45 89 B5 ?? ?? 00 00 |", LOADER_REGISTER_R13,
    "80 78 08 06 0F 85 ?? ?? ?? ?? 33 C9 E8 ?? ?? ?? ?? 44 38 35 ?? ?? ?? ?? 45 8D 66 1A "
    "4C 8B E8 74 4D",
    0x76, "BE 11 00 00 00 |",
    VIEW_PART_ONE_COPY_BYTES,
};

static const SettingsCode partTwoSettingsCode = {
    "33 D2 33 C9 E8 ?? ?? ?? ?? 48 8B F8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 8B CB E8",
    0x0C, "48 BA 23 EC 11 EC 52 F8 39 1E |", LOADER_REGISTER_RDI,
    "48 63 97 E8 49 00 00 48 8B CB E8 ?? ?? ?? ?? 48 8B 4C 24 48 48 33 CC E8 ?? ?? ?? ?? "
    "4C 8D 5C 24 60 49 8B 5B 38 49 8B 6B 40 C5 F8 28 74 24 50 49 8B E3 41 5F 41 5E 41 5C "
    "5F 5E C3",
    0x29, "C5 F8 28 74 24 50 |",
    "41 39 BE ?? ?? ?? ?? 75 09 41 39 BE ?? ?? ?? ?? 74 05 BF 01 00 00 00 ?? ?? ?? ?? ?? ?? "
    "?? E8",
    0x17, "41 89 BE ?? ?? 00 00 |", LOADER_REGISTER_R14,
    "33 D2 33 C9 E8 ?? ?? ?? ?? 48 8B 0E 48 BA ?? ?? ?? ?? ?? ?? ?? ?? C5 FA 10 15 ?? ?? ?? ?? "
    "48 89 4D B0 4C 8B F0",
    0x25, "8B 4E 08 89 4D B8 |",
    VIEW_PART_TWO_COPY_BYTES,
};

static const GameParts* global_parts = nullptr;
static const SettingsCode* global_settingsCode = nullptr;
static int global_partOne = 0;


#define VIEW_CATEGORY(index) (1u << (index))

struct GameSetting {
    const char* key;
    const char* option;
    unsigned    lockedOnGrounded;
};

#define VIEW_ROW_SETTINGS_MOST 3

struct GameRow {
    const char* key;
    const char* option;
    const char* switches[VIEW_ROW_SETTINGS_MOST];
    int         chosenAtFirst;
};

struct OwnElement {
    const char* key;
    unsigned    categories;
};

#define VIEW_GAME_SETTINGS_MOST 32
#define VIEW_GAME_ROWS_MOST     32
#define VIEW_OWN_ELEMENTS_MOST  16

#define VIEW_HEALTH_BAR      0x1u
#define VIEW_WEAPON_DISPLAY  0x2u
#define VIEW_STATUS_EFFECTS  0x4u
#define VIEW_GRAPPLE_PROMPTS 0x8u

static const GameSetting partOneSettings[] = {
    {"reticles",             "reticles-setting",          0},
    {"weaponCross",          "weapon-cross-setting",      0},
    {"slotPrompts",          "weapon-cross-slot-prompts", 0},
    {"damageIndicators",     "damage-indicators",         0},
    {"awarenessIndicators",  "threat-indicators",         0},
    {"hitMarkers",           "hit-ticks",                 0},
    {"arcThrow",             "throw-arc-setting",         0},
    {"healthBar",            "health-bar-display",        VIEW_HEALTH_BAR},
    {"weaponAndAmmoDisplay", "weapon-info-display",       VIEW_WEAPON_DISPLAY},
    {"statusEffects",        "status-effects-display",    VIEW_STATUS_EFFECTS},
    {"tutorialMessages",     "show-tutorial-hints",       0},
    {"hints",                "show-game-hints",           0},
    {"pickUpNotifications",  "collect-text",              0},
    {"grabStrikePrompts",    "grapple-prompts",           VIEW_GRAPPLE_PROMPTS},
    {"pickUpPrompts",        "pick-up-prompts",           0},
    {"interactPrompts",      "interact-prompts",          0},
    {"collectibleTracking",  "collectible-tracking",      0},
    {"performanceHud",       "performance-ui",            0},
};

static const GameRow partOneRows[] = {
    {"reticles",             "reticles-setting",          {}, 0},
    {"weaponCross",          "weapon-cross-setting",      {}, 1},
    {"slotPrompts",          "weapon-cross-slot-prompts", {}, 1},
    {"damageIndicators",     "damage-indicators",         {}, 1},
    {"awarenessIndicators",  "threat-indicators",         {}, 1},
    {"hitMarkers",           "hit-ticks",                 {}, 1},
    {"arcThrow",             "throw-arc-setting",         {}, 1},
    {"healthAndWeapon",      "health-ammo-display",
     {"health-bar-display", "weapon-info-display", "status-effects-display"}, 1},
    {"healthBar",            "health-bar-display",        {}, 1},
    {"weaponAndAmmoDisplay", "weapon-info-display",       {}, 1},
    {"tutorialMessages",     "show-tutorial-hints",       {}, 1},
    {"hints",                "show-game-hints",           {}, 1},
    {"pickUpNotifications",  "collect-text",              {}, 1},
    {"grabStrikePrompts",    "grapple-prompts",           {}, 1},
    {"pickUpPrompts",        "pick-up-prompts",           {}, 1},
    {"interactPrompts",      "interact-prompts",          {}, 1},
    {"collectibleTracking",  "collectible-tracking",      {}, 1},
    {"performanceHud",       "performance-ui",            {}, 1},
};

static const OwnElement partOneOwnElements[] = {
    {"buttonPrompts",      VIEW_CATEGORY(0)},
    {"messages",           VIEW_CATEGORY(2)},
    {"stealthKillPrompts", VIEW_CATEGORY(11)},
    {"listenModeIcons",    VIEW_CATEGORY(15)},
    {"inspectPages",       VIEW_CATEGORY(17)},
    {"localizationText",   VIEW_CATEGORY(18)},
    {"minigames",          VIEW_CATEGORY(19)},
    {"deathTips",          VIEW_CATEGORY(22)},
};

static const GameSetting partTwoSettings[] = {
    {"reticles",             "reticles-setting",                0},
    {"weaponCross",          "weapon-cross-setting",            0},
    {"slotPrompts",          "weapon-cross-slot-prompts",       0},
    {"damageIndicators",     "damage-indicators",               0},
    {"awarenessIndicators",  "threat-indicators",               0},
    {"hitMarkers",           "hit-ticks",                       0},
    {"arcThrow",             "throw-arc-setting",               0},
    {"healthBar",            "health-bar-display",              VIEW_HEALTH_BAR},
    {"weaponAndAmmoDisplay", "weapon-info-display",             VIEW_WEAPON_DISPLAY},
    {"statusEffects",        "status-effects-display",          VIEW_STATUS_EFFECTS},
    {"tutorialMessages",     "show-tutorial-hints",             0},
    {"hints",                "show-game-hints",                 0},
    {"speedrunTimer",        "speedrun-timer",                  0},
    {"pickUpNotifications",  "collect-text",                    0},
    {"dodgePrompts",         "dodge-prompts",                   0},
    {"grabStrikePrompts",    "grapple-prompts",                 VIEW_GRAPPLE_PROMPTS},
    {"pickUpPrompts",        "pick-up-prompts",                 0},
    {"interactPrompts",      "interact-prompts",                0},
    {"collectibleTracking",  "collectible-tracking",            0},
    {"bossHealth",           "no-return-boss-health",           0},
    {"listenModeIndicators", "no-return-listen-mode-indicator", 0},
    {"gambits",              "no-return-gambits",               0},
    {"mods",                 "no-return-skulls",                0},
    {"encounterDisplay",     "no-return-encounter-info",        0},
    {"hideoutCurrency",      "no-return-hub-currency",          0},
    {"enemyMarkers",         "no-return-enemy-markers",         0},
    {"countdown",            "no-return-count-down",            0},
    {"performanceHud",       "performance-ui",                  0},
};

static const GameRow partTwoRows[] = {
    {"reticles",             "reticles-setting",                {}, 0},
    {"weaponCross",          "weapon-cross-setting",            {}, 1},
    {"slotPrompts",          "weapon-cross-slot-prompts",       {}, 1},
    {"damageIndicators",     "damage-indicators",               {}, 1},
    {"awarenessIndicators",  "threat-indicators",               {}, 1},
    {"hitMarkers",           "hit-ticks",                       {}, 1},
    {"arcThrow",             "throw-arc-setting",               {}, 1},
    {"healthAndWeapon",      "health-ammo-display",
     {"health-bar-display", "weapon-info-display", "status-effects-display"}, 1},
    {"healthBar",            "health-bar-display",              {}, 1},
    {"weaponAndAmmoDisplay", "weapon-info-display",             {}, 1},
    {"statusEffects",        "status-effects-display",          {}, 1},
    {"tutorialMessages",     "show-tutorial-hints",             {}, 1},
    {"hints",                "show-game-hints",                 {}, 1},
    {"speedrunTimer",        "speedrun-timer",                  {}, 1},
    {"pickUpNotifications",  "collect-text",                    {}, 1},
    {"dodgePrompts",         "dodge-prompts",                   {}, 1},
    {"grabStrikePrompts",    "grapple-prompts",                 {}, 1},
    {"pickUpPrompts",        "pick-up-prompts",                 {}, 1},
    {"interactPrompts",      "interact-prompts",                {}, 1},
    {"collectibleTracking",  "collectible-tracking",            {}, 1},
    {"bossHealth",           "no-return-boss-health",           {}, 1},
    {"listenModeIndicators", "no-return-listen-mode-indicator", {}, 1},
    {"gambits",              "no-return-gambits",               {}, 1},
    {"mods",                 "no-return-skulls",                {}, 1},
    {"encounterDisplay",     "no-return-encounter-info",        {}, 1},
    {"hideoutCurrency",      "no-return-hub-currency",          {}, 1},
    {"enemyMarkers",         "no-return-enemy-markers",         {}, 1},
    {"countdown",            "no-return-count-down",            {}, 1},
    {"performanceHud",       "performance-ui",                  {}, 1},
};

static const OwnElement partTwoOwnElements[] = {
    {"buttonPrompts",      VIEW_CATEGORY(0)},
    {"messages",           VIEW_CATEGORY(2)},
    {"stealthKillPrompts", VIEW_CATEGORY(11)},
    {"listenModeIcons",    VIEW_CATEGORY(15)},
    {"inspectPages",       VIEW_CATEGORY(18)},
    {"localizationText",   VIEW_CATEGORY(19)},
    {"minigames",          VIEW_CATEGORY(20)},
    {"deathTips",          VIEW_CATEGORY(23)},
};

#define VIEW_COUNT(table) ((int)(sizeof(table) / sizeof((table)[0])))

static_assert(VIEW_COUNT(partOneSettings) <= VIEW_GAME_SETTINGS_MOST
              && VIEW_COUNT(partTwoSettings) <= VIEW_GAME_SETTINGS_MOST,
              "a game's settings must fit the bits of an unsigned");
static_assert(VIEW_COUNT(partOneRows) <= VIEW_GAME_ROWS_MOST
              && VIEW_COUNT(partTwoRows) <= VIEW_GAME_ROWS_MOST,
              "a game's rows must fit VIEW_GAME_ROWS_MOST");
static_assert(VIEW_COUNT(partOneOwnElements) <= VIEW_OWN_ELEMENTS_MOST
              && VIEW_COUNT(partTwoOwnElements) <= VIEW_OWN_ELEMENTS_MOST,
              "a game's own elements must fit VIEW_OWN_ELEMENTS_MOST");

static const GameSetting* global_gameSettings = partOneSettings;
static int                global_gameSettingCount = VIEW_COUNT(partOneSettings);
static const GameRow*     global_gameRows = partOneRows;
static int                global_gameRowCount = VIEW_COUNT(partOneRows);
static const OwnElement*  global_ownElements = partOneOwnElements;
static int                global_ownElementCount = VIEW_COUNT(partOneOwnElements);

static unsigned global_rowSwitches[VIEW_GAME_ROWS_MOST] = {};
static unsigned global_rowLockedOnGrounded[VIEW_GAME_ROWS_MOST] = {};

#define VIEW_PROMPT_SETTINGS_WITH_ROWS 3
#define VIEW_PROMPT_SETTING_INTERACT   0

static const char* const promptSettingRowKeys[VIEW_PROMPT_SETTINGS_WITH_ROWS] = {
    "pickUpPrompts", "grabStrikePrompts", "dodgePrompts"};
static const char* const interactPromptsRowKey = "interactPrompts";

static unsigned global_promptSettingRows[VIEW_PROMPT_SETTINGS_WITH_ROWS] = {};

static int gameSettingNamed(const char* option) {
    for (int s = 0; s < global_gameSettingCount; ++s)
        if (strcmp(global_gameSettings[s].option, option) == 0) return s;
    return -1;
}

static unsigned rowBitsNamed(const char* key) {
    unsigned bits = 0;
    for (int r = 0; r < global_gameRowCount; ++r)
        if (strcmp(global_gameRows[r].key, key) == 0) bits |= 1u << r;
    return bits;
}

static void chooseTables(void) {
    if (global_partTwo) {
        global_gameSettings = partTwoSettings;
        global_gameSettingCount = VIEW_COUNT(partTwoSettings);
        global_gameRows = partTwoRows;
        global_gameRowCount = VIEW_COUNT(partTwoRows);
        global_ownElements = partTwoOwnElements;
        global_ownElementCount = VIEW_COUNT(partTwoOwnElements);
    }
    for (int r = 0; r < global_gameRowCount; ++r) {
        const GameRow* row = &global_gameRows[r];
        unsigned bits = 0;
        for (int i = 0; i < VIEW_ROW_SETTINGS_MOST; ++i) {
            const char* name = i == 0 && !row->switches[0] ? row->option
                                                           : row->switches[i];
            if (!name) break;
            const int s = gameSettingNamed(name);
            if (s >= 0) bits |= 1u << s;
        }
        global_rowSwitches[r] = bits;
        global_rowLockedOnGrounded[r] = 0;
        for (int s = 0; s < global_gameSettingCount; ++s)
            if (bits >> s & 1u)
                global_rowLockedOnGrounded[r] |= global_gameSettings[s].lockedOnGrounded;
    }
    for (int k = 0; k < VIEW_PROMPT_SETTINGS_WITH_ROWS; ++k)
        global_promptSettingRows[k] = rowBitsNamed(promptSettingRowKeys[k]);
}

#define VIEW_PROMPT_KINDS              6
#define VIEW_WIDGET_CATEGORIES_CHANGED 0x20
#define VIEW_FILE_NAME_MOST            160

static const unsigned partOnePromptKindCategories[VIEW_PROMPT_KINDS] = {
    25, 26, 27, 28, 29, 30};
static const unsigned partTwoPromptKindCategories[VIEW_PROMPT_KINDS] = {
    27, 28, 29, 30, 30, 31};

static unsigned promptKindCategory(int k) {
    return VIEW_CATEGORY(global_partTwo ? partTwoPromptKindCategories[k]
                                        : partOnePromptKindCategories[k]);
}

struct PromptKindRule {
    int         kind;
    const char* prefix;
    const char* part;
};

static const PromptKindRule promptKindRules[] = {
    {0, "button-prompt/button-mash", nullptr},
    {1, "hud-weapon-cross/", "prompt"},
    {1, "hud-weapon-cross/", "button-hold"},
    {1, nullptr, "holdtocraft"},
    {1, nullptr, "holdtoswap"},
    {2, "hud-inspect/", nullptr},
    {3, "hud-lockpick/", nullptr},
    {4, "hud-minigames/", "prompt"},
    {4, "hud-minigames/", "stick-rotate"},
    {5, nullptr, "hud-reminder"},
};


struct Settings {
    int silenceLookPromptSound;
    int silenceHintPromptSound;
    int silenceTalkChime;
    int silenceAcceptClick;
    int removeObjectGlint;
    int removePromptSweep;
    int hideLookPrompt;
    int hideInteractPrompts;
    int hideConversationPrompts;
    int hideInspectPrompts;
    int hideJournalPrompts;
    int hideStealthKillPrompts;
    int hideGrabPrompts;
    int hideDodgePrompts;
    int hidePromptKind[VIEW_PROMPT_KINDS];
    int hideHud;
    int hudKey;
    int hudKeySecondary;
    int hideRow[VIEW_GAME_ROWS_MOST];
    int hideOwn[VIEW_OWN_ELEMENTS_MOST];
};

static volatile Settings global_set = {};

static const char* const promptKindKeys[VIEW_PROMPT_KINDS] = {
    "hideButtonMashPrompts", "hideWeaponCrossPrompts", "hideInspectHud",
    "hideLockPickPrompts", "hideMinigamePrompts", "hideReminders"};

static int readFlag(const char* section, const char* key) {
    return GetPrivateProfileIntA(section, key, 0, global_iniPath) != 0;
}

static int readKey(const char* key) {
    char text[32];
    GetPrivateProfileStringA("hud", key, "0", text, (DWORD)sizeof(text),
                             global_iniPath);
    char* end = nullptr;
    const unsigned long code = strtoul(text, &end, 16);
    const int number = end && end != text;
    if (text[0] && (!number || code >= 0xFF)) {
        writeLog("SETTINGS %s \"%s\" is not a key's virtual-key code in "
                 "hexadecimal, so it is not used", key, text);
        return 0;
    }
    return number ? (int)code : 0;
}

static void readSettings(void) {
    Settings s = {};
    s.silenceLookPromptSound = readFlag("sounds", "silenceLookPromptSound");
    s.silenceHintPromptSound = readFlag("sounds", "silenceHintPromptSound");
    s.silenceTalkChime = readFlag("sounds", "silenceTalkChime");
    s.silenceAcceptClick = readFlag("sounds", "silenceAcceptClick");
    s.removeObjectGlint = readFlag("effects", "removeObjectGlint");
    s.removePromptSweep = readFlag("effects", "removePromptSweep");
    s.hideLookPrompt = readFlag("prompts", "hideLookPrompt");
    s.hideInteractPrompts = readFlag("prompts", "hideInteractPrompts");
    s.hideConversationPrompts = readFlag("prompts", "hideConversationPrompts");
    s.hideInspectPrompts = readFlag("prompts", "hideInspectPrompts");
    s.hideJournalPrompts = global_partTwo && readFlag("prompts", "hideJournalPrompts");
    s.hideStealthKillPrompts = readFlag("prompts", "hideStealthKillPrompts");
    s.hideGrabPrompts = readFlag("prompts", "hideGrabPrompts");
    s.hideDodgePrompts = readFlag("prompts", "hideDodgePrompts");
    for (int k = 0; k < VIEW_PROMPT_KINDS; ++k)
        s.hidePromptKind[k] = readFlag("prompts", promptKindKeys[k]);
    const int hud = GetPrivateProfileIntA("hud", "hideHud", 0, global_iniPath);
    s.hideHud = hud < 0 || hud > 2 ? 0 : hud;
    s.hudKey = readKey("hudKey");
    s.hudKeySecondary = readKey("hudKeySecondary");
    for (int r = 0; r < global_gameRowCount; ++r)
        s.hideRow[r] = GetPrivateProfileIntA("hudElements", global_gameRows[r].key,
                                             global_gameRows[r].chosenAtFirst,
                                             global_iniPath) != 0;
    for (int e = 0; e < global_ownElementCount; ++e)
        s.hideOwn[e] = GetPrivateProfileIntA("hudElements", global_ownElements[e].key,
                                             1, global_iniPath) != 0;
    memcpy((void*)&global_set, &s, sizeof(s));
}

struct RenamedSetting {
    const char* section;
    const char* oldKey;
    const char* newKey;
};

static const RenamedSetting renamedSettings[] = {
    {"hudElements",          "weaponHud",            "weaponAndAmmoDisplay"},
    {"hudElements",          "threatDetection",      "damageIndicators"},
    {"hudElements",          "grapplePrompts",       "grabStrikePrompts"},
    {"hudElements",          "collectionText",       "pickUpNotifications"},
    {"hudElements",          "collectiblesTracking", "collectibleTracking"},
    {"switchedGameSettings", "weaponHud",            "weaponAndAmmoDisplay"},
    {"switchedGameSettings", "threatDetection",      "damageIndicators"},
    {"switchedGameSettings", "grapplePrompts",       "grabStrikePrompts"},
    {"switchedGameSettings", "collectionText",       "pickUpNotifications"},
    {"switchedGameSettings", "collectiblesTracking", "collectibleTracking"},
};

struct RetiredSetting {
    const char* section;
    const char* key;
    int         game;
};

static const RetiredSetting retiredSettings[] = {
    {"sounds",      "silenceInspectChime", 0},
    {"hudElements", "statusEffects",       1},
    {"hudElements", "noReturnOverlays",    1},
    {"hudElements", "currency",            1},
};

#define VIEW_LIST_KEY       "hiddenElements"
#define VIEW_LIST_TEXT_MOST 2048

static void writeSetting(const char* section, const char* key,
                         const char* value) {
    if (WritePrivateProfileStringA(section, key, value, global_iniPath)) return;
    const DWORD error = GetLastError();
    writeLog("SETTINGS [%s] %s could not be %s %s (Windows error %lu)", section,
             key, value ? "written to" : "taken out of", global_iniPath, error);
}

static void updateOldSettings(void) {
    char value[512];
    int changed = 0;
    for (const RenamedSetting& r : renamedSettings) {
        if (settingIsPresent(global_iniPath, r.section, r.oldKey) <= 0) continue;
        if (settingIsPresent(global_iniPath, r.section, r.newKey) == 0) {
            GetPrivateProfileStringA(r.section, r.oldKey, "", value,
                                     (DWORD)sizeof(value), global_iniPath);
            writeSetting(r.section, r.newKey, value);
        }
        writeSetting(r.section, r.oldKey, nullptr);
        changed = 1;
    }
    const int game = global_partTwo ? 2 : 1;
    for (const RetiredSetting& r : retiredSettings) {
        if ((r.game && r.game != game)
            || settingIsPresent(global_iniPath, r.section, r.key) <= 0)
            continue;
        writeSetting(r.section, r.key, nullptr);
        changed = 1;
    }
    if (!changed) return;
    char list[VIEW_LIST_TEXT_MOST];
    list[0] = 0;
    const int rows = global_gameRowCount;
    for (int i = 0; i < rows + global_ownElementCount; ++i) {
        const char* key = i < rows ? global_gameRows[i].key
                                   : global_ownElements[i - rows].key;
        const int fallback = i < rows ? global_gameRows[i].chosenAtFirst : 1;
        if (!GetPrivateProfileIntA("hudElements", key, fallback, global_iniPath))
            continue;
        if (list[0]) strcat_s(list, ", ");
        strcat_s(list, key);
    }
    writeSetting("hudElements", VIEW_LIST_KEY, list);
}

#define VIEW_SETTINGS_LOOK_EVERY_MS 250u

static FILETIME global_iniReadAt;
static FILETIME global_iniSettlingAt;
static int      global_iniSettling = 0;
static DWORD    global_lastLookAt = 0;

static int iniWrittenAt(FILETIME* out) {
    WIN32_FILE_ATTRIBUTE_DATA about;
    if (!GetFileAttributesExA(global_iniPath, GetFileExInfoStandard, &about))
        return 0;
    *out = about.ftLastWriteTime;
    return 1;
}

static int sameTime(const FILETIME* a, const FILETIME* b) {
    return a->dwLowDateTime  == b->dwLowDateTime
        && a->dwHighDateTime == b->dwHighDateTime;
}

static void lookForNewSettings(void) {
    const DWORD now = GetTickCount();
    if (now - global_lastLookAt < VIEW_SETTINGS_LOOK_EVERY_MS) return;
    global_lastLookAt = now;

    FILETIME written;
    if (!iniWrittenAt(&written)) return;
    if (sameTime(&written, &global_iniReadAt)) {
        global_iniSettling = 0;
        return;
    }
    if (!global_iniSettling || !sameTime(&written, &global_iniSettlingAt)) {
        global_iniSettlingAt = written;
        global_iniSettling = 1;
        return;
    }
    global_iniReadAt = written;
    global_iniSettling = 0;
    readSettings();
}


static void lookSoundHook(void* registers, void*) {
    const uint64_t prompt = loaderHookRegister(registers,
                                               global_parts->promptRegister);
    unsigned char hint = 0;
    if (!readByte(prompt + global_parts->hintFlag, &hint)) return;
    if (hint ? global_set.silenceHintPromptSound
             : global_set.silenceLookPromptSound)
        writeByte(prompt + global_parts->playedFlag, 1);
}

#define VIEW_SHIMMER_RECORD_BYTES 0x40
static const uint8_t zeroBlock[VIEW_DEFINITION_SOUND + 8] = {};
static_assert(sizeof(zeroBlock) >= VIEW_SHIMMER_RECORD_BYTES,
              "the zero block must cover a shimmer-settings record");

static uint64_t global_chimeId = 0;

static int soundIsChime(uint64_t sound) {
    if (!sound) return 0;
    if (sound == global_chimeId) return 1;
    return sound >= VIEW_SMALLEST_POINTER && sound <= VIEW_LARGEST_POINTER
        && textHolds(sound, "sfx-hud-conversation-option")
        && !textHolds(sound, "sfx-hud-conversation-option-");
}

static void chimeHook(void* registers, void*) {
    if (!global_set.silenceTalkChime) return;
    const uint64_t definition = loaderHookRegister(registers, LOADER_REGISTER_RAX);
    uint64_t sound = 0;
    if (!readQword(definition + VIEW_DEFINITION_SOUND, &sound)
        || !soundIsChime(sound))
        return;
    loaderHookSetRegister(registers, LOADER_REGISTER_RAX,
                          (uint64_t)(uintptr_t)zeroBlock);
}

static void clickHook(void* registers, void*) {
    if (!global_set.silenceAcceptClick) return;
    const uint64_t definition = loaderHookRegister(registers, LOADER_REGISTER_RDX);
    unsigned char interacted = 0;
    if (readByte(definition + global_parts->clickInteracted, &interacted)
        && interacted)
        loaderHookSetRegister(registers, global_parts->clickRegister, 0);
}


#define VIEW_PROMPT_CLASSES      4
#define VIEW_PROMPT_CONVERSATION 0
#define VIEW_PROMPT_INSPECT      1
#define VIEW_PROMPT_JOURNAL      2
#define VIEW_PROMPT_INTERACT     3
#define VIEW_ICON_PATH_MOST      96

struct PromptClassIcon {
    int         promptClass;
    const char* name;
};

static const PromptClassIcon promptClassIcons[] = {
    {VIEW_PROMPT_CONVERSATION, "dialogue"},
    {VIEW_PROMPT_CONVERSATION, "dialogue-right"},
    {VIEW_PROMPT_INSPECT,      "investigate"},
    {VIEW_PROMPT_INSPECT,      "eye"},
    {VIEW_PROMPT_INSPECT,      "translation-prompt"},
    {VIEW_PROMPT_JOURNAL,      "journal-icon"},
    {VIEW_PROMPT_JOURNAL,      "journal-checkmark"},
};

struct LastPrompt {
    uint64_t definitionId;
    int      promptClass;
    int      hidden;
    char     actionIcon[VIEW_ICON_PATH_MOST];
};

static volatile LONG global_promptClassSeen[VIEW_PROMPT_CLASSES] = {};
static volatile LONG global_promptClassHidden[VIEW_PROMPT_CLASSES] = {};
static SRWLOCK       global_lastPromptLock = SRWLOCK_INIT;
static LastPrompt    global_lastPrompt = {0, VIEW_PROMPT_CLASSES, 0, {}};

static int readText(uint64_t address, char* out, size_t room) {
    size_t length = 0;
    for (; length + 1 < room; ++length) {
        unsigned char byte = 0;
        if (!readByte(address + length, &byte)) {
            out[0] = 0;
            return 0;
        }
        if (!byte) break;
        out[length] = (char)byte;
    }
    out[length] = 0;
    return 1;
}

static int promptClassOfIcon(const char* path) {
    const char* slash = strrchr(path, '/');
    const char* name = slash ? slash + 1 : path;
    const char* dot = strchr(name, '.');
    const size_t length = dot ? (size_t)(dot - name) : strlen(name);
    for (const PromptClassIcon& icon : promptClassIcons)
        if (strlen(icon.name) == length && strncmp(icon.name, name, length) == 0)
            return icon.promptClass;
    return VIEW_PROMPT_INTERACT;
}

static int promptClassSettingOn(int promptClass) {
    switch (promptClass) {
        case VIEW_PROMPT_CONVERSATION: return global_set.hideConversationPrompts;
        case VIEW_PROMPT_INSPECT:      return global_set.hideInspectPrompts;
        case VIEW_PROMPT_JOURNAL:      return global_set.hideJournalPrompts;
        default:                       return global_set.hideInteractPrompts;
    }
}

static void promptClassHook(void* registers, void*) {
    const GameParts* p = global_parts;
    const uint64_t icon = loaderHookRegister(registers, LOADER_REGISTER_RBX);
    uint64_t actionIcon = 0, definitionId = 0;
    char path[VIEW_ICON_PATH_MOST] = {};
    if (readQword(icon + p->iconActionIcon, &actionIcon) && actionIcon)
        readText(actionIcon, path, sizeof(path));
    const int promptClass = promptClassOfIcon(path);
    const int hidden = promptClassSettingOn(promptClass)
        && loaderHookSetRegister(registers, LOADER_REGISTER_RAX,
                                 (uint64_t)(uintptr_t)zeroBlock
                                 - p->interactPromptsPlace);
    InterlockedIncrement(&global_promptClassSeen[promptClass]);
    if (hidden) InterlockedIncrement(&global_promptClassHidden[promptClass]);
    readQword(icon + p->iconDefinitionId, &definitionId);
    AcquireSRWLockExclusive(&global_lastPromptLock);
    global_lastPrompt.definitionId = definitionId;
    global_lastPrompt.promptClass = promptClass;
    global_lastPrompt.hidden = hidden;
    memcpy(global_lastPrompt.actionIcon, path, sizeof(path));
    ReleaseSRWLockExclusive(&global_lastPromptLock);
}


#define VIEW_DISABLE_SOURCE 2
#define VIEW_PER_FRAME_SET(source) (4u * (source))

static uint64_t global_managerPointer = 0;
static uint64_t global_disableCategories = 0;
static uint64_t global_ownSetOffset = 0;
static int      global_hudHidden = 0;
static int      global_keyWasDown = 0;
static int      global_disableFaulted = 0;

static int gameWindowInFront(void) {
    HWND front = GetForegroundWindow();
    if (!front) return 0;
    DWORD process = 0;
    GetWindowThreadProcessId(front, &process);
    return process == GetCurrentProcessId();
}

static int keyIsDown(int key) {
    if (key <= 0 || key > 0xFF) return 0;
    if (global_partOne) {
        unsigned char state = 0;
        return readByte(global_moduleBase + global_parts->keyboardStateAt
                            + (uint64_t)key, &state)
            && (state & 0x80) != 0;
    }
    return gameWindowInFront() && (GetAsyncKeyState(key) & 0x8000) != 0;
}


#define VIEW_OPTION_SETTER_SLOT 0x58
#define VIEW_GROUNDED           5
#define VIEW_ROW_OFFERED        1
#define VIEW_ROWS_ASK_EVERY_MS  250u

typedef void (*OptionSetFn)(void* source, int value, uint64_t, uint64_t);
typedef unsigned int* (*OptionAddressFn)(void* source, uint64_t);
typedef int (*OptionAvailableFn)(void* source);

static const char* const switchedSection = "switchedGameSettings";

static uint64_t global_optionSource[8] = {};
static uint64_t global_optionSetter = 0;
static uint64_t global_optionAddress = 0;
static uint64_t global_optionAvailable = 0;
static uint64_t global_gameInfoPointer = 0;
static unsigned global_difficultyAt = 0;
static int      global_optionsFound = 0;
static int      global_optionsFaulted = 0;

static int      global_switchedOff[VIEW_GAME_SETTINGS_MOST] = {};

static volatile LONG global_owed[VIEW_GAME_SETTINGS_MOST] = {};
static uint64_t global_optionId[VIEW_GAME_SETTINGS_MOST] = {};
static uint64_t global_rowId[VIEW_GAME_ROWS_MOST] = {};
static int      global_rowOffered[VIEW_GAME_ROWS_MOST] = {};
static int      global_rowsAsked = 0;
static DWORD    global_rowsAskedAt = 0;
static unsigned global_rowsWanted = 0;
static int      global_grounded = 0;
static volatile LONG global_settingSwitches = 0;

static SRWLOCK        global_owedLock = SRWLOCK_INIT;
static volatile DWORD global_owedLockThread = 0;
static int            global_settingsReadsRunning = 0;

static void lockOwed(void) {
    AcquireSRWLockExclusive(&global_owedLock);
    global_owedLockThread = GetCurrentThreadId();
}

static void unlockOwed(void) {
    global_owedLockThread = 0;
    ReleaseSRWLockExclusive(&global_owedLock);
}

static unsigned int* optionValueAt(int setting) {
    global_optionSource[1] = global_optionId[setting];
    unsigned int* at = nullptr;
    int ok = 1;
    VIEW_GUARD_TRY {
        at = ((OptionAddressFn)global_optionAddress)(global_optionSource, 0);
    } VIEW_GUARD_EXCEPT { ok = 0; }
    if (ok) return at;
    global_optionsFaulted = 1;
    writeLog("HUD the game's options faulted when asked where its %s "
             "setting is kept, so Can't Deny That View leaves the game's HUD "
             "settings alone until the game is started again",
             global_gameSettings[setting].option);
    return nullptr;
}

static int readOption(int setting, unsigned int* value) {
    const unsigned int* at = optionValueAt(setting);
    return at && readDword((uint64_t)(uintptr_t)at, value);
}

static int setOption(int setting, unsigned int value) {
    global_optionSource[1] = global_optionId[setting];
    int ok = 1;
    VIEW_GUARD_TRY {
        ((OptionSetFn)global_optionSetter)(global_optionSource, (int)value, 0, 0);
    } VIEW_GUARD_EXCEPT { ok = 0; }
    if (!ok) {
        global_optionsFaulted = 1;
        writeLog("HUD the game's options faulted when its %s setting was "
                 "changed, so Can't Deny That View leaves the game's HUD "
                 "settings alone until the game is started again",
                 global_gameSettings[setting].option);
        return 0;
    }
    InterlockedIncrement(&global_settingSwitches);
    return 1;
}

static void oweOption(int setting, LONG value) {
    InterlockedExchange(&global_owed[setting], value);
}

static int           global_settingPlace[VIEW_GAME_SETTINGS_MOST] = {};
static volatile LONG global_placesReady = 0;

static int workOutPlaces(void) {
    uint64_t gameInfo = 0;
    if (!global_settingsCode || !readQword(global_gameInfoPointer, &gameInfo)
        || !gameInfo)
        return 0;
    const uint64_t last = global_settingsCode->copyBytes - sizeof(unsigned int);
    char outside[1024];
    outside[0] = 0;
    for (int s = 0; s < global_gameSettingCount; ++s) {
        const uint64_t at = (uint64_t)(uintptr_t)optionValueAt(s);
        if (global_optionsFaulted) return 0;
        if (at >= gameInfo && at - gameInfo <= last) {
            global_settingPlace[s] = (int)(at - gameInfo);
            continue;
        }
        global_settingPlace[s] = -1;
        if (outside[0]) strcat_s(outside, ", ");
        strcat_s(outside, global_gameSettings[s].option);
    }
    if (outside[0])
        writeLog("HUD the game keeps these settings outside the part of its game "
                 "information that its settings writer reads: %s; so a save written "
                 "while Can't Deny That View has one of them switched off holds "
                 "0 for it, and a save loaded meanwhile puts its value into "
                 "effect", outside);
    InterlockedExchange(&global_placesReady, 1);
    return 1;
}

static LONG          global_oldOwed[VIEW_GAME_SETTINGS_MOST] = {};
static int           global_oldOwedPending = 0;
static int           global_readerHooked = 0;
static volatile LONG global_settingsReadSeen = 0;

static void readOldOwedValues(void) {
    char names[4096];
    const DWORD length = GetPrivateProfileSectionNamesA(names, (DWORD)sizeof(names),
                                                        global_iniPath);
    int present = 0;
    for (const char* name = names; name < names + length && *name;
         name += strlen(name) + 1)
        if (_stricmp(name, switchedSection) == 0) present = 1;
    if (!present) return;
    for (int s = 0; s < global_gameSettingCount; ++s)
        global_oldOwed[s] = (LONG)GetPrivateProfileIntA(switchedSection,
                                                        global_gameSettings[s].key, 0,
                                                        global_iniPath);
    global_oldOwedPending = 1;
}

static int putBackOldOwedValues(void) {
    int left = 0;
    for (int s = 0; s < global_gameSettingCount; ++s) {
        const LONG value = global_oldOwed[s];
        if (!value) continue;
        int done = 1;
        lockOwed();
        if (global_settingsReadsRunning) {
            unlockOwed();
            return 1;
        }
        if (global_switchedOff[s]) {
            if (!global_owed[s]) oweOption(s, value);
        } else {
            unsigned int now = 0;
            if (!readOption(s, &now)) done = 0;
            else if (!now && !setOption(s, (unsigned int)value)) done = 0;
        }
        unlockOwed();
        if (global_optionsFaulted) return 0;
        if (done) global_oldOwed[s] = 0;
        else ++left;
    }
    if (left) return 1;
    global_oldOwedPending = 0;
    if (!WritePrivateProfileStringA(switchedSection, nullptr, nullptr, global_iniPath)) {
        const DWORD error = GetLastError();
        writeLog("SETTINGS [%s] could not be taken out of %s (Windows error %lu), "
                 "so its values are put back again when the game is started again",
                 switchedSection, global_iniPath, error);
    }
    return 1;
}

static int gameIsGrounded(void) {
    uint64_t gameInfo = 0;
    unsigned int difficulty = 0;
    return readQword(global_gameInfoPointer, &gameInfo) && gameInfo
        && readDword(gameInfo + global_difficultyAt, &difficulty)
        && difficulty == VIEW_GROUNDED;
}

static uint64_t global_noReturnAt = 0;
static uint64_t global_runKindAt = 0;

static int dailyRunNow(void) {
    if (global_partOne) return 0;
    unsigned char noReturn = 0;
    unsigned int runKind = 0;
    if (!global_noReturnAt || !readByte(global_noReturnAt, &noReturn)
        || !readDword(global_runKindAt, &runKind))
        return 1;
    return noReturn && runKind == VIEW_RUN_KIND_DAILY;
}

#define VIEW_GROUNDED_ASK_EVERY_MS 250u
#define VIEW_GROUNDED_PARTS        0xFu

typedef unsigned int (*GroundedPartsShownFn)(void);
typedef int (*GroundedHudShownFn)(void);

static unsigned global_groundedPartsShown = 0;
static int      global_groundedAsked = 0;
static DWORD    global_groundedAskedAt = 0;
static int      global_groundedAskFaulted = 0;

static unsigned youCantStopThisPartsShown(void) {
    if (global_groundedAskFaulted) return 0;
    const DWORD now = GetTickCount();
    if (global_groundedAsked
        && now - global_groundedAskedAt < VIEW_GROUNDED_ASK_EVERY_MS)
        return global_groundedPartsShown;
    global_groundedAsked = 1;
    global_groundedAskedAt = now;
    global_groundedPartsShown = 0;
    const HMODULE module = GetModuleHandleA("you_cant_stop_this.dll");
    if (!module) return 0;
    const GroundedPartsShownFn askParts = (GroundedPartsShownFn)
        GetProcAddress(module, "YouCantStopThisHudPartsShown");
    const GroundedHudShownFn askHud = askParts ? nullptr : (GroundedHudShownFn)
        GetProcAddress(module, "YouCantStopThisHudShown");
    if (!askParts && !askHud) return 0;
    unsigned parts = 0;
    int ok = 1;
    VIEW_GUARD_TRY {
        if (askParts) parts = askParts();
        else if (askHud() == 1) parts = VIEW_GROUNDED_PARTS;
    } VIEW_GUARD_EXCEPT { ok = 0; }
    if (!ok) {
        global_groundedAskFaulted = 1;
        writeLog("HUD You Can't Stop This's %s faulted, so on Grounded "
                 "Can't Deny That View no longer switches off the Health and "
                 "Weapon, Health Bar, Weapon and Ammo Display, Status Effects "
                 "and Grab/Strike Prompts settings unless the game offers "
                 "their rows, until the game is started again",
                 askParts ? "YouCantStopThisHudPartsShown"
                          : "YouCantStopThisHudShown");
        return 0;
    }
    global_groundedPartsShown = parts & VIEW_GROUNDED_PARTS;
    return global_groundedPartsShown;
}

static int rowOfferedByGame(int r) {
    global_optionSource[1] = global_rowId[r];
    int answer = 0, ok = 1;
    VIEW_GUARD_TRY {
        answer = ((OptionAvailableFn)global_optionAvailable)(global_optionSource);
    } VIEW_GUARD_EXCEPT { ok = 0; }
    if (ok) return answer == VIEW_ROW_OFFERED;
    global_optionAvailable = 0;
    writeLog("HUD the game's options faulted when asked whether its %s row "
             "can be changed, so until the game is started again "
             "Can't Deny That View switches the game's HUD settings off "
             "whether or not the game locks their rows, but for the rows "
             "Grounded locks",
             global_gameRows[r].option);
    return 0;
}

static void askRows(void) {
    const DWORD now = GetTickCount();
    if (global_rowsAsked && now - global_rowsAskedAt < VIEW_ROWS_ASK_EVERY_MS)
        return;
    global_rowsAsked = 1;
    global_rowsAskedAt = now;
    const int daily = dailyRunNow();
    if (daily) global_groundedPartsShown = 0;
    const unsigned shown =
        global_grounded && !daily ? youCantStopThisPartsShown() : 0;
    for (int r = 0; r < global_gameRowCount; ++r) {
        const unsigned locked = global_rowLockedOnGrounded[r];
        if (!locked && global_rowOffered[r]) {
            int allOff = 1;
            for (int s = 0; s < global_gameSettingCount; ++s)
                if ((global_rowSwitches[r] >> s & 1u) && !global_switchedOff[s])
                    allOff = 0;
            if (allOff) continue;
        }
        const int byYouCantStopThis = global_grounded && locked
                                   && (shown & locked) == locked;
        int offered = 0;
        if (global_optionAvailable) offered = rowOfferedByGame(r);
        if (!global_optionAvailable)
            offered = !(global_grounded && locked);
        global_rowOffered[r] = offered || byYouCantStopThis;
    }
}

static unsigned rowsWanted(int hidden) {
    unsigned rows = 0;
    if (hidden)
        for (int r = 0; r < global_gameRowCount; ++r)
            if (global_set.hideRow[r]) rows |= 1u << r;
    const int on[VIEW_PROMPT_SETTINGS_WITH_ROWS] = {
        global_set.hideInteractPrompts, global_set.hideGrabPrompts,
        global_set.hideDodgePrompts};
    for (int k = 0; k < VIEW_PROMPT_SETTINGS_WITH_ROWS; ++k)
        if (on[k]) rows |= global_promptSettingRows[k];
    return rows;
}

static int switchSettingOff(int s) {
    unsigned int now = 0;
    if (!readOption(s, &now)) return !global_optionsFaulted;
    if (now) {
        oweOption(s, (LONG)now);
        if (!setOption(s, 0)) {
            oweOption(s, 0);
            return 0;
        }
    }
    global_switchedOff[s] = 1;
    return 1;
}

static int putSettingBack(int s) {
    const LONG owed = global_owed[s];
    if (owed) {
        unsigned int now = 0;
        if (!readOption(s, &now)) return !global_optionsFaulted;
        if (!now && !setOption(s, (unsigned int)owed)) return 0;
        oweOption(s, 0);
    }
    global_switchedOff[s] = 0;
    return 1;
}

static void switchGameSettings(int hidden) {
    if (!global_optionsFound || global_optionsFaulted) return;
    if (!global_placesReady && !workOutPlaces()) return;
    global_grounded = gameIsGrounded();
    if (global_oldOwedPending && (!global_readerHooked || global_settingsReadSeen)
        && !putBackOldOwedValues())
        return;
    const unsigned rows = rowsWanted(hidden);
    if (rows & ~global_rowsWanted) global_rowsAsked = 0;
    global_rowsWanted = rows;
    unsigned want = 0;
    if (hidden || rows) {
        askRows();
        for (int r = 0; r < global_gameRowCount; ++r)
            if ((rows >> r & 1u) && global_rowOffered[r])
                want |= global_rowSwitches[r];
    } else {
        global_rowsAsked = 0;
    }
    for (int s = 0; s < global_gameSettingCount; ++s) {
        const int wanted = (want >> s & 1u) != 0;
        if (wanted == (global_switchedOff[s] != 0)) continue;
        lockOwed();
        if (global_settingsReadsRunning) {
            unlockOwed();
            return;
        }
        const int ok = wanted ? switchSettingOff(s) : putSettingBack(s);
        unlockOwed();
        if (!ok) return;
    }
}


#define VIEW_SETTINGS_COPIES 16

static volatile LONG64 global_copyKey[VIEW_SETTINGS_COPIES] = {};
static __declspec(align(64)) uint8_t
    global_settingsCopy[VIEW_SETTINGS_COPIES][VIEW_SETTINGS_COPY_MOST_BYTES];
static volatile LONG global_copiesFullSaid = 0;
static volatile LONG global_copyFailedSaid = 0;


static uint64_t hookStackPointer(void* registers) {
    return (uint64_t)(uintptr_t)registers + 8ull * LOADER_REGISTER_COUNT;
}

static int isGameInfo(uint64_t value) {
    uint64_t gameInfo = 0;
    return value && readQword(global_gameInfoPointer, &gameInfo) && gameInfo == value;
}

static int claimCopy(uint64_t key) {
    for (int i = 0; i < VIEW_SETTINGS_COPIES; ++i)
        if ((uint64_t)global_copyKey[i] == key) return i;
    for (int i = 0; i < VIEW_SETTINGS_COPIES; ++i)
        if (InterlockedCompareExchange64(&global_copyKey[i], (LONG64)key, 0) == 0)
            return i;
    return -1;
}

static void settingsWriteHook(void* registers, void*) {
    if (!global_placesReady) return;
    const SettingsCode* c = global_settingsCode;
    const uint64_t gameInfo = loaderHookRegister(registers, c->writerRegister);
    if (!isGameInfo(gameInfo)) return;
    LONG before[VIEW_GAME_SETTINGS_MOST];
    for (int s = 0; s < global_gameSettingCount; ++s) before[s] = global_owed[s];
    const int slot = claimCopy(hookStackPointer(registers));
    if (slot < 0) {
        if (!InterlockedExchange(&global_copiesFullSaid, 1))
            writeLog("HUD more than %d of the game's settings writes ran at once, so "
                     "a save or the profile written then holds 0 for the settings "
                     "Can't Deny That View has switched off", VIEW_SETTINGS_COPIES);
        return;
    }
    uint8_t* copy = global_settingsCopy[slot];
    int ok = 1;
    MemoryBarrier();
    VIEW_GUARD_TRY { memcpy(copy, (const void*)(uintptr_t)gameInfo, c->copyBytes); }
    VIEW_GUARD_EXCEPT { ok = 0; }
    MemoryBarrier();
    if (ok) {
        for (int s = 0; s < global_gameSettingCount; ++s) {
            const int place = global_settingPlace[s];
            const LONG after = global_owed[s];
            const LONG owed = after ? after : before[s];
            if (place < 0 || !owed) continue;
            unsigned int* value = (unsigned int*)(copy + place);
            if (!*value) *value = (unsigned int)owed;
        }
        ok = loaderHookSetRegister(registers, c->writerRegister,
                                   (uint64_t)(uintptr_t)copy);
    }
    if (ok) return;
    InterlockedExchange64(&global_copyKey[slot], 0);
    if (!InterlockedExchange(&global_copyFailedSaid, 1))
        writeLog("HUD the game information could not be copied for a write of the "
                 "game's settings, so a save or the profile written then holds 0 for "
                 "the settings Can't Deny That View has switched off");
}

static void settingsWriteEndHook(void* registers, void*) {
    const uint64_t key = hookStackPointer(registers);
    for (int i = 0; i < VIEW_SETTINGS_COPIES; ++i)
        if ((uint64_t)global_copyKey[i] == key)
            InterlockedExchange64(&global_copyKey[i], 0);
}

static void settingsReadStartHook(void* registers, void*) {
    const uint64_t gameInfo = loaderHookRegister(registers,
                                                 global_settingsCode->readerRegister);
    const int nested = global_owedLockThread == GetCurrentThreadId();
    if (!nested) lockOwed();
    ++global_settingsReadsRunning;
    if (global_placesReady && isGameInfo(gameInfo))
        for (int s = 0; s < global_gameSettingCount; ++s) {
            const int place = global_settingPlace[s];
            const LONG owed = global_owed[s];
            unsigned int now = 0;
            if (!global_switchedOff[s] || place < 0 || !owed
                || !readDword(gameInfo + (uint64_t)place, &now) || now)
                continue;
            writeDword(gameInfo + (uint64_t)place, (unsigned int)owed);
        }
    if (!nested) unlockOwed();
}

static void settingsReadHook(void* registers, void*) {
    const uint64_t gameInfo = loaderHookRegister(registers,
                                                 global_settingsCode->readerRegister);
    const int nested = global_owedLockThread == GetCurrentThreadId();
    if (!nested) lockOwed();
    if (global_settingsReadsRunning) --global_settingsReadsRunning;
    if (isGameInfo(gameInfo)) {
        InterlockedExchange(&global_settingsReadSeen, 1);
        if (global_placesReady)
            for (int s = 0; s < global_gameSettingCount; ++s) {
                const int place = global_settingPlace[s];
                unsigned int loaded = 0;
                if (!global_switchedOff[s] || place < 0
                    || !readDword(gameInfo + (uint64_t)place, &loaded))
                    continue;
                oweOption(s, (LONG)loaded);
                if (loaded) writeDword(gameInfo + (uint64_t)place, 0);
            }
    }
    if (!nested) unlockOwed();
}


static volatile LONG global_promptsTagged[VIEW_PROMPT_KINDS] = {};

static int promptKindOfFile(const char* name) {
    if (!name[0]) return -1;
    const int rules = (int)(sizeof(promptKindRules) / sizeof(promptKindRules[0]));
    for (int i = 0; i < rules; ++i) {
        const PromptKindRule* rule = &promptKindRules[i];
        if (rule->prefix && strncmp(name, rule->prefix, strlen(rule->prefix)) != 0)
            continue;
        if (rule->part && !strstr(name, rule->part)) continue;
        return rule->kind;
    }
    return -1;
}

static void spawnHook(void* registers, void*) {
    int any = 0;
    for (int k = 0; k < VIEW_PROMPT_KINDS; ++k)
        if (global_set.hidePromptKind[k]) any = 1;
    if (!any) return;
    const uint64_t entry = loaderHookRegister(registers, LOADER_REGISTER_R13);
    char name[VIEW_FILE_NAME_MOST];
    size_t length = 0;
    for (; length + 1 < sizeof(name); ++length) {
        unsigned char byte = 0;
        if (!readByte(entry + length, &byte)) return;
        if (!byte) break;
        name[length] = (char)byte;
    }
    name[length] = 0;
    const int kind = promptKindOfFile(name);
    if (kind < 0 || !global_set.hidePromptKind[kind]) return;
    const GameParts* p = global_parts;
    const uint64_t widget = loaderHookRegister(registers, p->spawnRootRegister);
    const unsigned spare = promptKindCategory(kind);
    unsigned int own = 0;
    unsigned char flags = 0;
    if (!readDword(widget + p->widgetOwnCategories, &own)
        || !writeDword(widget + p->widgetOwnCategories, own | spare))
        return;
    if (readByte(widget + p->widgetFlags, &flags))
        writeByte(widget + p->widgetFlags,
                  (unsigned char)(flags | VIEW_WIDGET_CATEGORIES_CHANGED));
    InterlockedIncrement(&global_promptsTagged[kind]);
}


static unsigned global_categoriesDisabled = 0;
static int      global_lastHidden = 0;

static int hudIsHidden(void) {
    const int hud = global_set.hideHud;
    if (hud == 2) {
        const int down = keyIsDown(global_set.hudKey)
                      || keyIsDown(global_set.hudKeySecondary);
        if (down && !global_keyWasDown) global_hudHidden = !global_hudHidden;
        global_keyWasDown = down;
    } else {
        global_hudHidden = 0;
        global_keyWasDown = 0;
    }
    return hud == 1 || (hud == 2 && global_hudHidden);
}

static unsigned categoriesToHide(int hidden) {
    const GameParts* p = global_parts;
    unsigned bits = 0;
    if (hidden)
        for (int e = 0; e < global_ownElementCount; ++e)
            if (global_set.hideOwn[e]) bits |= global_ownElements[e].categories;
    if (global_set.hideLookPrompt) bits |= p->lookCategory;
    if (global_set.hideStealthKillPrompts) bits |= p->stealthKillCategory;
    for (int k = 0; k < VIEW_PROMPT_KINDS; ++k)
        if (global_set.hidePromptKind[k]) bits |= promptKindCategory(k);
    return bits;
}

static void frameHook(void*, void*) {
    const int hidden = hudIsHidden();
    global_lastHidden = hidden;
    switchGameSettings(hidden);
    const unsigned bits = categoriesToHide(hidden);
    global_categoriesDisabled = bits;
    if (global_disableFaulted) return;
    uint64_t manager = 0;
    if (!readQword(global_managerPointer, &manager) || !manager) return;
    if (!bits) {
        unsigned int held = 0;
        if (!readDword(manager + global_ownSetOffset, &held) || !held) return;
    }
    int ok = 1;
    VIEW_GUARD_TRY {
        ((DisableCategoriesFn)global_disableCategories)(
            manager, bits, VIEW_DISABLE_SOURCE);
    } VIEW_GUARD_EXCEPT { ok = 0; }
    if (!ok) {
        global_disableFaulted = 1;
        writeLog("HUD the game's disable of interface categories faulted, so "
                 "no interface element or prompt is hidden until the game is "
                 "started again");
    }
}


static volatile LONG global_glintZeroed = 0;

static void glintHook(void* registers, void*) {
    if (!global_set.removeObjectGlint) return;
    loaderHookSetRegister(registers, global_parts->glintRegister,
                          (uint64_t)(uintptr_t)zeroBlock);
    InterlockedIncrement(&global_glintZeroed);
}

#define VIEW_SHADER_PARAMETER_ARGUMENTS 3
#define VIEW_ARGUMENT_BYTES             8

static uint64_t global_shimmerIntensityId = 0;
static volatile LONG global_shineZeroed = 0;

static void shaderParameterHook(void* registers, void*) {
    if (!global_set.removeObjectGlint) return;
    const uint64_t count = loaderHookRegister(registers, LOADER_REGISTER_RDX);
    const uint64_t arguments = loaderHookRegister(registers, LOADER_REGISTER_R8);
    uint64_t name = 0;
    if ((unsigned int)count < VIEW_SHADER_PARAMETER_ARGUMENTS
        || !readQword(arguments + VIEW_ARGUMENT_BYTES, &name)
        || name != global_shimmerIntensityId)
        return;
    if (writeDword(arguments + 2 * VIEW_ARGUMENT_BYTES, 0))
        InterlockedIncrement(&global_shineZeroed);
}

static uint64_t global_shimmerAnimationId = 0;
static uint64_t global_offAnimationId = 0;
static uint64_t global_specialStyleId = 0;
static volatile LONG global_sweepsRemoved = 0;
static volatile LONG global_sweepLayersHidden = 0;

static void sweepVisibilityHook(void* registers, void*) {
    if (!global_set.removePromptSweep) return;
    loaderHookSetRegister(registers, LOADER_REGISTER_RDX, 0);
    InterlockedIncrement(&global_sweepsRemoved);
}

static void sweepAnimationHook(void* registers, void*) {
    if (!global_set.removePromptSweep) return;
    if (loaderHookRegister(registers, LOADER_REGISTER_RDX) == global_shimmerAnimationId
        && loaderHookSetRegister(registers, LOADER_REGISTER_RDX, global_offAnimationId))
        InterlockedIncrement(&global_sweepsRemoved);
}

typedef void (*SetVisibleFn)(uint64_t widget, unsigned char shown);

static int global_sweepHideFaulted = 0;

static void sweepHideHook(void* registers, void*) {
    if (!global_set.removePromptSweep || global_sweepHideFaulted) return;
    const uint64_t frame = loaderHookRegister(registers, LOADER_REGISTER_RBP);
    uint64_t style = 0, layer = 0, methods = 0, visible = 0;
    if (!readQword(frame + VIEW_PART_TWO_STYLE_AT, &style)
        || style != global_specialStyleId
        || !readQword(frame + VIEW_PART_TWO_LAYER_AT, &layer) || !layer
        || !readQword(layer, &methods)
        || !readQword(methods + VIEW_PART_TWO_LAYER_VISIBLE, &visible)
        || !inCode(visible))
        return;
    int ok = 1;
    VIEW_GUARD_TRY {
        ((SetVisibleFn)visible)(layer, 0);
    } VIEW_GUARD_EXCEPT { ok = 0; }
    if (ok) {
        InterlockedIncrement(&global_sweepLayersHidden);
        return;
    }
    global_sweepHideFaulted = 1;
    writeLog("HUD hiding a special prompt's light sweep layer faulted, so "
             "removePromptSweep only stops the sweep's animation until the "
             "game is started again");
}


static void gameTick(void*, void*) {
    lookForNewSettings();
}


static void notFound(const char* what, const char* settings) {
    writeLog("%s was not found in %s where expected, so %s stay%s off", what,
             global_parts->game, settings,
             strchr(settings, ',') || strstr(settings, " and ") ? "" : "s");
}

static int hookAt(const char* name, uint64_t rva, const char* bytes,
                  LoaderHookCallback callback, const char* what,
                  const char* settings) {
    const uint64_t address = global_moduleBase + rva;
    if (!codeMatches(address, bytes)) {
        notFound(what, settings);
        return 0;
    }
    if (!loaderHookAddress(name, address, callback, nullptr)) {
        writeLog("the loader refused the hook on %s, so %s stay%s off", what,
                 settings,
                 strchr(settings, ',') || strstr(settings, " and ") ? "" : "s");
        return 0;
    }
    return 1;
}

static int placePromptClassHook(void) {
    const GameParts* p = global_parts;
    const char* const instead = global_partOne
        ? "hideConversationPrompts and hideInspectPrompts stay off, and "
          "hideInteractPrompts switches off the game's own Interact Prompts "
          "setting, which also hides conversation and inspect prompts"
        : "hideConversationPrompts, hideInspectPrompts and hideJournalPrompts "
          "stay off, and hideInteractPrompts switches off the game's own "
          "Interact Prompts setting, which also hides conversation, inspect "
          "and journal prompts";
    const uint64_t address = global_moduleBase + p->interactPromptsReadAt;
    if (!codeMatches(address, p->interactPromptsReadBytes))
        writeLog("the interact prompt's read of the game's own Interact Prompts "
                 "setting was not found in %s where expected, so %s", p->game,
                 instead);
    else if (!loaderHookAddress("view_prompt_classes", address, promptClassHook,
                                nullptr))
        writeLog("the loader refused the hook on the interact prompt's read of "
                 "the game's own Interact Prompts setting, so %s", instead);
    else
        return 1;
    global_promptSettingRows[VIEW_PROMPT_SETTING_INTERACT] |=
        rowBitsNamed(interactPromptsRowKey);
    return 0;
}

static int findDisable(void) {
    const GameParts* p = global_parts;
    const uint64_t mask = global_moduleBase + p->maskAt;
    if (!codeMatches(mask, p->maskBytes)) return 0;
    uint64_t pointer = 0, disable = 0;
    if (global_partOne) {
        pointer = displacementTarget(mask + 3);
        disable = displacementTarget(mask + 0x13);
    } else {
        const uint64_t getter = displacementTarget(mask + 6);
        if (!codeMatches(getter, partTwoManagerGetterBytes)) return 0;
        const uint64_t table = displacementTarget(getter + 5);
        pointer = table ? table + 8ull * VIEW_PART_TWO_MANAGER_INDEX : 0;
        disable = displacementTarget(mask + 0x1D);
    }
    if (!inData(pointer) || !codeMatches(disable, p->disableOpening)
        || !codeMatches(disable + p->disableSetsAt, p->disableSetsBytes))
        return 0;
    unsigned int sets = 0;
    if (!readDword(disable + p->disableSetsAt + 3, &sets) || (int32_t)sets <= 0)
        return 0;
    global_managerPointer = pointer;
    global_disableCategories = disable;
    global_ownSetOffset = (uint64_t)sets
                        + VIEW_PER_FRAME_SET(VIEW_DISABLE_SOURCE);
    return 1;
}

static int findSweep(void) {
    const uint64_t site = global_moduleBase + global_parts->sweepAt;
    if (global_partOne) {
        const uint64_t show = site - VIEW_PART_ONE_SWEEP_SHOW_BEFORE;
        return codeMatches(show, partOneSweepShowBytes)
            && displacementTarget(show + 3) == site;
    }
    const uint64_t shimmer = site - VIEW_PART_TWO_SHIMMER_ID_BEFORE;
    const uint64_t off = site - VIEW_PART_TWO_OFF_ID_BEFORE;
    uint64_t shimmerId = 0, offId = 0;
    if (!codeMatches(shimmer, partTwoAnimationIdBytes)
        || !codeMatches(off, partTwoAnimationIdBytes)
        || !readQword(shimmer + 2, &shimmerId) || !readQword(off + 2, &offId)
        || shimmerId != idOfName("shimmer") || offId != idOfName("off"))
        return 0;
    global_shimmerAnimationId = shimmerId;
    global_offAnimationId = offId;
    return 1;
}

static int findSweepHide(void) {
    const uint64_t site = global_moduleBase + global_parts->sweepHideAt;
    const uint64_t special = site - VIEW_PART_TWO_SPECIAL_STYLE_BEFORE;
    uint64_t styleId = 0;
    if (!codeMatches(site - VIEW_PART_TWO_LAYER_SHOW_BEFORE,
                     partTwoLayerShowBytes)
        || !codeMatches(special, partTwoSpecialStyleBytes)
        || !readQword(special + 2, &styleId)
        || styleId != idOfName("t2-yellow-special-pickup"))
        return 0;
    global_specialStyleId = styleId;
    return 1;
}

static int optionsNotFound(const char* what) {
    writeLog("%s in %s is not as expected, so Can't Deny That View leaves "
             "the game's own HUD settings alone", what, global_parts->game);
    return 0;
}

static int findOptions(void) {
    const GameParts* p = global_parts;
    const uint64_t table = global_moduleBase + p->optionsTableAt;
    const uint64_t setter = global_moduleBase + p->optionSetterAt;
    uint64_t inTable = 0, address = 0;
    if (!inData(table) || !codeMatches(setter, p->optionSetterBytes)
        || !readQword(table + VIEW_OPTION_SETTER_SLOT, &inTable)
        || inTable != setter
        || !readQword(table + p->optionAddressSlot, &address)
        || !codeMatches(address, p->optionAddressBytes))
        return optionsNotFound("the game's options setter");

    uint64_t gameInfoPointer = 0;
    if (global_partOne) {
        const uint64_t getter = global_moduleBase + p->gameInfoAt;
        if (!codeMatches(getter, p->gameInfoBytes))
            return optionsNotFound("the game info's getter");
        gameInfoPointer = displacementTarget(getter + 3);
    } else {
        const uint64_t mask = global_moduleBase + p->maskAt;
        const uint64_t getter = codeMatches(mask, p->maskBytes)
                              ? displacementTarget(mask + 6) : 0;
        if (!codeMatches(getter, partTwoManagerGetterBytes))
            return optionsNotFound("the game info's getter");
        const uint64_t managers = displacementTarget(getter + 5);
        gameInfoPointer = managers
            ? managers + 8ull * VIEW_PART_TWO_GAME_INFO_INDEX : 0;
        const uint64_t call = global_moduleBase + p->difficultyAt
                            - VIEW_PART_TWO_DIFFICULTY_GETTER_BEFORE;
        if (!codeMatches(call, partTwoDifficultyGetterBytes)
            || displacementTarget(call + 3) != getter)
            return optionsNotFound("the game-info call before the Options "
                                   "rows' test of Grounded");
    }
    if (!inData(gameInfoPointer))
        return optionsNotFound("the game info's getter");
    const uint64_t test = global_moduleBase + p->difficultyAt;
    unsigned int difficultyAt = 0;
    if (!codeMatches(test, p->difficultyBytes)
        || !readDword(test + 2, &difficultyAt) || !difficultyAt)
        return optionsNotFound("the Options rows' test of Grounded");

    uint64_t available = 0;
    if (!readQword(table + p->optionAvailableSlot, &available)
        || !codeMatches(available, p->optionAvailableBytes)) {
        writeLog("the game's test of whether an Options row can be changed "
                 "in %s is not as expected, so Can't Deny That View switches "
                 "the game's HUD settings off whether or not the game locks "
                 "their rows, but for the rows Grounded locks", p->game);
        available = 0;
    }

    global_optionSource[0] = table;
    global_optionSetter = setter;
    global_optionAddress = address;
    global_optionAvailable = available;
    global_gameInfoPointer = gameInfoPointer;
    global_difficultyAt = difficultyAt;
    for (int s = 0; s < global_gameSettingCount; ++s)
        global_optionId[s] = idOfName(global_gameSettings[s].option);
    for (int r = 0; r < global_gameRowCount; ++r)
        global_rowId[r] = idOfName(global_gameRows[r].option);
    return 1;
}

static int findRunTest(void) {
    const uint64_t test = global_moduleBase + VIEW_PART_TWO_RUN_TEST;
    if (!codeMatches(test, partTwoRunTestBytes)) return 0;
    const uint64_t noReturn = displacementTarget(test + 2) + 1;
    const uint64_t runKind =
        displacementTarget(test + VIEW_PART_TWO_RUN_KIND_TEST_AT + 2) + 1;
    if (!inData(noReturn) || !inData(runKind)) return 0;
    global_noReturnAt = noReturn;
    global_runKindAt = runKind;
    return 1;
}

#define VIEW_HOOK_LOOK_SOUND         0x0001
#define VIEW_HOOK_CHIME              0x0002
#define VIEW_HOOK_CLICK              0x0004
#define VIEW_HOOK_FRAME              0x0008
#define VIEW_HOOK_GLINT              0x0010
#define VIEW_HOOK_SHINE              0x0020
#define VIEW_HOOK_SWEEP              0x0040
#define VIEW_HOOK_SWEEP_HIDE         0x0080
#define VIEW_HOOK_SPAWN              0x0100
#define VIEW_HOOK_TICK               0x0200
#define VIEW_HOOK_SETTINGS_WRITE     0x0400
#define VIEW_HOOK_SETTINGS_WRITE_END 0x0800
#define VIEW_HOOK_SETTINGS_READ      0x1000
#define VIEW_HOOK_SETTINGS_READ_START 0x2000
#define VIEW_HOOK_PROMPT_CLASSES     0x4000

static unsigned global_hooksPlaced = 0;

static uint64_t writerGameInfoPointer(uint64_t writer) {
    if (global_partOne) return gameDisplacementTarget(writer + 3);
    const uint64_t getter = gameDisplacementTarget(writer + 5);
    if (!gameCodeMatches(getter, partTwoManagerGetterBytes)) return 0;
    const uint64_t table = gameDisplacementTarget(getter + 5);
    return table ? table + 8ull * VIEW_PART_TWO_GAME_INFO_INDEX : 0;
}

static unsigned installSettingsHooks(void) {
    const SettingsCode* c = global_settingsCode;
    const char* const game = global_parts->game;
    const char* const writes =
        "a save or the profile written while Can't Deny That View has the "
        "game's HUD settings switched off holds 0 for them";
    const char* const reads =
        "a save loaded while Can't Deny That View has the game's HUD settings "
        "switched off puts its values for them into effect";
    const char* const readStarts =
        "a save loaded while Can't Deny That View has one of the game's HUD "
        "settings switched off can leave that setting off afterwards, where "
        "the save does not hold it or Can't Deny That View switches it while "
        "the save is read";
    enum { WRITER, WRITER_END, READER, READER_LOAD, PATTERNS };
    const char* const texts[PATTERNS] = {
        c->writerPattern, c->writerEndPattern, c->readerPattern, c->readerLoadPattern};
    SearchedPattern* p = (SearchedPattern*)calloc(PATTERNS, sizeof(SearchedPattern));
    if (p)
        for (int i = 0; i < PATTERNS; ++i) readSearchedPattern(texts[i], &p[i]);
    if (!p || !findPatterns(p, PATTERNS)) {
        free(p);
        writeLog("the game's code could not be searched for its settings writer and "
                 "reader in %s, so %s, and %s", game, writes, reads);
        return 0;
    }
    const uint64_t writer = onlyPlace(&p[WRITER]);
    const uint64_t writerEnd = onlyPlace(&p[WRITER_END]);
    const uint64_t reader = onlyPlace(&p[READER]);
    const uint64_t readerLoad = onlyPlace(&p[READER_LOAD]);
    free(p);

    unsigned placed = 0;
    const uint64_t start = writer ? writer + c->writerSiteAt : 0;
    const uint64_t end = writerEnd ? writerEnd + c->writerEndAt : 0;
    if (!start || !siteUsable(start, c->writerSite)
        || writerGameInfoPointer(writer) != global_gameInfoPointer)
        writeLog("the game's settings writer was not found in %s where expected, "
                 "so %s", game, writes);
    else if (!end || end <= start || !siteUsable(end, c->writerEnd))
        writeLog("the end of the game's settings writer was not found in %s where "
                 "expected, so %s", game, writes);
    else if (!loaderHookAddress("view_settings_write_end", end, settingsWriteEndHook,
                                nullptr))
        writeLog("the loader refused the hook on the end of the game's settings "
                 "writer, so %s", writes);
    else if (!loaderHookAddress("view_settings_write", start, settingsWriteHook,
                                nullptr))
        writeLog("the loader refused the hook on the game's settings writer, so %s",
                 writes);
    else
        placed |= VIEW_HOOK_SETTINGS_WRITE | VIEW_HOOK_SETTINGS_WRITE_END;

    const uint64_t store = reader ? reader + c->readerStoreAt : 0;
    if (!store || !siteUsable(store, c->readerStore))
        writeLog("the game's settings reader was not found in %s where expected, so "
                 "%s", game, reads);
    else if (!loaderHookAddress("view_settings_read", store, settingsReadHook, nullptr))
        writeLog("the loader refused the hook on the game's settings reader, so %s",
                 reads);
    else
        placed |= VIEW_HOOK_SETTINGS_READ;

    if (!(placed & VIEW_HOOK_SETTINGS_READ)) return placed;
    const uint64_t readStart = readerLoad ? readerLoad + c->readerStartAt : 0;
    if (!readStart || readStart >= store || !siteUsable(readStart, c->readerStart))
        writeLog("the start of the game's settings reader was not found in %s where "
                 "expected, so %s", game, readStarts);
    else if (!loaderHookAddress("view_settings_read_start", readStart,
                                settingsReadStartHook, nullptr))
        writeLog("the loader refused the hook on the start of the game's settings "
                 "reader, so %s", readStarts);
    else
        placed |= VIEW_HOOK_SETTINGS_READ_START;
    return placed;
}

static void installHooks(void) {
    const GameParts* p = global_parts;
    unsigned placed = 0;
    if (hookAt("view_look_prompt_sound", p->lookSoundAt, p->lookSoundBytes,
               lookSoundHook, "the look prompt's sound",
               "silenceLookPromptSound and silenceHintPromptSound"))
        placed |= VIEW_HOOK_LOOK_SOUND;
    if (hookAt("view_chime", p->chimeAt, p->chimeBytes, chimeHook,
               "the read of an interaction's sound",
               "silenceTalkChime"))
        placed |= VIEW_HOOK_CHIME;
    if (hookAt("view_accept_click", p->clickAt, p->clickBytes, clickHook,
               "the accept click", "silenceAcceptClick"))
        placed |= VIEW_HOOK_CLICK;
    if (placePromptClassHook())
        placed |= VIEW_HOOK_PROMPT_CLASSES;
    global_optionsFound = findOptions();
    if (!global_partOne && global_optionsFound && !findRunTest())
        writeLog("the game's test of No Return's daily run was not found in %s "
                 "where expected, so You Can't Stop This is not asked which HUD "
                 "parts it shows, and on Grounded Can't Deny That View switches "
                 "the Health and Weapon, Health Bar, Weapon and Ammo Display, "
                 "Status Effects and Grab/Strike Prompts settings only where "
                 "the game offers their rows", global_parts->game);
    global_settingsCode = global_partOne ? &partOneSettingsCode : &partTwoSettingsCode;
    if (global_optionsFound) {
        placed |= installSettingsHooks();
        global_readerHooked = (placed & VIEW_HOOK_SETTINGS_READ) != 0;
    }
    char frameSettings[512];
    formatInto(frameSettings, sizeof(frameSettings),
               "hideHud, hideLookPrompt, hideInteractPrompts%s, "
               "hideStealthKillPrompts, hideGrabPrompts, %shideButtonMashPrompts, "
               "hideWeaponCrossPrompts, hideInspectHud, hideLockPickPrompts, "
               "hideMinigamePrompts and hideReminders",
               placed & VIEW_HOOK_PROMPT_CLASSES ? " for pick-up prompts" : "",
               global_partOne ? "" : "hideDodgePrompts, ");
    if (!findDisable())
        notFound("the interface's per-frame disable", frameSettings);
    else if (hookAt("view_interface_frame", p->frameAt, p->frameBytes, frameHook,
                    "the interface's per-frame cinematic check", frameSettings))
        placed |= VIEW_HOOK_FRAME;
    if (hookAt("view_prompt_kinds", p->spawnAt, p->spawnBytes, spawnHook,
               "the making of a widget file's instance",
               "hideButtonMashPrompts, hideWeaponCrossPrompts, "
               "hideInspectHud, hideLockPickPrompts, hideMinigamePrompts "
               "and hideReminders"))
        placed |= VIEW_HOOK_SPAWN;
    if (hookAt("view_object_glint", p->glintAt, p->glintBytes, glintHook,
               "the shimmer update's read of a pickup's shimmer colour",
               "removeObjectGlint"))
        placed |= VIEW_HOOK_GLINT;
    if (hookAt("view_collectible_glint", p->shaderParameterAt,
               p->shaderParameterBytes, shaderParameterHook,
               "the scripts' setting of a shader parameter",
               "removeObjectGlint for collectibles"))
        placed |= VIEW_HOOK_SHINE;
    if (!findSweep())
        notFound("the prompt's light sweep", "removePromptSweep");
    else if (hookAt("view_prompt_sweep", p->sweepAt, p->sweepBytes,
                    global_partOne ? sweepVisibilityHook : sweepAnimationHook,
                    "the prompt's light sweep", "removePromptSweep"))
        placed |= VIEW_HOOK_SWEEP;
    if (p->sweepHideAt) {
        if (!findSweepHide())
            notFound("the special prompt's light sweep layer",
                     "removePromptSweep's hiding of that layer");
        else if (hookAt("view_prompt_sweep_layer", p->sweepHideAt,
                        p->sweepHideBytes, sweepHideHook,
                        "the special prompt's light sweep layer",
                        "removePromptSweep's hiding of that layer"))
            placed |= VIEW_HOOK_SWEEP_HIDE;
    }
    global_hooksPlaced = placed;
}


struct CantDenyThatViewState {
    uint32_t size;
    uint32_t game;
    uint32_t hooks;
    uint32_t optionsFound;
    uint32_t hudHidden;
    uint32_t grounded;
    uint32_t categoriesDisabled;
    uint32_t glintZeroed;
    uint32_t shineZeroed;
    uint32_t sweepsRemoved;
    uint32_t sweepLayersHidden;
    uint32_t promptsTagged[VIEW_PROMPT_KINDS];
    uint32_t settingSwitches;
    uint32_t availabilityFound;
    uint32_t gameSettings;
    uint32_t switchedOff;
    int32_t  owed[VIEW_GAME_SETTINGS_MOST];
    uint32_t rows;
    uint32_t rowsOffered;
    uint32_t groundedPartsShown;
    uint32_t promptClassHookPlaced;
    uint32_t promptClasses;
    uint32_t promptClassSeen[VIEW_PROMPT_CLASSES];
    uint32_t promptClassHidden[VIEW_PROMPT_CLASSES];
    uint32_t lastPromptClass;
    uint32_t lastPromptHidden;
    uint64_t lastPromptDefinitionId;
    char     lastPromptActionIcon[VIEW_ICON_PATH_MOST];
};

static_assert(sizeof(CantDenyThatViewState) == 376
              && offsetof(CantDenyThatViewState, promptClassHookPlaced) == 224
              && offsetof(CantDenyThatViewState, lastPromptDefinitionId) == 272
              && offsetof(CantDenyThatViewState, lastPromptActionIcon) == 280,
              "the Dev Toolkit reads CantDenyThatViewState with this layout");

extern "C" TLOU_PLUGIN_EXPORT const char* CantDenyThatViewName(uint32_t what,
                                                               uint32_t index) {
    if (what == 0)
        return index < (uint32_t)global_gameSettingCount
            ? global_gameSettings[index].option : nullptr;
    if (what == 1)
        return index < (uint32_t)global_gameRowCount
            ? global_gameRows[index].option : nullptr;
    return nullptr;
}

extern "C" TLOU_PLUGIN_EXPORT int CantDenyThatViewDescribe(CantDenyThatViewState* view) {
    if (!view || view->size != (uint32_t)sizeof(CantDenyThatViewState)) return 0;
    memset(view, 0, sizeof(*view));
    view->size = (uint32_t)sizeof(CantDenyThatViewState);
    view->game = !global_parts ? 0u : global_partOne ? 1u : 2u;
    view->hooks = global_hooksPlaced;
    view->optionsFound = (uint32_t)global_optionsFound;
    view->hudHidden = (uint32_t)global_lastHidden;
    view->grounded = (uint32_t)global_grounded;
    view->categoriesDisabled = global_categoriesDisabled;
    view->glintZeroed = (uint32_t)global_glintZeroed;
    view->shineZeroed = (uint32_t)global_shineZeroed;
    view->sweepsRemoved = (uint32_t)global_sweepsRemoved;
    view->sweepLayersHidden = (uint32_t)global_sweepLayersHidden;
    for (int k = 0; k < VIEW_PROMPT_KINDS; ++k)
        view->promptsTagged[k] = (uint32_t)global_promptsTagged[k];
    view->settingSwitches = (uint32_t)global_settingSwitches;
    view->availabilityFound = global_optionAvailable != 0;
    view->gameSettings = (uint32_t)global_gameSettingCount;
    for (int s = 0; s < global_gameSettingCount; ++s) {
        if (global_switchedOff[s]) view->switchedOff |= 1u << s;
        view->owed[s] = (int32_t)global_owed[s];
    }
    view->rows = (uint32_t)global_gameRowCount;
    for (int r = 0; r < global_gameRowCount; ++r)
        if (global_rowOffered[r]) view->rowsOffered |= 1u << r;
    view->groundedPartsShown = global_grounded ? global_groundedPartsShown : 0u;
    view->promptClassHookPlaced = (global_hooksPlaced & VIEW_HOOK_PROMPT_CLASSES) != 0;
    view->promptClasses = VIEW_PROMPT_CLASSES;
    for (int c = 0; c < VIEW_PROMPT_CLASSES; ++c) {
        view->promptClassSeen[c] = (uint32_t)global_promptClassSeen[c];
        view->promptClassHidden[c] = (uint32_t)global_promptClassHidden[c];
    }
    AcquireSRWLockShared(&global_lastPromptLock);
    view->lastPromptClass = (uint32_t)global_lastPrompt.promptClass;
    view->lastPromptHidden = (uint32_t)global_lastPrompt.hidden;
    view->lastPromptDefinitionId = global_lastPrompt.definitionId;
    memcpy(view->lastPromptActionIcon, global_lastPrompt.actionIcon,
           sizeof(view->lastPromptActionIcon));
    ReleaseSRWLockShared(&global_lastPromptLock);
    return 1;
}


extern "C" TLOU_PLUGIN_EXPORT const char* PluginName(void) { return "Can't Deny That View"; }
extern "C" TLOU_PLUGIN_EXPORT const char* PluginVersion(void) { return "v1.0.0"; }
extern "C" TLOU_PLUGIN_EXPORT const char* PluginAuthor(void)  { return "mwith77"; }

extern "C" TLOU_PLUGIN_EXPORT int SupportsGame(LoaderHandle) { return 1; }

static volatile LONG global_initCalled = 0;

static DWORD WINAPI standalone(LPVOID) {
    Sleep(2000);
    if (!global_initCalled)
        writeLog("no loader present; nothing can be hooked");
    return 0;
}

static void pathsFrom(const char* modFolder) {
    formatInto(global_iniPath, sizeof(global_iniPath), "%s\\%s.ini", modFolder,
               modBaseName);
    formatInto(global_logPath, sizeof(global_logPath), "%s\\%s.log",
               modFolder, modBaseName);
}

static int settingsOfPartTwo(void) {
    const uint32_t stamp = loaderGameTimeDateStamp();
    if (stamp == VIEW_PART_TWO_STAMP) return 1;
    if (stamp == VIEW_PART_ONE_STAMP) return 0;
    const char* exe = loaderGameExeName();
    return exe && (_stricmp(exe, "tlou-ii.exe") == 0
                   || _stricmp(exe, "tlou-ii-l.exe") == 0);
}

extern "C" TLOU_PLUGIN_EXPORT int Init(LoaderHandle loader) {
    InterlockedExchange(&global_initCalled, 1);
    if (!loaderBind(loader)) return 0;
    loaderWatchBadArguments(PluginName());
    global_originalBytesFromLoader = loaderResolved("LoaderOriginalBytes");

    const char* folder = loaderModFolder();
    if (folder && *folder) pathsFrom(folder);

    global_partTwo = settingsOfPartTwo();
    chooseTables();
    updateOldSettings();
    writeDefaultSettings((HMODULE)&__ImageBase, global_iniPath);
    iniWrittenAt(&global_iniReadAt);
    readSettings();
    readOldOwedValues();

    global_chimeId = idOfName("sfx-hud-conversation-option");
    global_shimmerIntensityId = idOfName("shimmerIntensity");

    global_moduleBase = loaderGameModuleBase();
    global_moduleSize = loaderGameModuleSize();
    global_textBase = loaderGameTextBase();
    global_textSize = loaderGameTextSize();
    if (!global_moduleBase || !global_textSize) {
        writeLog("the loader did not give the game's place in memory, so "
                 "Can't Deny That View does nothing");
        return 0;
    }
    const uint32_t stamp = loaderGameTimeDateStamp();
    if (stamp == VIEW_PART_ONE_STAMP) {
        global_parts = &partOne;
        global_partOne = 1;
    } else if (stamp == VIEW_PART_TWO_STAMP) {
        global_parts = &partTwo;
    } else {
        const char* exe = loaderGameExeName();
        char game[96], built[48];
        if (!exe || !exe[0] || !formatInto(game, sizeof(game), "the game, %s,",
                                           exe))
            formatInto(game, sizeof(game), "the game");
        writeStampDate(built, sizeof(built), stamp);
        writeLog("%s is not tlou-i.exe 1.1.5.0 or tlou-ii.exe 1.6.0, the "
                 "builds Can't Deny That View is made for (this game was "
                 "built on %s), so Can't Deny That View does nothing", game,
                 built);
        return 1;
    }

    installHooks();

    if (loaderHookFunction("ScriptManager::ListenerUpdate",
                           listenerUpdateSignature, gameTick, nullptr))
        global_hooksPlaced |= VIEW_HOOK_TICK;
    else
        writeLog("the loader refused the hook on ScriptManager::ListenerUpdate, "
                 "so a change to the settings takes effect only when the game "
                 "is started again");
    return 1;
}

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);

    char folder[MAX_PATH];
    const DWORD length = GetModuleFileNameA(self, folder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return TRUE;
    char* slash = strrchr(folder, '\\');
    if (slash) *slash = 0;
    pathsFrom(folder);

    CloseHandle(CreateThread(nullptr, 0, standalone, nullptr, 0, nullptr));
    return TRUE;
}
