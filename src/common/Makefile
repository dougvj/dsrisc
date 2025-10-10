
LIBRARY=libcommon.a
CFLAGS=-Wall -I../common
LDFLAGS=

SRC=$(wildcard *.c)
BUILDTYPE ?= debug
BUILD_DIR=build/$(BUILDTYPE)
OBJ=$(patsubst %.c, $(BUILD_DIR)/%.o, $(SRC))

all: debug

$(LIBRARY): $(OBJ)
	ar rcs $(BUILD_DIR)/$@ $(OBJ)

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	gcc $(CFLAGS) -c $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(OBJ) $(BUILD_DIR) $(LIBRARY)

debug: CFLAGS += -g -fsanitize=address -fno-omit-frame-pointer
debug: LDFLAGS += -fsanitize=address
debug: BUILDTYPE=debug
debug: $(LIBRARY)
release: CFLAGS += -O2
release: BUILDTYPE=release
release: $(LIBRARY)

.PHONY: all clean debug release
