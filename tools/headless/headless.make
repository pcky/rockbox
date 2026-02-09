#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/

GCCOPTS += -DHEADLESSAPP -DHEADLESSAPP_KERNEL_DEMO

HEADLESS_SRC = \
    $(ROOTDIR)/tools/headless/headless.c \
    $(ROOTDIR)/tools/headless/headless_stubs.c \
    $(ROOTDIR)/tools/headless/kernel-headless.c \
    $(ROOTDIR)/firmware/common/linked_list.c \
    $(ROOTDIR)/firmware/kernel/mrsw_lock.c \
    $(ROOTDIR)/firmware/kernel/mutex.c \
    $(ROOTDIR)/firmware/kernel/queue.c \
    $(ROOTDIR)/firmware/kernel/semaphore.c \
    $(ROOTDIR)/firmware/kernel/thread.c \
    $(ROOTDIR)/firmware/kernel/thread-common.c \
    $(ROOTDIR)/firmware/kernel/tick.c \
    $(ROOTDIR)/firmware/kernel/timeout.c \
    $(ROOTDIR)/firmware/asm/ffs.c

HEADLESS_OBJ = $(call c2obj,$(HEADLESS_SRC))

OTHER_SRC += $(HEADLESS_SRC)

INCLUDES += -I$(ROOTDIR)/firmware/export \
            -I$(ROOTDIR)/firmware \
            -I$(ROOTDIR)/firmware/include \
            -I$(ROOTDIR)/firmware/kernel \
            -I$(ROOTDIR)/firmware/kernel/include \
            -I$(ROOTDIR)/firmware/target/hosted \
            -I$(ROOTDIR)/firmware/target/hosted/headless/app \
            -I$(ROOTDIR)/tools/headless \
            -I$(BUILDDIR)

.SECONDEXPANSION: # $$(OBJ) is not populated until after this

$(BUILDDIR)/$(BINARY): $$(HEADLESS_OBJ)
	$(call PRINTS,LD $(BINARY))
	$(SILENT)$(HOSTCC) $(GCCOPTS) $(GLOBAL_LDOPTS) -o $@ $+ $(LDOPTS)
