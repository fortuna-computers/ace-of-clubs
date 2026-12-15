// init's request queue /init (task 3.14a): the service manager's requests from
// the client library (sdk/service/), answered from init_service.c.
#pragma once

// Create the queue /init (logs on failure; init then runs without it).
void ctl_open(void);

// Answer every request waiting on the queue; returns at once when none is.
void ctl_poll(void);
