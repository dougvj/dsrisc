
EXECUTABLE=emu
CFLAGS=-Wall -I../common -I../assembler
COMMONLIB=../common/build/$(BUILDTYPE)/libcommon.a
ASLIB=../assembler/build/$(BUILDTYPE)/libas.a
LDFLAGS= -L../common/build/$(BUILDTYPE) -L../assembler/build/$(BUILDTYPE) -las -lcommon -lSDL2

SRC=$(wildcard *.c)
BUILDTYPE ?= debug
BUILD_DIR=build/$(BUILDTYPE)
OBJ=$(patsubst %.c, $(BUILD_DIR)/%.o, $(SRC))

all: debug

$(EXECUTABLE): $(OBJ)
	gcc  -o $@ $^ $(LDFLAGS)

$(COMMONLIB):
	$(MAKE) -C ../common BUILDTYPE=$(BUILDTYPE)

$(ASLIB):
	$(MAKE) -C ../common BUILDTYPE=$(BUILDTYPE)

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	gcc $(CFLAGS) -c $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(OBJ) $(BUILD_DIR) $(EXECUTABLE)

debug: CFLAGS += -g -fsanitize=address -fno-omit-frame-pointer
debug: LDFLAGS := -fsanitize=address $(LDFLAGS)
debug: BUILDTYPE=debug
debug: $(EXECUTABLE)
release: CFLAGS += -O2
release: BUILDTYPE=release
release: $(EXECUTABLE)

.PHONY: all clean debug release
