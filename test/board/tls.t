# TLS (task 8.11) without a network: tlstest's checks on loopback (errno
# cases, handshakes failing against plain-text servers, the handshake
# timeout), and fetch's https errors against nc. Real handshakes, the
# certificate checks and the session limit are test_tls.py's (a TLS server
# on the Pi, over Wi-Fi).
% timeout 30

$ /sd/tests/tlstest
...
~ tlstest: \d+ passed, 0 failed

# --- fetch: a server that is not TLS
$ printf 'HTTP/1.0 200 OK\r\n\r\nplain\n' > R
# nc -l has no ready signal: the sleeps after each listener stay.
$ nc -l 8443 < R > Q & sleep 1; fetch https://127.0.0.1:8443/
~ \[\d+\]
~ fetch: 127\.0\.0\.1: TLS: .+
...
? 1
$ sleep 1

# --- fetch: the CA file
$ nc -l 8444 < R > Q & sleep 1; fetch --cacert /sd/no/such.pem https://127.0.0.1:8444/
~ \[\d+\]
fetch: 127.0.0.1: TLS: CA file: /sd/no/such.pem: No such file or directory
...
? 1
$ sleep 1
$ nc -l 8445 < R > Q & sleep 1; fetch --cacert=/sd/tests/hello.txt https://127.0.0.1:8445/
~ \[\d+\]
fetch: 127.0.0.1: TLS: CA file: /sd/tests/hello.txt: no usable certificate in it
...
? 1
$ sleep 1

# --- fetch: usage
$ fetch https://127.0.0.1:8446/ --cacert
usage: fetch [-fiIksvL] [-o file | -O] [-d data] [-X method] [-H header]...
             [--cacert file] url
? 2
$ fetch --bogus https://x/
usage: fetch [-fiIksvL] [-o file | -O] [-d data] [-X method] [-H header]...
             [--cacert file] url
? 2
# -k and --cacert mean nothing to http
$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\nhello\n' > R
$ nc -l 8447 < R > Q & sleep 1; fetch -k --cacert /sd/no/such.pem http://127.0.0.1:8447/
~ \[\d+\]
hello
