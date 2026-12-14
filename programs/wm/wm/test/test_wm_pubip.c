// Host unit tests for the public IP lookup's rules (wm_pubip_parse.c, task 9.18c).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "wm_pubip_parse.h"

static bool answer(const char *r, char out[16])
{
    return pubip_response(r, strlen(r), out);
}

int main(void)
{
    pubip_url u;
    assert(pubip_url_parse("http://api.ipify.org/", &u));
    assert(!strcmp(u.host, "api.ipify.org") && u.port == 80 && !strcmp(u.path, "/"));
    assert(pubip_url_parse("http://h:8080", &u));
    assert(!strcmp(u.host, "h") && u.port == 8080 && !strcmp(u.path, "/"));
    assert(pubip_url_parse("http://h/a/b?x=1", &u) && !strcmp(u.path, "/a/b?x=1"));
    assert(!pubip_url_parse("https://x/", &u));
    assert(!pubip_url_parse("ftp://x", &u));
    assert(!pubip_url_parse("http://", &u));
    assert(!pubip_url_parse("http:///p", &u));
    assert(!pubip_url_parse("http://h:/", &u));
    assert(!pubip_url_parse("http://h:99999/", &u));
    assert(!pubip_url_parse("", &u));
    assert(!pubip_url_parse(NULL, &u));

    char req[200];
    pubip_url_parse("http://api.ipify.org/", &u);
    assert(pubip_request(&u, req, sizeof req));
    assert(!strcmp(req, "GET / HTTP/1.0\r\nHost: api.ipify.org\r\nUser-Agent: ace-wm\r\n\r\n"));
    assert(!pubip_request(&u, req, 20));

    char ip[16];
    assert(answer("HTTP/1.1 200 OK\r\nServer: x\r\n\r\n203.0.113.5\n", ip));
    assert(!strcmp(ip, "203.0.113.5"));
    assert(answer("HTTP/1.0 200 OK\n\n  8.8.4.4  ", ip) && !strcmp(ip, "8.8.4.4"));
    assert(!answer("HTTP/1.1 404 Not Found\r\n\r\n1.2.3.4", ip));
    assert(!answer("HTTP/1.1 200 OK\r\n\r\n<html>hi</html>", ip));
    assert(!answer("HTTP/1.1 200 OK\r\n\r\n256.1.1.1", ip));
    assert(!answer("HTTP/1.1 200 OK\r\n\r\n1.2.3", ip));
    assert(!answer("HTTP/1.1 200 OK\r\n\r\n1.2.3.4.5", ip));
    assert(!answer("HTTP/1.1 200 OK\r\n\r\n", ip));
    assert(!answer("HTTP/1.1 200 OK\r\nX: 1.2.3.4", ip));
    assert(!answer("", ip));
    puts("test_wm_pubip: ok");
    return 0;
}
