# gemfetch (task 17.19b), the Gemini library's test program, without a network: usage,
# a bad URL and a refused port on loopback. Real handshakes, statuses and the known-hosts
# store are test_gemini.py's (a TLS server on the Pi, over Wi-Fi).
% timeout 30

$ /sd/tests/gemfetch
usage: gemfetch [-k KNOWN_FILE] URL
? 2
$ /sd/tests/gemfetch -k
usage: gemfetch [-k KNOWN_FILE] URL
? 2
$ /sd/tests/gemfetch a b
usage: gemfetch [-k KNOWN_FILE] URL
? 2

# --- a bad URL
$ /sd/tests/gemfetch http://x/
gemfetch: http://x/: not a gemini URL
? 1
$ /sd/tests/gemfetch gemini://127.0.0.1:0/
gemfetch: gemini://127.0.0.1:0/: bad port
? 1
$ /sd/tests/gemfetch 'gemini://[::1]/'
gemfetch: gemini://[::1]/: IPv6 not supported
? 1

# --- a port nobody listens on
$ /sd/tests/gemfetch gemini://127.0.0.1:5999/
~ gemfetch: 127\.0\.0\.1: .+
? 1
