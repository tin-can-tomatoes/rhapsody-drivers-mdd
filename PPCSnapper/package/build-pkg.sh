#!/bin/sh
# build-pkg.sh - build PPCSnapper.pkg with Apple's /usr/bin/package.
# Run as root inside Rhapsody (any 1.x system; the developer tools are not needed):
#     sh build-pkg.sh <PPCSnapper-bundle.tar> <PPCSnapper-tools.tar> <outdir>
# from this directory (it needs PPCSnapper.info, PPCSnapper.post_install,
# PPCSnapper.post_delete, snapper-uninstall.sh and ReadMe.txt next to it).
# Produces <outdir>/PPCSnapper.pkg and <outdir>/PPCSnapper.pkg.tar.
BUNDLE=$1; TOOLS=$2; OUT=$3
SRC=`pwd`
if [ "`/usr/bin/id -u`" != 0 ]; then echo "run as root (owners in the archive must be root/wheel)"; exit 1; fi
if [ ! -f "$BUNDLE" -o ! -f "$TOOLS" -o -z "$OUT" ]; then echo "usage: sh build-pkg.sh bundle.tar tools.tar outdir"; exit 2; fi
case $BUNDLE in /*) ;; *) BUNDLE=$SRC/$BUNDLE ;; esac
case $TOOLS in /*) ;; *) TOOLS=$SRC/$TOOLS ;; esac
mkdir -p $OUT; OUT=`cd $OUT && pwd`
W=/tmp/PPCSnapper-root
rm -rf $W
mkdir -p $W/private/Drivers/ppc $W/usr/local/snapper
(cd $W/private/Drivers/ppc && tar xpf $BUNDLE) || exit 1
(cd $W/usr/local/snapper && tar xpf $TOOLS) || exit 1
cp $SRC/snapper-uninstall.sh $SRC/ReadMe.txt $W/usr/local/snapper/PPCSnapper-tools/
chown -R root.wheel $W
# The archive also holds entries for the parent directories; give them the
# modes they have on this system so unpacking does not change them.
for d in . private private/Drivers private/Drivers/ppc usr usr/local; do
    m=`/usr/bin/perl -e '@s=stat($ARGV[0]); printf "%o", $s[2] & 07777' /$d`
    chmod $m $W/$d
done
chmod 755 $W/usr/local/snapper $W/usr/local/snapper/PPCSnapper-tools
chmod 644 $W/usr/local/snapper/PPCSnapper-tools/*
chmod 755 $W/usr/local/snapper/PPCSnapper-tools/sndtest
find $W/private/Drivers/ppc/PPCSnapper.config -type d -exec chmod 555 {} \;
find $W/private/Drivers/ppc/PPCSnapper.config -type f -exec chmod 444 {} \;
ls -lR $W
cd $OUT && rm -rf PPCSnapper.pkg
/usr/bin/package $W $SRC/PPCSnapper.info -d $OUT || exit 1
cp $SRC/PPCSnapper.post_install $SRC/PPCSnapper.post_delete $OUT/PPCSnapper.pkg/
chmod 555 $OUT/PPCSnapper.pkg/PPCSnapper.post_install $OUT/PPCSnapper.pkg/PPCSnapper.post_delete
chown -R root.wheel $OUT/PPCSnapper.pkg
(cd $OUT && tar cf PPCSnapper.pkg.tar PPCSnapper.pkg)
ls -l $OUT/PPCSnapper.pkg; cat $OUT/PPCSnapper.pkg/PPCSnapper.sizes
/usr/bin/lsbom $OUT/PPCSnapper.pkg/PPCSnapper.bom
rm -rf $W
