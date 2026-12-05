#!/bin/sh
# snapper-boot.sh - make PPCSnapper load at every boot, or stop that.
# Run as root on the Rhapsody machine:
#   sh snapper-boot.sh enable    adds "driverLoader D=PPCSnapper" to /etc/startup/0700_Devices
#   sh snapper-boot.sh disable   removes it again
# A backup of the original script is kept as /etc/startup/0700_Devices.pre-snapper.
F=/etc/startup/0700_Devices
B=/etc/startup/0700_Devices.pre-snapper
case "$1" in
  enable)
    if grep -q 'D=PPCSnapper' $F; then echo "already enabled"; exit 0; fi
    [ -f $B ] || cp -p $F $B
    # insert after the PPCAwacs/Burgundy block (the line "    fi" that follows drvPPCBurgundy)
    awk '{ print } /driverLoader D=drvPPCBurgundy/ { getline; print; print "    driverLoader D=PPCSnapper"; }' $B > /tmp/snapper.$$ &&
      grep -q 'D=PPCSnapper' /tmp/snapper.$$ && cp /tmp/snapper.$$ $F
    rm -f /tmp/snapper.$$
    grep -n 'PPCAwacs\|Burgundy\|PPCSnapper' $F
    ;;
  disable)
    if [ -f $B ]; then cp -p $B $F; else grep -v 'D=PPCSnapper' $F > /tmp/snapper.$$ && cp /tmp/snapper.$$ $F; rm -f /tmp/snapper.$$; fi
    grep -n 'PPCSnapper' $F || echo "PPCSnapper no longer loaded at boot"
    ;;
  *) echo "usage: sh $0 enable|disable"; exit 2 ;;
esac
