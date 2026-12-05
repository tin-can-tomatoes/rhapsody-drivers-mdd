#!/bin/sh
# snapper-log.sh - collect what is needed to diagnose PPCSnapper into one file.
#   sh snapper-log.sh [outfile]     (default /tmp/snapper-report.txt)
O=${1:-/tmp/snapper-report.txt}
{
  echo "== date"; date
  echo "== uname"; uname -a
  echo "== kernel messages from PPCSnapper (system.log)"
  grep 'PPCSnapper\|configureDriver\|could not allocate\|Driver PPCSnapper' /var/log/system.log | tail -300
  echo "== kern_loader status"; /usr/sbin/kl_util -s 2>&1
  echo "== driver tables"; grep -h . /private/Drivers/ppc/PPCSnapper.config/*.table
  echo "== boot script"; grep -n 'driverLoader' /etc/startup/0700_Devices
} > $O 2>&1
echo "wrote $O (`wc -l < $O` lines)"
