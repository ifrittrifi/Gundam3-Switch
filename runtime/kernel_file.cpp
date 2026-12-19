// File I/O HLE. Device paths (game:, d:, \Device\Cdrom0, ...) map to the game folder (env GUNDAM3_GAME_DIR, default "game");
// save:/cache:/other drives map to a "save" folder. Lookup is case-insensitive (Xbox paths are, hosts may not be).
#include "guest.h"
#include <dirent.h>
#include <sys/stat.h>
#include <atomic>
#include <cerrno>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

#define R3 ctx.r3.u32
#define R4 ctx.r4.u32
#define R5 ctx.r5.u32
#define R6 ctx.r6.u32
#define R7 ctx.r7.u32
#define R8 ctx.r8.u32
#define R9 ctx.r9.u32
#define RET(v) do { ctx.r3.u64 = (uint32_t)(v); } while (0)

static const uint32_t ST_OK = 0, ST_NOT_FOUND = 0xC0000034u, ST_PATH_NF = 0xC000003Au, ST_EOF = 0xC0000011u, ST_INVALID_HANDLE = 0xC0000008u, ST_UNSUCCESSFUL = 0xC0000001u;

struct FileObj { FILE* f; std::string path; uint64_t pos = 0; bool isDir = false; std::string dirPath; size_t dirIdx = 0; };
static std::mutex gFM, gIO;   // gIO serialises seek+read on FILE* handles shared between guest handles
static std::unordered_map<FILE*, int> gRefs;
// I/O trace: on by default for the first 400 lines (so a console log shows the opening sequence), or unlimited with GUNDAM3_TRACE_IO=1.
static bool io_trace() { static const bool all = getenv("GUNDAM3_TRACE_IO") != nullptr; static std::atomic<int> n{0}; return all || n++ < 400; }
static std::unordered_map<uint32_t, FileObj*> gFiles;
static uint32_t gNextFile = 0x8000;
static std::string gGameDir = "game", gSaveDir = "save";
static bool gInit = false;

static void init() { if (gInit) return; gInit = true; if (const char* g = getenv("GUNDAM3_GAME_DIR")) gGameDir = g; if (const char* s = getenv("GUNDAM3_SAVE_DIR")) gSaveDir = s; mkdir(gSaveDir.c_str(), 0755); }
static std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }

// case-insensitive resolve of rel (with '/') under root; returns "" if not found
static std::string resolve(const std::string& root, const std::string& rel, bool forCreate) {
    std::string cur = root; size_t i = 0;
    while (i < rel.size()) {
        size_t j = rel.find('/', i); if (j == std::string::npos) j = rel.size();
        std::string part = rel.substr(i, j - i); i = j + 1;
        if (part.empty() || part == ".") continue;
        std::string cand = cur + "/" + part; struct stat st;
        if (stat(cand.c_str(), &st) == 0) { cur = cand; continue; }
        DIR* d = opendir(cur.c_str()); bool found = false;
        if (d) { while (dirent* e = readdir(d)) if (lower(e->d_name) == lower(part)) { cur += "/" + std::string(e->d_name); found = true; break; } closedir(d); }
        if (!found) { if (forCreate && j >= rel.size()) return cur + "/" + part; return ""; }
    }
    return cur;
}
static std::string map_path(std::string p) {
    init();
    for (auto& c : p) if (c == '\\') c = '/';
    std::string l = lower(p);
    auto strip = [&](const char* pre) { size_t n = strlen(pre); if (l.compare(0, n, pre) == 0) { p = p.substr(n); l = l.substr(n); return true; } return false; };
    strip("/??/");
    bool game = false;
    if (strip("game:") || strip("d:") || strip("/device/cdrom0") || strip("/device/harddisk0/partition1/game") || strip("/device/harddisk0/partition0/game")) game = true;
    else if (strip("save:") || strip("cache:") || strip("e:") || strip("/device/harddisk0/partition1") || strip("/device/harddisk0/partition0")) game = false;
    else if (l.size() > 1 && l[1] == ':') { p = p.substr(2); }
    return resolve(game ? gGameDir : gSaveDir, p, true);
}
static std::string read_name(uint32_t pObjAttr) {   // OBJECT_ATTRIBUTES { root, ANSI_STRING* name, attributes }
    uint32_t pStr = rd32(pObjAttr + 4); if (!pStr) return "";
    uint16_t len = rd16(pStr); uint32_t buf = rd32(pStr + 4);
    return std::string((const char*)(gBase + buf), len);
}
void signal_event_handle(uint32_t h);
static void set_iosb(uint32_t iosb, uint32_t status, uint32_t info) { if (iosb) { wr32(iosb, status); wr32(iosb + 4, info); } }

static uint32_t open_common(PPCContext& ctx, uint32_t pHandle, uint32_t pObjAttr, uint32_t iosb, bool create, uint32_t disposition) {
    std::string name = read_name(pObjAttr), path = map_path(name);
    if (io_trace()) fprintf(stderr, "[file] open '%s' -> '%s'\n", name.c_str(), path.c_str());
    struct stat st; bool exists = !path.empty() && stat(path.c_str(), &st) == 0;
    if (!exists && !create) { if (io_trace()) fprintf(stderr, "[file]   not found\n"); set_iosb(iosb, ST_NOT_FOUND, 0); return ST_NOT_FOUND; }
    if (!exists && path.empty()) { set_iosb(iosb, ST_PATH_NF, 0); return ST_PATH_NF; }
    auto* fo = new FileObj(); fo->path = path;
    if (exists && S_ISDIR(st.st_mode)) { fo->isDir = true; fo->f = nullptr; fo->dirPath = path; }
    else {
        // dispositions: 0 supersede, 1 open, 2 create, 3 open_if, 4 overwrite, 5 overwrite_if
        // Game files are read-only (and the Switch FS refuses a second handle on a file already open for writing: EIO); only the save area is writable.
        const bool inSave = path.compare(0, gSaveDir.size(), gSaveDir) == 0;
        const char* mode = exists ? ((disposition == 0 || disposition == 4 || disposition == 5) ? "w+b" : (inSave ? "r+b" : "rb")) : "w+b";
        {   // The Switch FS refuses a second handle on the same file (EIO): share one FILE* between guest handles of the same path.
            std::lock_guard<std::mutex> g(gFM);
            for (auto& kv : gFiles) if (kv.second->f && kv.second->path == path) { fo->f = kv.second->f; gRefs[fo->f]++; break; }
        }
        if (!fo->f) { fo->f = fopen(path.c_str(), mode); if (!fo->f && exists) fo->f = fopen(path.c_str(), "rb"); if (fo->f) { std::lock_guard<std::mutex> g(gFM); gRefs[fo->f] = 1; } }
        if (!fo->f) { if (io_trace()) fprintf(stderr, "[file]   fopen failed errno=%d\n", errno); delete fo; set_iosb(iosb, ST_NOT_FOUND, 0); return ST_NOT_FOUND; }
    }
    std::lock_guard<std::mutex> g(gFM); uint32_t h = gNextFile; gNextFile += 4; gFiles[h] = fo;
    if (io_trace()) fprintf(stderr, "[file]   ok handle=%08X size=%lld\n", h, (long long)st.st_size);
    wr32(pHandle, h); set_iosb(iosb, ST_OK, exists ? 1 : 2); return ST_OK;
}
// NtCreateFile(PHANDLE, access, POBJECT_ATTRIBUTES, IO_STATUS_BLOCK*, alloc*, attrs, share, disposition, options)
PPC_FUNC(__imp__NtCreateFile) { RET(open_common(ctx, R3, R5, R6, true, ctx.r10.u32)); }
// NtOpenFile(PHANDLE, access, POBJECT_ATTRIBUTES, IO_STATUS_BLOCK*, share, options)
PPC_FUNC(__imp__NtOpenFile) { RET(open_common(ctx, R3, R5, R6, false, 1)); }
bool file_close(uint32_t h) {
    if (io_trace()) fprintf(stderr, "[io] close %08X\n", h);
    std::lock_guard<std::mutex> g(gFM); auto it = gFiles.find(h); if (it == gFiles.end()) return false;
    if (it->second->f && --gRefs[it->second->f] <= 0) { gRefs.erase(it->second->f); fclose(it->second->f); } delete it->second; gFiles.erase(it); return true;
}
static FileObj* get(uint32_t h) { std::lock_guard<std::mutex> g(gFM); auto it = gFiles.find(h); return it == gFiles.end() ? nullptr : it->second; }
// NtReadFile(handle, event, apcRoutine, apcContext, iosb, buffer, length, byteOffset*)
PPC_FUNC(__imp__NtReadFile) {
    FileObj* fo = get(R3); if (!fo || !fo->f) { RET(ST_INVALID_HANDLE); return; }
    uint64_t off = fo->pos; if (ctx.r10.u32) { off = __builtin_bswap64(*(uint64_t*)(gBase + ctx.r10.u32)); if ((int64_t)off < 0) off = fo->pos; }
    std::lock_guard<std::mutex> io(gIO);
    fseeko(fo->f, (off_t)off, SEEK_SET);
    size_t n = fread(gBase + R8, 1, R9, fo->f); fo->pos = off + n;
    if (io_trace()) fprintf(stderr, "[io] read %s off=%llu len=%u -> %zu\n", fo->path.c_str() + fo->path.rfind('/') + 1, (unsigned long long)off, R9, n);
    uint32_t st = (n == 0 && R9) ? ST_EOF : ST_OK; set_iosb(R7, st, (uint32_t)n);
    if (R4) signal_event_handle(R4);
    if (R5) { static int w = 0; if (w++ < 3) fprintf(stderr, "[io] NOTE: read with APC routine %08X (not delivered)\n", R5); }
    RET(st);
}
PPC_FUNC(__imp__NtWriteFile) {   // (handle, event, apc, apcctx, iosb, buffer, length, byteOffset*)
    FileObj* fo = get(R3); if (!fo || !fo->f) { RET(ST_INVALID_HANDLE); return; }
    uint64_t off = fo->pos; if (ctx.r10.u32) { off = __builtin_bswap64(*(uint64_t*)(gBase + ctx.r10.u32)); if ((int64_t)off < 0) off = fo->pos; }
    std::lock_guard<std::mutex> io(gIO);
    fseeko(fo->f, (off_t)off, SEEK_SET);
    size_t n = fwrite(gBase + R8, 1, R9, fo->f); fo->pos = off + n; set_iosb(R7, ST_OK, (uint32_t)n); if (R4) signal_event_handle(R4); RET(ST_OK);
}
PPC_FUNC(__imp__NtFlushBuffersFile) { FileObj* fo = get(R3); if (fo && fo->f) fflush(fo->f); set_iosb(R4, ST_OK, 0); RET(0); }
// NtQueryInformationFile(handle, iosb, buffer, length, class)
PPC_FUNC(__imp__NtQueryInformationFile) {
    if (io_trace()) fprintf(stderr, "[io] NtQueryInformationFile h=%08X class=%u len=%u\n", R3, R7, R6);
    FileObj* fo = get(R3); if (!fo) { RET(ST_INVALID_HANDLE); return; }
    struct stat st; stat(fo->path.c_str(), &st);
    switch (R7) {
    case 5: memset(gBase + R5, 0, 0x18); wr64(R5, (uint64_t)st.st_size); wr64(R5 + 8, (uint64_t)st.st_size); wr32(R5 + 0x14, S_ISDIR(st.st_mode) ? 1 : 0); wr32(R5 + 0x10, 1); break;   // FileStandardInformation
    case 14: wr64(R5, fo->pos); break;                                                                                  // FilePositionInformation
    case 20: wr64(R5, (uint64_t)st.st_size); break;                                                                      // FileEndOfFileInformation
    case 34:                                                                                                             // FileNetworkOpenInformation: 4 times, alloc, eof, attributes
        memset(gBase + R5, 0, 0x38); wr64(R5 + 0x20, (uint64_t)st.st_size); wr64(R5 + 0x28, (uint64_t)st.st_size); wr32(R5 + 0x30, S_ISDIR(st.st_mode) ? 0x10 : 0x80); break;
    default: memset(gBase + R5, 0, std::min<uint32_t>(R6, 0x40)); break;
    }
    set_iosb(R4, ST_OK, 0); RET(0);
}
PPC_FUNC(__imp__NtSetInformationFile) {   // (handle, iosb, buffer, length, class)
    if (io_trace()) fprintf(stderr, "[io] NtSetInformationFile h=%08X class=%u len=%u val=%llX\n", R3, R7, R6, R6 == 8 ? (unsigned long long)__builtin_bswap64(*(uint64_t*)(gBase + R5)) : 0ull);
    FileObj* fo = get(R3); if (!fo) { RET(ST_INVALID_HANDLE); return; }
    if (R7 == 14) fo->pos = __builtin_bswap64(*(uint64_t*)(gBase + R5));
    set_iosb(R4, ST_OK, 0); RET(0);
}
PPC_FUNC(__imp__NtQueryVolumeInformationFile) { memset(gBase + R5, 0, std::min<uint32_t>(R6, 0x40)); set_iosb(R4, ST_OK, 0); RET(0); }
PPC_FUNC(__imp__NtQueryFullAttributesFile) {   // (POBJECT_ATTRIBUTES, buffer)
    std::string path = map_path(read_name(R3)); struct stat st;
    if (path.empty() || stat(path.c_str(), &st)) { RET(ST_NOT_FOUND); return; }
    memset(gBase + R4, 0, 0x38); wr64(R4 + 0x20, (uint64_t)st.st_size); wr64(R4 + 0x28, (uint64_t)st.st_size); wr32(R4 + 0x30, S_ISDIR(st.st_mode) ? 0x10 : 0x80); RET(0);
}
PPC_FUNC(__imp__ObCreateSymbolicLink) { RET(0); }
PPC_FUNC(__imp__ObDeleteSymbolicLink) { RET(0); }
PPC_FUNC(__imp__RtlNtStatusToDosError) { RET(R3 == ST_NOT_FOUND ? 2 : R3 == ST_PATH_NF ? 3 : R3 == ST_INVALID_HANDLE ? 6 : 1); }
