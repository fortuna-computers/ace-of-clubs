// uname(): the name and version of the system (Ace of Clubs, task 18.3.1).
// The toolchain has no <sys/utsname.h>. Fields are NUL-terminated; see
// doc/developer/posix/utsname.md for their values.
#ifndef _ACE_SYS_UTSNAME_H_
#define _ACE_SYS_UTSNAME_H_

#define _UTSNAME_LENGTH 65

struct utsname {
    char sysname[_UTSNAME_LENGTH];    // "Ace of Clubs"
    char nodename[_UTSNAME_LENGTH];   // the host name (wifi.hostname)
    char release[_UTSNAME_LENGTH];    // the firmware version, e.g. "0.1"
    char version[_UTSNAME_LENGTH];    // "<git hash> <build date>"
    char machine[_UTSNAME_LENGTH];    // "esp32s3"
};

#ifdef __cplusplus
extern "C" {
#endif

// Fills *name. Returns 0, or -1 with errno EFAULT when name is NULL.
int uname(struct utsname *name);

#ifdef __cplusplus
}
#endif

#endif
