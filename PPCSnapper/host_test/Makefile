# Host-side unit test of the hardware layer against mocked hardware.
#   make        builds and runs (needs gcc with 32-bit support: gcc-multilib)
SRC = ../PPCSnapper.drvproj/PPCSnapper.lksproj
CFLAGS = -m32 -g -O1 -Wall -Wno-builtin-declaration-mismatch -DSN_HOST_TEST -I. -I$(SRC)

run: sn_test
	./sn_test

sn_test: test_main.c mock.c mock.h sn_host.h $(SRC)/snapper_hw.c $(SRC)/snapper_hw.h
	$(CC) $(CFLAGS) -o $@ test_main.c mock.c $(SRC)/snapper_hw.c

clean:
	rm -f sn_test
