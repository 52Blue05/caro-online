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

# Liệt kê rõ module để các file .c còn sót lại từ phiên bản cũ không được biên dịch.
PROTO_OBJS := $(addprefix build/common/,protocol.o frame.o encode.o decode.o)
STORAGE_OBJS := $(addprefix build/storage/,connection.o users.o games.o queries.o settlement.o)

SERVER_OBJS := $(addprefix build/server/, \
    main.o server.o event_loop.o connections.o io.o diagnostics.o \
    commands.o responses.o presence.o auth.o account_results.o \
    challenge.o game.o match_clock.o match_start.o match_move.o match_end.o match_log.o \
    db_queue.o db_notify.o db_jobs.o)
SERVER_OBJS += $(PROTO_OBJS) build/common/sha256.o $(STORAGE_OBJS)

CLIENT_OBJS := $(addprefix build/client/, \
    main.o interactive.o net.o commands.o match_commands.o queries.o \
    events.o match_events.o query_events.o board.o menu.o \
    tui_terminal.o tui_input.o tui_actions.o tui_events.o tui_draw.o tui_board.o)
CLIENT_OBJS += $(PROTO_OBJS) build/tests/client_selftest.o build/tests/client_messages.o

TEST_OBJS := $(addprefix build/tests/,test_protocol.o protocol_framing.o protocol_parsing.o protocol_queries.o) \
             $(PROTO_OBJS)
TEST_GAME_OBJS := $(addprefix build/tests/,test_game.o game_rules.o game_wins.o game_end.o) \
                  build/server/game.o
TEST_STORAGE_OBJS := $(addprefix build/tests/,test_storage.o storage_basic.o storage_queries.o \
                      storage_settlement.o storage_recovery.o) $(STORAGE_OBJS)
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

$(BUILD_DIR)/%.o: src/%.c Makefile | dirs
	@echo [CC] $<
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/tests/%.o: tests/%.c Makefile | dirs
	@echo [CC] $<
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

clean:
	@echo [CLEAN] Removing build and binary directories...
	$(DO_CLEAN)
	@echo [OK] Clean completed.

build/storage/connection.o: build/schema_sql.h
build/schema_sql.h: schema.sql tools/embed_schema.py | dirs
	$(PYTHON) tools/embed_schema.py

# Chỉ đọc phụ thuộc của các module đang dùng, kể cả khi build/ có file .d cũ.
ALL_OBJS := $(sort $(SERVER_OBJS) $(CLIENT_OBJS) $(TEST_OBJS) $(TEST_GAME_OBJS) $(TEST_STORAGE_OBJS) $(TEST_AUTH_OBJS))
-include $(ALL_OBJS:.o=.d)
