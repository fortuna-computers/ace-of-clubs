# make test (test-sdk): ACE_USES builds and links the libraries named and the
# ones they need (16.72). The same program as CMakeLists.txt, byte for byte.
include ../../sdk/ace.mk

$(ACE_BUILD)/uses: ACE_USES = ui
$(ACE_BUILD)/uses: uses.c $(ACE_DEPS)
	$(ACE_LINK)
