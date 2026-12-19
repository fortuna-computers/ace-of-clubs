# Builds the sample program and Lua C module with the SDK's make recipe:
#   make      -> build/hello, build/hellomod.so, build/libhello.so.1, build/hellouse
# Then copy build/hello to the SD card and run it (/sd/hello), and
# build/hellomod.so to /sd/lib/lua/ (require "hellomod" in lua).
include ../ace.mk

all: $(ACE_BUILD)/hello $(ACE_BUILD)/hellomod.so $(ACE_BUILD)/libhello.so.1 $(ACE_BUILD)/hellouse

# ACE_STACK_SIZE is here only to show the option: the default (8 KB) is plenty for this program; 16 KB is set to show the syntax.
$(ACE_BUILD)/hello: ACE_STACK_SIZE = 16384
$(ACE_BUILD)/hello: hello.c $(ACE_DEPS)
	$(ACE_LINK)

$(ACE_BUILD)/hellomod.so: hellomod.c $(ACE_DEPS)
	$(ACE_LINK_LUA_MODULE)

# A shared library and a program that uses it (doc/developer/shared-libraries.md).
$(ACE_BUILD)/libhello.so.1: hellolib.c $(ACE_DEPS)
	$(ACE_LINK_LIBRARY)

$(ACE_BUILD)/hellouse: hellouse.c $(ACE_BUILD)/libhello.so.1 $(ACE_DEPS)
	$(ACE_LINK)

clean:
	rm -rf $(ACE_BUILD)

.PHONY: all clean
