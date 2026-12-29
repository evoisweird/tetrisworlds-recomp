/* Sound chip registers at fixed addresses, without the exception.
 *
 * The emulated chip's registers are unmapped memory: each access faults, and
 * the handler carries it out. While a movie or speech plays the game asks for
 * the play position thousands of times a second, four accesses each time, and
 * exceptions are expensive on Windows. CMakeLists.txt puts these calls in the
 * generated code, for Windows only, where the address is written out. */
#ifndef TW_APU_DIRECT_H
#define TW_APU_DIRECT_H
#include "apu/apu.h"

extern MCPXAPUState *g_apu_state;
extern void xbox_Nv2aFlushNow(void);
extern void xbox_VblankAckNow(void);

/* the part xbox_memory_layout.c leaves unmapped; the rest is plain memory */
#define APU_DIRECT(va) ((va) >= 0xFE800000u && (va) < 0xFE830000u && g_apu_state)

static inline uint32_t apu_direct_read(uint32_t va)
{
    return APU_DIRECT(va) ? (uint32_t)mcpx_apu_mmio_read(g_apu_state, va - 0xFE800000u, 4)
                          : MEM32(va);
}

static inline void apu_direct_write(uint32_t va, uint32_t value)
{
    if (APU_DIRECT(va))
        mcpx_apu_mmio_write(g_apu_state, va - 0xFE800000u, value, 4);
    else
        MEM32(va) = value;
}
#endif
