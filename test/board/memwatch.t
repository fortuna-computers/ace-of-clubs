# memwatch (task 16.52): the one-line form and the CSV logger.
% timeout 60

$ memwatch | grep -c '^internal free=[0-9]* largest=[0-9]* min=[0-9]* total=[0-9]* psram free=[0-9]* largest=[0-9]* procs=[0-9]*$'
1
$ memwatch > /tmp/mw1; lua -e 'local s = io.open("/tmp/mw1"):read("a") local f, l, t = s:match("free=(%d+) largest=(%d+) min=%d+ total=(%d+)") f, l, t = tonumber(f), tonumber(l), tonumber(t) print(l <= f and f <= t)'
true
$ memwatch -x; echo $?
usage: memwatch [-l FILE [-i SECONDS]]
2
$ memwatch -l /tmp/mw.csv -i 0; echo $?
memwatch: bad interval "0" (1-86400)
2
$ memwatch -l /sd/nonexistent/x.csv; echo $?
memwatch: /sd/nonexistent/x.csv: No such file or directory
1
$ rm -f /sd/mw.csv
# the 4.5 s is the logging time under test (about four samples at -i 1)
$ lua -e 'P = require("posix") pid = P.spawn({"/sys/sh/memwatch", "-l", "/sd/mw.csv", "-i", "1"}) P.sleep(4.5) P.kill(pid, 15) P.wait(pid)'
$ lua -e 'local n = 0 for l in io.lines("/sd/mw.csv") do if l:match("^%d") then n = n + 1 end end print(n >= 3)'
true
$ grep -c '^# uptime_s,int_free,int_largest,int_min,psram_free,nprocs$' /sd/mw.csv
1
$ rm /sd/mw.csv
