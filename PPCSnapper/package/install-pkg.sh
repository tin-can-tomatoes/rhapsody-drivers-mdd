#!/bin/sh
# install-pkg.sh - install PPCSnapper.pkg from a shell, doing the same steps as
# Installer.app (Installer.app/Resources/installer_util): unpack the archive
# into the package's location, write the receipt into /Local/Library/Receipts,
# run the post_install script.  Run as root:
#     sh install-pkg.sh /path/to/PPCSnapper.pkg
P=${1:-PPCSnapper.pkg}
N=`basename $P .pkg`
R=/Local/Library/Receipts
L=/
if [ "`/usr/bin/id -u`" != 0 ]; then echo "run this as root"; exit 1; fi
if [ ! -f $P/$N.pax.gz -o ! -f $P/$N.info ]; then echo "$P is not an installer package"; exit 1; fi
P=`cd $P && pwd`
if [ -f $P/$N.pre_install ]; then
    $P/$N.pre_install $P $L || { echo "pre_install failed; nothing installed"; exit 1; }
fi
echo "unpacking $N.pax.gz into $L"
(cd $L && /bin/pax -r -z -p e -f $P/$N.pax.gz) || { echo "unpacking failed"; exit 1; }
for f in `/usr/bin/lsbom -s $P/$N.bom`; do
    [ -e "$L/$f" ] || { echo "unpacking incomplete: $f missing"; exit 1; }
done
rm -rf $R/$N.pkg
mkdir -p -m 755 $R/$N.pkg
(cd $P && for f in $N.info $N.sizes $N.tiff $N.bom $N.pre_install $N.post_install $N.pre_delete $N.post_delete software_version; do
    [ -f $f ] && cp -p $f $R/$N.pkg/; done)
echo installed > $R/$N.pkg/$N.status
echo $L > $R/$N.pkg/$N.location
echo "receipt written to $R/$N.pkg"
if [ -f $P/$N.post_install ]; then
    $P/$N.post_install $P $L || { echo "post_install reported a problem (see above)"; exit 1; }
fi
echo "done. Restart the computer to start the driver."
