/*
 * TTPC ShellUI overlay host (ps5-new-overlay / John Tornblom loader sources, GPL-3.0).
 *
 * Injects the embedded TTPC menu overlay payload into SceShellUI. Safe to start at boot via a
 * payload loader or nexHEN payloads.ini: it retries while SceShellUI is still starting and does
 * nothing if the overlay is already running (fresh /system_tmp/ttpc_overlay_ready heartbeat).
 */
#include "proc.h"
#include "ucred.h"
#include "injector.h"
#include "../common/log.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

extern uint8_t overlay_payload_start[];
extern uint32_t overlay_payload_size;

#define OVERLAY_READY "/system_tmp/ttpc_overlay_ready"

static int overlay_ready_fresh(void) {
    struct stat st;
    if (stat(OVERLAY_READY, &st) != 0) return 0;
    time_t now = time(NULL);
    return (now >= st.st_mtime - 5) && (now - st.st_mtime <= 6);
}

int main(int argc, char const* argv[]) {
    (void)argc;
    (void)argv;

    overlay_log_init();
    LOG_INFO("==================================================");
    LOG_INFO("TTPC overlay host starting");
    LOG_INFO("==================================================");
    LOG_INFO("Embedded overlay payload size: %u bytes", overlay_payload_size);

    if (overlay_ready_fresh()) {
        LOG_INFO("overlay is already running (fresh heartbeat %s) - nothing to do", OVERLAY_READY);
        return 0;
    }

    pid_t self = getpid();
    LOG_INFO("Current host PID: %d. Escalating privileges...", self);

    jailbreak_process(self);
    LOG_INFO("jailbreak_process completed for PID: %d", self);

    uint64_t orig_authid = set_ucred_to_ptrace();
    LOG_INFO("set_ucred_to_ptrace original_authid: 0x%lx", (unsigned long)orig_authid);

    /* SceShellUI can still be starting when this runs at boot: wait up to 20 s. */
    pid_t shellui_pid = -1;
    for (int i = 0; i < 40; ++i) {
        shellui_pid = find_process_by_name("SceShellUI");
        if (shellui_pid > 0) break;
        usleep(500000);
    }
    if (shellui_pid <= 0) {
        LOG_ERROR("Could not find SceShellUI process after 20 s");
        restore_authid(orig_authid);
        return -1;
    }

    LOG_INFO("Found SceShellUI PID: %d. Injecting overlay payload...", shellui_pid);
    if (!inject_elf_into_pid(shellui_pid, overlay_payload_start)) {
        LOG_ERROR("Failed to inject overlay payload into SceShellUI");
        restore_authid(orig_authid);
        return -1;
    }

    LOG_INFO("Overlay successfully injected into SceShellUI");
    restore_authid(orig_authid);
    return 0;
}
