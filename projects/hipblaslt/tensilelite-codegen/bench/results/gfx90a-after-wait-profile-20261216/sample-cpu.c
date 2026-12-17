// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#define _GNU_SOURCE
#include <fcntl.h>
#include <dlfcn.h>
#include <link.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/time.h>
#include <ucontext.h>
#include <unistd.h>

static uintptr_t base, low, high;
static volatile sig_atomic_t count;
static uintptr_t pcs[4096];
static int output = -1;

static int find_main(struct dl_phdr_info *info, size_t unused, void *data)
{
    (void)unused;
    (void)data;
    if (info->dlpi_name[0])
        return 0;
    base = info->dlpi_addr;
    low = UINTPTR_MAX;
    for (unsigned i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr) *header = &info->dlpi_phdr[i];
        if (header->p_type != PT_LOAD || !(header->p_flags & PF_X))
            continue;
        uintptr_t start = base + header->p_vaddr, end = start + header->p_memsz;
        if (start < low) low = start;
        if (end > high) high = end;
    }
    return 1;
}

static void sample(int signo, siginfo_t *info, void *opaque)
{
    (void)signo;
    (void)info;
    uintptr_t rip = (uintptr_t)((ucontext_t *)opaque)->uc_mcontext.gregs[REG_RIP];
    sig_atomic_t i = count;
    if (i < (sig_atomic_t)(sizeof(pcs) / sizeof(pcs[0]))) {
        pcs[i] = (rip >= low && rip < high) ? rip - base : 0;
        count = i + 1;
    }
}

__attribute__((constructor)) static void start(void)
{
    const char *path = getenv("TL_DAG_SAMPLE_PATH");
    if (!path)
        return;
    output = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    if (output < 0)
        _exit(125);
    dl_iterate_phdr(find_main, 0);
    struct sigaction action = {.sa_sigaction = sample, .sa_flags = SA_SIGINFO | SA_RESTART};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGPROF, &action, 0) != 0)
        _exit(126);
    struct itimerval timer = {{0, 1000}, {0, 1000}};
    if (setitimer(ITIMER_PROF, &timer, 0) != 0)
        _exit(127);
}

__attribute__((destructor)) static void finish(void)
{
    if (output < 0)
        return;
    struct itimerval timer = {{0, 0}, {0, 0}};
    setitimer(ITIMER_PROF, &timer, 0);
    size_t bytes = count * sizeof(pcs[0]);
    if (write(output, pcs, bytes) != (ssize_t)bytes)
        _exit(124);
    close(output);
}
