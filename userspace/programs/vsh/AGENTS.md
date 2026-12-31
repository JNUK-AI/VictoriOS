# Vsh Maintenance

Read the repository engineering guide first.
Update [the model](models/sysml/VshModel.sysml) before changing behaviour.
Run the `vsh_tests` target, its CTest entry, and the local proofs.
Keep `/bin/sh` (`ports/xcu/xcu_sh.c`) untouched and maintain zero core OS back-dependencies.
