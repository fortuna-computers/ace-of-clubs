// Shim for musl's regerror.c (ACE port): no message catalogs, messages stay
// in English.
#pragma once
#define LCTRANS_CUR(msg) (msg)
