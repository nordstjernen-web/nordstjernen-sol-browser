/* audio_sandbox_linux.c: confines the audio helper's processes with Landlock and seccomp. */
#define _GNU_SOURCE 1
#include <limits.h>
#include <unistd.h>
#include <glib.h>

#include "audio_sandbox.h"
#include "media_os.h"

void ns_security_add_writable_dir(const char *dir);
void ns_security_sandbox_init(const char *self_exe);
void ns_security_seccomp_init(void);
void ns_security_runtime_dir_read_only(void);
void ns_security_config_dir_read_only(void);
void ns_security_landlock_scope_abstract_sockets(void);
void ns_security_seccomp_deny_unix_sockets(void);
void ns_security_seccomp_deny_exec_memory(void);
void ns_security_seccomp_deny_memfd(void);
void ns_security_seccomp_deny_sysv_ipc(void);

static void
sandbox_enter(int decodes)
{
    ns_security_runtime_dir_read_only();
    ns_security_config_dir_read_only();
    ns_security_landlock_scope_abstract_sockets();
    ns_security_seccomp_deny_unix_sockets();
    ns_security_seccomp_deny_exec_memory();
    if (decodes) {
        ns_security_seccomp_deny_memfd();
        ns_security_seccomp_deny_sysv_ipc();
    }
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    self[n > 0 ? n : 0] = '\0';
    ns_security_sandbox_init(n > 0 ? self : NULL);
    ns_security_seccomp_init();
}

void
ns_audio_sandbox_decoder(const char *tmp_dir)
{
    g_setenv("ORC_CODE", "backup", TRUE);
    ns_os_media_preinit();
    ns_security_add_writable_dir(tmp_dir);
    sandbox_enter(1);
}

void
ns_audio_sandbox_output(void)
{
    sandbox_enter(0);
}
