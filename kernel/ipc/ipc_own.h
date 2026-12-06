// What the ipc module's files share. Private to the ipc module.
#pragma once

// Mount /mq (ipc_vfs.c). Returns 0, or -1 (logged) when it fails.
int ipc_mount_dir(void);
