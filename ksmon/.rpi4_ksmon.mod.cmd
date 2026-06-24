savedcmd_rpi4_ksmon.mod := printf '%s\n'   ksmon_main.o ksmon_cpu.o ksmon_sched.o ksmon_led.o | awk '!x[$$0]++ { print("./"$$0) }' > rpi4_ksmon.mod
