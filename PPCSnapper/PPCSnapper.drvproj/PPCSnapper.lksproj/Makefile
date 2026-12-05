#
# PPCSnapper kernel server (kernelserver.make): produces PPCSnapper_reloc.
#

NAME = PPCSnapper

PROJECTVERSION = 1.0
PROJECT_TYPE = Kernel Server
LANGUAGE = English

CLASSES = PPCSnapper.m
CFILES = snapper_hw.c
HFILES = PPCSnapper.h snapper_hw.h

OTHERSRCS = Makefile.preamble Makefile Makefile.postamble Load_Commands.sect compat

MAKEFILEDIR = $(MAKEFILEPATH)/pb_makefiles
CODE_GEN_STYLE = DYNAMIC
MAKEFILE = kernelserver.make
LIBS =
DEBUG_LIBS = $(LIBS)
PROF_LIBS = $(LIBS)

NEXTSTEP_PB_CFLAGS =
NEXTSTEP_OBJCPLUS_COMPILER = /usr/bin/cc

include $(MAKEFILEDIR)/platform.make

-include Makefile.preamble

include $(MAKEFILEDIR)/$(MAKEFILE)

-include Makefile.postamble

-include Makefile.dependencies
