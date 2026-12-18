// ftp_conn.h: the Connect dialog of the FTP window (17.2c1).
#ifndef FTP_CONN_H
#define FTP_CONN_H

#include <stdbool.h>

#include "ui.h"

typedef struct {
    char host[256];
    int port;
    char user[64];    // "" = anonymous
    char pass[128];
} fc_params;

// Ask for host, port, user and password, starting from *p. true on OK (*p filled in, port
// 1-65535, host not empty); false on Cancel. focus_pass: the password field starts focused.
bool fc_dialog(ui_window *owner, fc_params *p, bool focus_pass);

#endif
