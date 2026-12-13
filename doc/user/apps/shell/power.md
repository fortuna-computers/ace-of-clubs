# halt and reboot

Shut the system down cleanly.

## Synopsis

```
halt
reboot
```

## Description

Both end every process, unmount the SD card (so it is safe to remove it), turn
Wi-Fi off and put the screen back in terminal mode. `halt` then shows "You can
turn off the power now." and idles until RESET or a power cycle; `reboot` starts
the system again. Neither asks for confirmation.

The Start menu's **Turn off...** and **Restart...** do the same.
