
EXECUTABLE=as
LIBRARY=$(BUILD_DIR)/libas.a
CFLAGS=-Wall -I../common
COMMONLIB=../common/build/$(BUILDTYPE)/libcommon.a
LDFLAGS= -L../common/build/$(BUILDTYPE) -lcommon

SRC=$(wildcard *.c)
BUILDTYPE ?= debug
BUILD_DIR=build/$(BUILDTYPE)
OBJ=$(patsubst %.c, $(BUILD_DIR)/%.o, $(SRC))
# Everything but main
LIBRARY_OBJS=$(filter-out $(BUILD_DIR)/main.o, $(OBJ))

all: debug

$(EXECUTABLE): $(OBJ) $(COMMONLIB)
	gcc $(LDFLAGS) -o $@ $^

$(LIBRARY):
	ar rcs $@ $(LIBRARY_OBJS)

$(COMMONLIB):
	$(MAKE) -C ../common BUILDTYPE=$(BUILDTYPE)

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	gcc $(CFLAGS) -c $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(OBJ) $(BUILD_DIR) $(EXECUTABLE)
	rm -rf $(LIBRARY)

debug: CFLAGS += -g -fsanitize=address -fno-omit-frame-pointer
debug: LDFLAGS += -fsanitize=address
debug: BUILDTYPE=debug
debug: $(EXECUTABLE)
debug: $(LIBRARY)
release: CFLAGS += -O2
release: BUILDTYPE=release
release: $(EXECUTABLE)
release: $(LIBRARY)

.PHONY: all clean debug release
