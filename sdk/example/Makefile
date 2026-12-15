# Builds the sample program and Lua C module with the SDK's make recipe:
#   make      -> build/hello, build/hellomod.so
# Then copy build/hello to the SD card and run it (/sd/hello), and
# build/hellomod.so to /sd/lib/lua/ (require "hellomod" in lua).
include ../ace.mk

all: $(ACE_BUILD)/hello $(ACE_BUILD)/hellomod.so

# ACE_STACK_SIZE is here only to show the option: the default (8 KB) is plenty for this program; 16 KB is set to show the syntax.
$(ACE_BUILD)/hello: ACE_STACK_SIZE = 16384
$(ACE_BUILD)/hello: hello.c $(ACE_DEPS)
	$(ACE_LINK)

$(ACE_BUILD)/hellomod.so: hellomod.c $(ACE_DEPS)
	$(ACE_LINK_LUA_MODULE)

clean:
	rm -rf $(ACE_BUILD)

.PHONY: all clean
