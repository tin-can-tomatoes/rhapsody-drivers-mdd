#!/bin/sh
# snapper-uninstall.sh - remove the PPCSnapper package.
# Run as root:  sh /usr/local/snapper/PPCSnapper-tools/snapper-uninstall.sh
# Stops loading at boot (restores /etc/startup/0700_Devices), removes the
# driver bundle, the Installer receipt and the tools.  It never unloads a
# running driver (unloading DriverKit drivers can panic this kernel); the
# driver stays in memory until the next restart.
F=/etc/startup/0700_Devices
B=/etc/startup/0700_Devices.pre-snapper
T=/tmp/snapper.$$
if [ "`/usr/bin/id -u`" != 0 ]; then echo "run this as root"; exit 1; fi
if grep 'D=PPCSnapper' $F >/dev/null 2>&1; then
    grep -v 'driverLoader D=PPCSnapper' $F > $T
    if [ -f $B ] && cmp -s $T $B; then
        cp -p $B $F             # the saved original, with its original date
    else
        cp $T $F
    fi
    rm -f $T
    echo "removed PPCSnapper from $F"
fi
if [ -f $B ]; then
    if cmp -s $F $B; then
        rm -f $B
        echo "$F is identical to the saved original; backup removed"
    else
        echo "$F differs from $B (edited since installation?); backup kept"
    fi
fi
rm -rf /private/Drivers/ppc/PPCSnapper.config && echo "removed /private/Drivers/ppc/PPCSnapper.config"
rm -rf /Local/Library/Receipts/PPCSnapper.pkg && echo "removed the Installer receipt"
cd /
rm -rf /usr/local/snapper/PPCSnapper-tools && echo "removed /usr/local/snapper/PPCSnapper-tools"
rmdir /usr/local/snapper 2>/dev/null
echo "PPCSnapper removed. If the driver was running it stays loaded until you restart."
exit 0
