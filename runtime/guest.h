// Guest (Xbox 360) address space for the recompiled code. Big-endian accessors and a simple allocator.
// Host runtime only for now (x86 Linux); the Switch port will need its own memory reservation.
#pragma once
#include <cstdint>
#include <cstddef>
#include <ppc_context.h>

extern uint8_t* gBase;                       // guest address 0
bool guest_init(const char* imagePath);      // reserve 4 GB, load decrypted image, fill the function table
uint32_t guest_alloc(uint32_t size, uint32_t align = 16);      // pool at 0x83600000.., zeroed
uint32_t guest_alloc_physical(uint32_t size, uint32_t align);  // same pool, page aligned; physical address = V & 0x1FFFFFFF
// Guest-callable address backed by a host function (lookup-table slot outside the image's code range).
uint32_t guest_register_thunk(PPCFunc* fn);
uint64_t guest_mapped_bytes();
bool guest_commit(uint32_t addr, uint32_t size);               // make a fixed range usable (zeroed)

inline uint32_t rd32(uint32_t a) { return __builtin_bswap32(*(uint32_t*)(gBase + a)); }
inline uint16_t rd16(uint32_t a) { return __builtin_bswap16(*(uint16_t*)(gBase + a)); }
inline uint8_t rd8(uint32_t a) { return *(uint8_t*)(gBase + a); }
inline void wr32(uint32_t a, uint32_t v) { *(uint32_t*)(gBase + a) = __builtin_bswap32(v); }
inline void wr16(uint32_t a, uint16_t v) { *(uint16_t*)(gBase + a) = __builtin_bswap16(v); }
inline void wr64(uint32_t a, uint64_t v) { *(uint64_t*)(gBase + a) = __builtin_bswap64(v); }
inline void wr8(uint32_t a, uint8_t v) { *(uint8_t*)(gBase + a) = v; }

// Per-thread guest context: fake PCR (r13) and KTHREAD, guest stack. Returns the stack top.
void init_thread_ctx(PPCContext& ctx, uint32_t stackSize);

// Import tracing (set GUNDAM3_TRACE=1). Unimplemented imports log once and return 0.
void import_trace(const char* name, PPCContext& ctx);
void import_unimplemented(const char* name, PPCContext& ctx);
void dump_recent_imports();
void g3_ring_dump();
void g3_set_thread_name(const char* name);
const char* g3_thread_name();
uint32_t g3_current_guest_tid();   // 0 when the calling thread is not a guest thread
#define IMPORT_ENTER(NAME) import_trace(#NAME, ctx)
