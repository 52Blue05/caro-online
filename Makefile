# ==============================================================================
# Makefile - Online Caro Game in C (POSIX C11)
# ==============================================================================

CC ?= gcc
CFLAGS := -Wall -Wextra -std=c11 -pedantic -O2
LDFLAGS :=

BIN_DIR   := bin
BUILD_DIR := build

CPPFLAGS += -Iinclude -Isrc/client -Ibuild -D_POSIX_C_SOURCE=200809L

ifeq ($(OS),Windows_NT)
    PYTHON ?= python
    SERVER_BIN := $(BIN_DIR)/caro_server.exe
    CLIENT_BIN := $(BIN_DIR)/caro_client.exe
    TEST_BIN   := $(BIN_DIR)/test_protocol.exe
    TEST_GAME_BIN := $(BIN_DIR)/test_game.exe
    TEST_STORAGE_BIN := $(BIN_DIR)/test_storage.exe
    TEST_AUTH_BIN := $(BIN_DIR)/test_auth.exe
    LDFLAGS    += -lws2_32
    RUN_TEST   = $(subst /,\,$(TEST_BIN))
    RUN_TEST_GAME = $(subst /,\,$(TEST_GAME_BIN))
    RUN_TEST_STORAGE = $(subst /,\,$(TEST_STORAGE_BIN))
    RUN_TEST_AUTH = $(subst /,\,$(TEST_AUTH_BIN))
define MAKE_DIRS
	@if not exist "$(subst /,\,$(BIN_DIR))" mkdir "$(subst /,\,$(BIN_DIR))"
	@if not exist "$(subst /,\,$(BUILD_DIR))" mkdir "$(subst /,\,$(BUILD_DIR))"
	@if not exist "$(subst /,\,$(BUILD_DIR)/server)" mkdir "$(subst /,\,$(BUILD_DIR)/server)"
	@if not exist "$(subst /,\,$(BUILD_DIR)/client)" mkdir "$(subst /,\,$(BUILD_DIR)/client)"
	@if not exist "$(subst /,\,$(BUILD_DIR)/common)" mkdir "$(subst /,\,$(BUILD_DIR)/common)"
	@if not exist "$(subst /,\,$(BUILD_DIR)/storage)" mkdir "$(subst /,\,$(BUILD_DIR)/storage)"
	@if not exist "$(subst /,\,$(BUILD_DIR)/tests)" mkdir "$(subst /,\,$(BUILD_DIR)/tests)"
endef
define DO_CLEAN
	@if exist $(subst /,\,$(BUILD_DIR)) rmdir /S /Q $(subst /,\,$(BUILD_DIR))
	@if exist $(subst /,\,$(BIN_DIR)) rmdir /S /Q $(subst /,\,$(BIN_DIR))
endef
else
    PYTHON ?= python3
    SERVER_BIN := $(BIN_DIR)/caro_server
    CLIENT_BIN := $(BIN_DIR)/caro_client
    TEST_BIN   := $(BIN_DIR)/test_protocol
    TEST_GAME_BIN := $(BIN_DIR)/test_game
    TEST_STORAGE_BIN := $(BIN_DIR)/test_storage
    TEST_AUTH_BIN := $(BIN_DIR)/test_auth
    RUN_TEST   = ./$(TEST_BIN)
    RUN_TEST_GAME = ./$(TEST_GAME_BIN)
    RUN_TEST_STORAGE = ./$(TEST_STORAGE_BIN)
    RUN_TEST_AUTH = ./$(TEST_AUTH_BIN)
define MAKE_DIRS
	@mkdir -p $(BIN_DIR) $(BUILD_DIR)/server $(BUILD_DIR)/client $(BUILD_DIR)/common $(BUILD_DIR)/storage $(BUILD_DIR)/tests
endef
define DO_CLEAN
	@rm -rf $(BUILD_DIR) $(BIN_DIR)
endef
endif

# Một thư mục ứng với một nhóm đối tượng.
objects = $(patsubst src/%.c,build/%.o,$(wildcard src/$(1)/*.c))
COMMON_OBJS := $(call objects,common)
PROTO_OBJS := $(filter-out build/common/sha256.o,$(COMMON_OBJS))
STORAGE_OBJS := $(call objects,storage)
SERVER_OBJS := $(call objects,server) $(COMMON_OBJS) $(STORAGE_OBJS)
CLIENT_OBJS := $(call objects,client) $(PROTO_OBJS) build/tests/client_selftest.o build/tests/client_messages.o

# Mỗi bộ có một test_<nhóm>.c và các ca kiểm tra <nhóm>_*.c.
checks = build/tests/test_$(1).o $(patsubst tests/%.c,build/tests/%.o,$(wildcard tests/$(1)_*.c))
TEST_OBJS := $(call checks,protocol) $(PROTO_OBJS)
TEST_GAME_OBJS := $(call checks,game) build/server/game.o
TEST_STORAGE_OBJS := $(call checks,storage) $(STORAGE_OBJS)
TEST_AUTH_OBJS := build/tests/test_auth.o build/server/auth.o build/common/sha256.o $(STORAGE_OBJS)

.PHONY: all server client test test_game test_storage test_auth sanitize clean dirs
.SECONDARY:

all: dirs server client test

sanitize:
	$(MAKE) clean
	$(MAKE) all CFLAGS="-Wall -Wextra -std=c11 -pedantic -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer" LDFLAGS="-fsanitize=address,undefined"

dirs:
	$(MAKE_DIRS)

server: dirs $(SERVER_BIN)

client: dirs $(CLIENT_BIN)

test: dirs $(TEST_BIN) $(TEST_GAME_BIN) $(TEST_STORAGE_BIN) $(TEST_AUTH_BIN)
	@echo [TEST] Executing $(TEST_BIN)...
	@$(RUN_TEST)
	@echo [TEST] Executing $(TEST_GAME_BIN)...
	@$(RUN_TEST_GAME)
	@echo [TEST] Executing $(TEST_STORAGE_BIN)...
	@$(RUN_TEST_STORAGE)
	@echo [TEST] Executing $(TEST_AUTH_BIN)...
	@$(RUN_TEST_AUTH)

test_game: dirs $(TEST_GAME_BIN)
	@echo [TEST] Executing $(TEST_GAME_BIN)...
	@$(RUN_TEST_GAME)

test_storage: dirs $(TEST_STORAGE_BIN)
	@echo [TEST] Executing $(TEST_STORAGE_BIN)...
	@$(RUN_TEST_STORAGE)

test_auth: dirs $(TEST_AUTH_BIN)
	@echo [TEST] Executing $(TEST_AUTH_BIN)...
	@$(RUN_TEST_AUTH)

$(SERVER_BIN): $(SERVER_OBJS)
	@echo [LD] $@
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) -lsqlite3 -lpthread

$(CLIENT_BIN): $(CLIENT_OBJS)
	@echo [LD] $@
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_BIN): $(TEST_OBJS)
	@echo [LD] $@
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_GAME_BIN): $(TEST_GAME_OBJS)
	@echo [LD] $@
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_STORAGE_BIN): $(TEST_STORAGE_OBJS)
	@echo [LD] $@
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) -lsqlite3 -lpthread

$(TEST_AUTH_BIN): $(TEST_AUTH_OBJS)
	@echo [LD] $@
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) -lsqlite3 -lpthread

$(BUILD_DIR)/%.o: src/%.c | dirs
	@echo [CC] $<
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/tests/%.o: tests/%.c | dirs
	@echo [CC] $<
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

clean:
	@echo [CLEAN] Removing build and binary directories...
	$(DO_CLEAN)
	@echo [OK] Clean completed.

build/storage/connection.o: build/schema_sql.h
build/schema_sql.h: schema.sql tools/embed_schema.py | dirs
	$(PYTHON) tools/embed_schema.py

-include $(wildcard build/*/*.d)
