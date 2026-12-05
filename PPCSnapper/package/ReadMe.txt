PPCSnapper 0.1 - TAS3004 sound driver for the Power Mac G4 MDD
(Mac OS X Server 1.2 / Rhapsody 5.6)

Installed by PPCSnapper.pkg:
  /private/Drivers/ppc/PPCSnapper.config      the driver (loaded at boot)
  /usr/local/snapper/PPCSnapper-tools/        these tools
  /etc/startup/0700_Devices                   gains "driverLoader D=PPCSnapper";
                                              the original is 0700_Devices.pre-snapper

The installation does not load the driver; restart to start it.  Then:
  ./sndtest                       1 kHz test tone (see INSTALL.md for options)
  grep PPCSnapper /var/log/system.log
  sh snapper-log.sh               report for diagnosis (/tmp/snapper-report.txt)
  sh snapper-mode.sh probe|normal|debug|show   change the driver's table
  sh snapper-boot.sh disable|enable            stop / restart loading at boot
  sh snapper-uninstall.sh         remove everything (as root), then restart

Never unload the driver with kl_util; restart instead.
