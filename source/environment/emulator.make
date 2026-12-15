# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      emulator.make
#       Purpose :   Build and run an application under the runtime (SDL emulator)
#       Date :      11th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       "make emulator" in an application directory compiles the application with the
#       runtime (in build/emulator), and copies the executable to the top level build
#       directory, as build/$(APPNAME), so it can be run without make. It uses the current
#       directory as its storage (the SD card), or the one -storage gives ; --help lists the
#       options.
#
#       "make run" does that, then runs it in $(ROOTDIR)runtime/storage, so files are read
#       from and written to there.
#
#       An application can set RUNDEPS (made first, by emulator and run) and RUNARGS (the
#       runtime's options, such as -load <file> -run <address>) before including this ; ARGS
#       adds more on the make command line, e.g. make run ARGS=-debug.
#
EMULATOR_BUILD = $(CURDIR)/build/emulator
#
#       On Windows (MSYS2) CMake wants C:/... paths, not /c/..., and the MSYS makefiles.
#
ifeq ($(OS_NAME),Windows)
CMAKEPATH = $(shell cygpath -m $(1))
CMAKEGENERATOR = -G "MSYS Makefiles"
EXESUFFIX = .exe
else
CMAKEPATH = $(1)
CMAKEGENERATOR =
EXESUFFIX =
endif

emulator: $(RUNDEPS)
	cmake $(CMAKEGENERATOR) -S $(call CMAKEPATH,$(ROOTDIR)runtime) -B $(call CMAKEPATH,$(EMULATOR_BUILD)) -DROOTDIR=$(call CMAKEPATH,$(ROOTDIR)) -DAPPDIR=$(call CMAKEPATH,$(CURDIR)) -DBACKSLASH=$(BACKSLASH) -DCPU_DEBUGGER=$(if $(filter 1,$(CPU_DEBUGGER)),ON,OFF)
	$(MAKE) -C $(EMULATOR_BUILD) -j10
	mkdir -p $(ROOTDIR)../build
	cp $(EMULATOR_BUILD)/runtime$(EXESUFFIX) $(ROOTDIR)../build/$(APPNAME)$(EXESUFFIX)

run: $(RUNDEPS) emulator
	mkdir -p $(ROOTDIR)runtime/storage
	cd $(ROOTDIR)runtime/storage ; $(EMULATOR_BUILD)/runtime $(RUNARGS) $(ARGS)

.PHONY: emulator run
