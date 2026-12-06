// kshell's temporary feature tests: the `test` help section.
//
// A test for a feature under construction lives in its own file,
// kshell_test_NAME.c, with one function `void kshell_test_NAME(int argc,
// char **argv)` declared here and one row in kshell.c's command table
// (section "test"). Removing the test is deleting both. kshell runs with
// the computer frozen, so a test sees the hardware and the kernel's state
// undisturbed; it must not wait for another task to do something.
#pragma once

// No tests at the moment.
