# kshell.h

kshell: the kernel shell, a small monitor built into the kernel for
emergencies, debugging and temporary feature tests.

It is a kernel task, not a process. Entering it freezes the computer:
no other task runs while it is up, and on `exit` everything goes on
exactly where it stopped. It talks to the serial terminal (UART0) itself,
without the TTY, so it keeps working when the rest has failed.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`kshell_init`](#kshell_init)
- [`kshell_enter`](#kshell_enter)

## kshell_init

### Synopsis

```c fragment
esp_err_t kshell_init(void);
```

### Description

Create the kshell task (and its helpers) and make the BOOT button (GPIO 0)
a request to enter it. Call once at boot, after proc_init. A button that
can't be set up is logged, not an error.

## kshell_enter

### Synopsis

```c fragment
void kshell_enter(void);
```

### Description

Enter kshell: the computer freezes and kshell takes the serial terminal.
Returns at once; a caller on the other core may run on briefly before the
freeze takes hold. A request while kshell runs does nothing. Any task may
call it; programs call it as ace_kshell() (<ace.h>).
