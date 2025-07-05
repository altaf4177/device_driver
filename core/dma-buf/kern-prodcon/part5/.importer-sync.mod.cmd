savedcmd_importer-sync.mod := printf '%s\n'   importer-sync.o | awk '!x[$$0]++ { print("./"$$0) }' > importer-sync.mod
