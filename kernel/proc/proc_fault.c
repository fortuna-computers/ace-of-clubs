// Crash isolation: a CPU fault in a program (bad pointer, illegal
// instruction, divide by zero) ends that process instead of the chip.
//
// ESP-IDF's user-exception vector saves every register of the faulting
// task in an exception frame on its stack (spilling the register windows),
// then calls the handler for the cause from a per-core table; by default
// that handler is the panic. Ours decides whether the fault is the
// program's; if so it records it and rewrites the frame so that the return
// from the exception "calls" end_faulted() on a clean part of the task's
// stack, as FreeRTOS starts a new task. end_faulted() then runs as the
// process, in normal task context: it logs the fault and ends the process
// the usual way (memory freed, files closed, parent woken).
//
// A fault counts as the program's only when no kernel lock can be held:
// the instruction is in the program's code (or a module it loaded), or in
// a ROM C library function (string, memory, ctype, strtol, qsort,
// setjmp...: all take no lock) called straight from the program's code, or
// the program called or jumped to a bad address. Any other fault, in
// kernel code or with interrupts masked, still panics: killing the task
// could leave a lock held and hang the system later.
#include <stdio.h>
#include <string.h>

#include "esp_cpu_utils.h"
#include "esp_debug_helpers.h"
#include "esp_ipc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "proc_own.h"
#include "soc/soc.h"
#include "xtensa/corebits.h"
#include "xtensa_api.h"
#include "xtensa_context.h"

static const char *TAG = "proc";

// The faults a process can be ended for: the CPU's cause, the name ESP-IDF's
// panic uses for it, the exit code (128 + the matching Unix signal), and
// whether the CPU's EXCVADDR (the address it could not use) means anything.
typedef struct {
    int cause;
    const char *name;
    int exit_code;
    bool has_address;
} fault_kind_t;

static const fault_kind_t kinds[] = {
    { EXCCAUSE_ILLEGAL,               "IllegalInstruction",    PROC_EXIT_ILLEGAL,    false },
    { EXCCAUSE_INSTR_ERROR,           "InstructionFetchError", PROC_EXIT_SEGFAULT,   true },
    { EXCCAUSE_LOAD_STORE_ERROR,      "LoadStoreError",        PROC_EXIT_BUS,        true },
    { EXCCAUSE_DIVIDE_BY_ZERO,        "IntegerDivideByZero",   PROC_EXIT_ARITHMETIC, false },
    { EXCCAUSE_PRIVILEGED,            "PrivilegedInstruction", PROC_EXIT_ILLEGAL,    false },
    { EXCCAUSE_UNALIGNED,             "LoadStoreAlignment",    PROC_EXIT_BUS,        true },
    { EXCCAUSE_INSTR_DATA_ERROR,      "InstrPIFDataError",     PROC_EXIT_BUS,        true },
    { EXCCAUSE_LOAD_STORE_DATA_ERROR, "LoadStorePIFDataError", PROC_EXIT_BUS,        true },
    { EXCCAUSE_INSTR_ADDR_ERROR,      "InstrPIFAddrError",     PROC_EXIT_BUS,        true },
    { EXCCAUSE_LOAD_STORE_ADDR_ERROR, "LoadStorePIFAddrError", PROC_EXIT_BUS,        true },
    { EXCCAUSE_INSTR_PROHIBITED,      "InstFetchProhibited",   PROC_EXIT_SEGFAULT,   true },
    { EXCCAUSE_LOAD_PROHIBITED,       "LoadProhibited",        PROC_EXIT_SEGFAULT,   true },
    { EXCCAUSE_STORE_PROHIBITED,      "StoreProhibited",       PROC_EXIT_SEGFAULT,   true },
};
#define KINDS (sizeof kinds / sizeof kinds[0])

// The handlers ours replaced, per core and kind. xt_set_exception_handler
// returns NULL for ESP-IDF's default, the panic, so install() stores that
// one by name.
void xt_unhandled_exception(XtExcFrame *frame);   // as xtensa_intr.c declares it
static xt_exc_handler previous[portNUM_PROCESSORS][KINDS];

static const fault_kind_t *kind_of(int cause)
{
    for (size_t i = 0; i < KINDS; i++)
        if (kinds[i].cause == cause)
            return &kinds[i];
    return NULL;
}

// A return address as a code address: its top two bits hold the caller's
// window size; all code on the S3 lies in 0x40000000-0x7fffffff.
static uintptr_t code_address(uint32_t return_address)
{
    return (return_address & 0x3fffffff) | 0x40000000;
}

static bool in_program(const proc_rec_t *rec, uintptr_t addr)
{
    return loader_code_address(rec->image, addr, NULL)
        || proc_dl_code_address(rec->modules, addr, NULL, NULL)
        || loader_library_code_address(rec->image, addr, NULL, NULL);
}

static bool in_rom(uintptr_t addr)
{
    return addr >= SOC_IROM_MASK_LOW && addr < SOC_IROM_MASK_HIGH;
}

// The rule in the comment at the top.
static bool is_programs_fault(const proc_rec_t *rec, const XtExcFrame *frame)
{
    if (rec->image == NULL || (frame->ps & PS_INTLEVEL_MASK) != 0)
        return false;   // a built-in kernel entry, or interrupts masked
    if (in_program(rec, frame->pc))
        return true;
    if (frame->exccause == EXCCAUSE_INSTR_PROHIBITED || frame->exccause == EXCCAUSE_INSTR_ERROR) {
        // A call to a bad address: the window has not turned yet, so the
        // return address is in the register the call wrote (a4, a8, a12,
        // after PS.CALLINC), or a0 for a call0 or jump.
        int callinc = (frame->ps & PS_CALLINC_MASK) >> PS_CALLINC_SHIFT;
        const long *regs = &frame->a0;
        return in_program(rec, code_address(regs[4 * callinc]));
    }
    // A ROM function that faulted called nothing else yet: a0 is its own
    // return address, into whoever called it.
    return in_rom(frame->pc) && in_program(rec, code_address(frame->a0));
}

// Save where it faulted and up to PROC_FAULT_FRAMES - 1 callers; stops at
// the first frame that doesn't look sane rather than read through it.
static void record(proc_fault_t *fault, const XtExcFrame *frame)
{
    fault->cause = frame->exccause;
    fault->addr = frame->excvaddr;
    fault->pc[0] = frame->pc;
    fault->frames = 1;
    esp_backtrace_frame_t walk = {
        .pc = frame->pc, .sp = frame->a1, .next_pc = frame->a0, .exc_frame = frame,
    };
    if (!esp_stack_ptr_is_sane(walk.sp))
        return;
    while (fault->frames < PROC_FAULT_FRAMES && walk.next_pc != 0) {
        bool sane = esp_backtrace_get_next_frame(&walk);
        fault->pc[fault->frames++] = esp_cpu_process_stack_pc(walk.pc);
        if (!sane)
            break;
    }
}

static void __attribute__((noreturn)) end_faulted(void);

// Runs in exception context: no lock, no logging, nothing that can wait.
static void fault_handler(XtExcFrame *frame)
{
    const fault_kind_t *kind = kind_of(frame->exccause);
    uintptr_t sp = 0;
    proc_rec_t *rec = proc_fault_self(&sp);
    if (kind == NULL || rec == NULL || sp == 0 || !is_programs_fault(rec, frame)) {
        previous[xPortGetCoreID()][kind != NULL ? kind - kinds : 0](frame);
        return;   // not reached: the panic restarts the chip
    }
    record(&rec->fault, frame);
    // Return into end_faulted() as if called with call4 from a frame with
    // stack pointer sp: what FreeRTOS's port does for a new task
    // (pxPortInitialiseStack). The spilled windows of the old frames are
    // left behind. a0 = 0 ends backtraces there; LCOUNT = 0 cancels a
    // zero-overhead loop the fault may have interrupted (memcpy has them).
    frame->pc = (long)end_faulted;
    frame->ps = PS_UM | PS_EXCM | PS_WOE | PS_CALLINC(1);
    frame->a0 = 0;
    frame->a1 = sp;
    frame->a4 = 0;
    frame->lcount = 0;
}

// "lua:0x1a2c" (an address in the program's ELF file, for addr2line on its
// unstripped copy), "luamod.so:0x40" for a module or "libui.so.1:0x40" for
// a library, else the raw address.
static void describe(const proc_rec_t *rec, uintptr_t addr, char *buf, size_t size)
{
    uintptr_t elf_addr;
    const char *path;
    if (loader_code_address(rec->image, addr, &elf_addr)) {
        snprintf(buf, size, "%s:0x%x", rec->info.name, (unsigned)elf_addr);
    } else if (proc_dl_code_address(rec->modules, addr, &path, &elf_addr)
               || loader_library_code_address(rec->image, addr, &path, &elf_addr)) {
        const char *slash = strrchr(path, '/');
        snprintf(buf, size, "%s:0x%x", slash != NULL ? slash + 1 : path, (unsigned)elf_addr);
    } else {
        snprintf(buf, size, "0x%08x", (unsigned)addr);
    }
}

// Where the handler sends a faulted process: report and end it. Its image
// and modules change only in its own task (this one), so they can be read
// without the lock.
static void end_faulted(void)
{
    proc_rec_t *rec = proc_lock_self();
    proc_fault_t fault = rec->fault;
    proc_unlock();
    const fault_kind_t *kind = kind_of(fault.cause);

    char at[48];
    describe(rec, fault.pc[0], at, sizeof at);
    char address[24] = "";
    if (kind->has_address)
        snprintf(address, sizeof address, ", address 0x%08x", (unsigned)fault.addr);
    ESP_LOGE(TAG, "%d %s faulted: %s at %s%s", rec->info.pid, rec->info.name, kind->name, at,
             address);
    char trace[PROC_FAULT_FRAMES * 32] = "";
    size_t used = 0;
    for (int i = 1; i < fault.frames && used < sizeof trace; i++) {
        describe(rec, fault.pc[i], at, sizeof at);
        used += snprintf(trace + used, sizeof trace - used, " %s", at);
    }
    if (fault.frames > 1)
        ESP_LOGE(TAG, "%d called from%s", rec->info.pid, trace);
    proc_end_fault(kind->exit_code);
}

static void install(void *arg)
{
    (void)arg;
    int core = xPortGetCoreID();
    for (size_t i = 0; i < KINDS; i++) {
        xt_exc_handler old = xt_set_exception_handler(kinds[i].cause, fault_handler);
        previous[core][i] = old != NULL ? old : xt_unhandled_exception;
    }
}

void proc_fault_init(void)
{
    install(NULL);
#if !CONFIG_FREERTOS_UNICORE
    ESP_ERROR_CHECK(esp_ipc_call_blocking(!xPortGetCoreID(), install, NULL));
#endif
}
