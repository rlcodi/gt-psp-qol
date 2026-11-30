TARGET = gtpspqol_grid
OBJS = plugin.o grid_spots.o
CFLAGS = -Os -G0 -Wall -Wextra -Werror -std=gnu99 -fno-builtin -fno-tree-loop-distribute-patterns -mno-check-zero-division
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
LDFLAGS = -nostartfiles
USE_USER_LIBS = 1
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
