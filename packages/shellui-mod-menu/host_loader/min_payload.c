#include <fcntl.h>
#include <stdint.h>
#include <unistd.h>
typedef struct { uint64_t getpid_addr, dlsym_addr, debug_out_addr, pthread_create_addr; } Boot;
typedef void (*dbg_fn)(int, const char*);
static dbg_fn g_dbg;
static void say(const char* s) { if (g_dbg) g_dbg(0, s); }
static void try_path(const char* path, const char* tag) {
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) { write(fd, tag, 16); close(fd); say("OPEN OK"); } else say("OPEN FAIL");
}
void _start(void* arg) {
    Boot* b = (Boot*)arg;
    if (b) g_dbg = (dbg_fn)b->debug_out_addr;
    say("TTCOV_MIN payload alive");
    try_path("/user/data/ttpc/min_libc.log", "userdata-ttpc-open-ok\n");
    try_path("/user/data/overlay/min_libc.log", "userdata-overlay-open-ok\n");
    try_path("/system_tmp/min_libc.log", "systemtmp-open-ok\n");
    for (;;) usleep(1000000);
}
