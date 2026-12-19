# make test (test-sdk): a program that uses a shared library's variable must
# fail the SDK's check ("libraries share functions only"; 16.58b).
include ../../sdk/ace.mk

$(ACE_BUILD)/usevar: usevar.c $(ACE_BUILD)/libvar.so.1 $(ACE_DEPS)
	$(ACE_LINK)

$(ACE_BUILD)/libvar.so.1: libvar.c $(ACE_DEPS)
	$(ACE_LINK_LIBRARY)
