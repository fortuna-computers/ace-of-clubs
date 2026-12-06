# Builds the sample program with the SDK's make recipe:
#   make      -> build/hello
# Then copy build/hello to the SD card and run it (/sd/hello).
include ../ace.mk

all: $(ACE_BUILD)/hello

# ACE_STACK_SIZE is here only to show the option: 8 KB (the default) is plenty.
$(ACE_BUILD)/hello: ACE_STACK_SIZE = 16384
$(ACE_BUILD)/hello: hello.c $(ACE_DEPS)
	$(ACE_LINK)

clean:
	rm -rf $(ACE_BUILD)

.PHONY: all clean
