#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/
# $Id$
#

INCLUDES += -I$(FIRMDIR)/include -I$(FIRMDIR)/export $(TARGET_INC) -I$(BUILDDIR) -I$(APPSDIR)

SIMFLAGS += $(INCLUDES) $(DEFINES) -DHAVE_CONFIG_H $(GCCOPTS)

.SECONDEXPANSION: # $$(OBJ) is not populated until after this

# If a .rockbox tree has been staged (make rbroot), bake it into the module's
# virtual filesystem so the build boots with its fonts, langs, themes and
# codecs already present. Emscripten's MEMFS starts empty otherwise.
WASM_RBROOT := $(BUILDDIR)/rbroot
WASM_PRELOAD := $(if $(wildcard $(WASM_RBROOT)/.rockbox),--preload-file $(WASM_RBROOT)@/,)

# emcc infers the output kind from the extension: .js gives us just the JS
# loader and the .wasm itself, no default HTML shell -- the Svelte PWA in
# wasm-spike/webapp/ hosts the module in its own page instead. No objcopy
# step -- unlike ypr0, there is no ELF to strip down here.
$(BUILDDIR)/$(BINARY) : $$(OBJ) $(FIRMLIB) $(VOICESPEEXLIB) $(CORE_LIBS)
	$(call PRINTS,LD $(@F))$(CC) $(GCCOPTS) -o $@ $(OBJ) \
		-L$(BUILDDIR)/firmware -lfirmware \
		-L$(RBCODEC_BLD)/codecs $(call a2lnk, $(VOICESPEEXLIB)) \
		-L$(BUILDDIR)/lib $(call a2lnk,$(CORE_LIBS)) \
		$(WASM_PRELOAD) $(LDOPTS) $(GLOBAL_LDOPTS)

# Stage the .rockbox tree that the above bakes in. Run this once, then relink.
.PHONY: rbroot
rbroot: $(BUILDDIR)/rockbox.zip
	$(SILENT)rm -rf $(WASM_RBROOT) && mkdir -p $(WASM_RBROOT)
	$(SILENT)cd $(WASM_RBROOT) && unzip -oq $(BUILDDIR)/rockbox.zip
	$(call PRINTS,STAGED $(WASM_RBROOT)/.rockbox)
