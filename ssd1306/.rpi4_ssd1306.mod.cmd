savedcmd_rpi4_ssd1306.mod := printf '%s\n'   rpi4_ssd1306.o | awk '!x[$$0]++ { print("./"$$0) }' > rpi4_ssd1306.mod
