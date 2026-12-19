// SMTP client for the mail library (task 8.18d): sends one message, blocking,
// on mail_conn (TCP, TLS). One call = one connection: connect, EHLO, STARTTLS
// when the port is not an implicit-TLS one, AUTH, MAIL FROM, RCPT TO, DATA, QUIT.
//
// Fails with -1 and errno: ECONNREFUSED, EHOSTUNREACH, ETIMEDOUT, ECANCELED,
// EACCES (AUTH refused, 535: check the App Password), EPROTO (the server's
// refusal of any other step, an unexpected reply, or no STARTTLS offered on a
// plain port: the password is never sent in the clear), EIO (connection lost),
// EINVAL (an address with a control character, a space or angle brackets),
// ENOMEM. err gets a sentence naming the step and the server's reply line
// ("RCPT TO <x@y>: 550 5.1.1 no such user").
#pragma once
#include <stddef.h>

#include "mail_conn.h"

// Sends msg[0..len) from the envelope sender `from` to the nrcpt addresses
// rcpt[] (bare addresses, no names). The message is sent as it is, except that
// bare LF becomes CRLF, a line starting with "." is dot-stuffed and a final CRLF
// is added if missing. One refused recipient fails the whole send.
int smtp_send(const mail_server_t *s, const char *from, const char *const *rcpt, size_t nrcpt,
              const char *msg, size_t len, char *err, size_t errlen);
