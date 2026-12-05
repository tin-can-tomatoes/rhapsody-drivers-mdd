#!/bin/sh
# snapper-mode.sh - switch the installed PPCSnapper driver's tables.
# Run as root on the Rhapsody machine:
#   sh snapper-mode.sh probe    checks only: logs everything, touches no hardware, does not attach
#   sh snapper-mode.sh normal   attach and play (Debug Level 1)
#   sh snapper-mode.sh debug    attach and play with detailed logging (Debug Level 2)
#   sh snapper-mode.sh show     print the current settings
# Changes take effect at the next "driverLoader D=PPCSnapper" (in practice: after a reboot,
# because a loaded driver cannot be unloaded safely).
D=/private/Drivers/ppc/PPCSnapper.config
case "$1" in
  probe)  PO=Yes; DL=2 ;;
  normal) PO=No;  DL=1 ;;
  debug)  PO=No;  DL=2 ;;
  show)   grep -h '"Probe Only"\|"Debug Level"\|"Matching"\|"Instance"' $D/Default.table; exit 0 ;;
  *) echo "usage: sh $0 probe|normal|debug|show"; exit 2 ;;
esac
for t in Default.table; do
  f=$D/$t
  [ -f $f ] || { echo "missing $f"; exit 1; }
  chmod 644 $f
  sed -e 's/^"Probe Only" = .*/"Probe Only" = "'$PO'";/' \
      -e 's/^"Debug Level" = .*/"Debug Level" = "'$DL'";/' $f > /tmp/snapper.$$ &&
    cp /tmp/snapper.$$ $f
  rm -f /tmp/snapper.$$
  chown root.wheel $f
  chmod 444 $f
done
echo "PPCSnapper tables now: Probe Only = $PO, Debug Level = $DL"
