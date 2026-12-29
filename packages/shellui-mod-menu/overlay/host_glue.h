// TTPC compact ShellUI overlay - shared host glue types.
// License: GPL-3.0-or-later.
#pragma once
#include <stdio.h>
#include <unistd.h>

namespace ttpcov {

struct PadState {
    unsigned int buttons = 0;
    unsigned char lx = 128, ly = 128, rx = 128, ry = 128, l2 = 0, r2 = 0;
};

// Layout-compatible prefix of ps5-new-overlay PayloadBootstrapArgs (common/bootstrap.h + libpad fields at end).
// The ShellUI host loader passes this pointer as the payload thread argument; using its pre-resolved Mono pointers
// avoids kernel_dynlib_handle/dlsym failing from the injected ShellUI thread.
struct TtpcBootstrap {
    unsigned long long getpid_addr, dlsym_addr, debug_out_addr, pthread_create_addr;
    unsigned libkernel_handle, _pad0; unsigned long long libkernel_mapbase;
    unsigned libkernelsys_handle, _pad1; unsigned long long libkernelsys_mapbase;
    unsigned libmono_handle, _pad2; unsigned long long libmono_mapbase;
    unsigned libnetctl_handle, _pad3; unsigned long long libnetctl_mapbase;
    unsigned long long mprotect_addr;
    unsigned long long telemetry[12];
    unsigned long long mono_get_root_domain, mono_domain_get, mono_domain_assembly_open, mono_assembly_get_image,
        mono_class_from_name, mono_class_get_method_from_name, mono_class_get_property_from_name,
        mono_property_get_get_method, mono_property_get_set_method, mono_compile_method, mono_runtime_invoke,
        mono_runtime_object_init, mono_object_new, mono_object_unbox, mono_string_new, mono_string_to_utf8,
        mono_thread_attach, mono_thread_current, mono_thread_detach;
    unsigned libpad_handle, _pad4; unsigned long long libpad_mapbase;
    unsigned long long scePadReadState, scePadGetHandle, scePadInit, scePadOpen;
};
extern "C" void ttpcov_set_bootstrap(void* arg);

// Capture lease files shared with the game plugin (TTPC-PS5 v0.60+):
//   request: <data>/overlay_capture.txt  (created by the overlay while open; plugin neutralises the game pad)
//   ack:     <data>/overlay_capture_ack.txt (created by the game plugin when it sees the request)
// v1.07: data dir is /user/data/ttpc, falling back to the legacy /user/data/ttc when the new dir does not exist yet
// (ShellUI sandbox maps /user/data -> the console's /data).
inline const char* data_root() { return access("/user/data/ttpc", F_OK) == 0 ? "/user/data/ttpc" : "/user/data/ttc"; }
inline const char* capture_request_path() { static char b[160]; snprintf(b, sizeof(b), "%s/overlay_capture.txt", data_root()); return b; }
inline const char* capture_ack_path() { static char b[160]; snprintf(b, sizeof(b), "%s/overlay_capture_ack.txt", data_root()); return b; }

} // namespace ttpcov
