savedcmd_exporter-sync.mod := printf '%s\n'   exporter-sync.o | awk '!x[$$0]++ { print("./"$$0) }' > exporter-sync.mod
