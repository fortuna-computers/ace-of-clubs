# Weather window (task 17.17b): `weather` against the real window manager and card, with `nc -l`
# on loopback as the Open-Meteo server (no Wi-Fi needed): usage (exit 2), no WM (exit 1), the
# first place of $HOME/.weather-places forecast when the window opens (the request as received,
# the log line, the window's title); a refused port leaves the window up with an error line;
# the default of `weather.units`; with no places the settings window opens by itself (17.17c). The look, switching places, the 7-day list and a real forecast
# are by hand (COVERAGE "Weather").
% needs card
% timeout 90

$ weather a; echo $?
usage: weather
2
$ weather
...
~ weather: can't reach the window manager: .*
? 1
$ config get weather.units
metric

# One place and a short forecast answer (one hour, one day) served as an HTTP response (built in pieces: the shell's line is short).
$ printf 'HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n' > RESP
$ printf '%s' '{"utc_offset_seconds":-10800,"timezone":"America/Sao_Paulo","current":{"time":1797739200,"temperature_2m":23.0,"apparent_temperature":21.0,"relative_humidity_2m":60,"is_day":1,"weather_code":2,"wind_speed_10m":15.0,"wind_direction_10m":45,"wind_gusts_10m":30.0,"pressure_msl":1015.0},' >> RESP
$ printf '%s' '"hourly":{"time":[1797739200],"apparent_temperature":[21.0],"precipitation_probability":[10],"rain":[0.0],"showers":[0.0],"snowfall":[0.0],"wind_speed_10m":[15.0],"wind_gusts_10m":[30.0],"weather_code":[2],"is_day":[1]},' >> RESP
$ printf '%s' '"daily":{"time":[1797735600],"weather_code":[2],"apparent_temperature_max":[25.0],"apparent_temperature_min":[17.0],"temperature_2m_max":[27.0],"temperature_2m_min":[18.0],"precipitation_sum":[1.5],"snowfall_sum":[0.0],"precipitation_probability_max":[40],"wind_speed_10m_max":[22.0],"sunrise":[1797757320],"sunset":[1797805080]}}' >> RESP
$ mkdir -p /sd/tmp/wt
$ printf 'Sao Paulo\t-23.5475\t-46.6361\tAmerica/Sao_Paulo\n' > /sd/tmp/wt/.weather-places
$ HOME=/sd/tmp/wt
$ WEATHER_API_URL=http://127.0.0.1:5303

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the forecast is fetched at start: the request, the log line, the window
$ nc -l 5303 < RESP > REQ & sleep 1; lua -e 'P=require("posix") e=P.open("wx.err","w") w=P.spawn({"/sys/wm/weather"}, {stderr=e}) P.sleep(4) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Weather"
...
$ head -1 REQ | cut -c1-33
GET /v1/forecast?latitude=-23.547
$ grep -c 'forecast_hours=48' REQ
1
$ cat wx.err
~ weather: GET /v1/forecast: 200, \d+ bytes, \d+ ms

# --- a refused port: an error line, the window stays
$ WEATHER_API_URL=http://127.0.0.1:5399
$ lua -e 'P=require("posix") e=P.open("wx2.err","w") w=P.spawn({"/sys/wm/weather"}, {stderr=e}) P.sleep(4) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Weather"
...
$ cat wx2.err
~ weather: GET /v1/forecast: 0, 0 bytes, \d+ ms
~ weather: /v1/forecast: connect to 127\.0\.0\.1 port 5399 failed: .*

# --- reading did not change the places file
$ cat /sd/tmp/wt/.weather-places
Sao Paulo	-23.5475	-46.6361	America/Sao_Paulo

# --- 17.17c: no places file: Settings opens by itself, and nothing is requested (no log line)
# until a search (port 5304 has no server: a request would log a failure)
$ rm /sd/tmp/wt/.weather-places
$ WEATHER_GEO_URL=http://127.0.0.1:5304
$ lua -e 'P=require("posix") e=P.open("wx3.err","w") w=P.spawn({"/sys/wm/weather"}, {stderr=e}) P.sleep(4) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Weather settings"
...
$ cat wx3.err
$ ls /sd/tmp/wt
