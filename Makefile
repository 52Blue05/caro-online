# ==============================================================================
# Makefile - Online Caro Game in C (POSIX C11)
# ==============================================================================

CC ?= gcc
CFLAGS := -Wall -Wextra -std=c11 -pedantic -O2
LDFLAGS :=

BIN_DIR   := bin
BUILD_DIR := build

CPPFLAGS += -Iinclude -Isrc/client -Isrc/server -Itests/unit -Ibuild -D_POSIX_C_SOURCE=200809L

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
define DO_CLEAN
	@rm -rf $(BUILD_DIR) $(BIN_DIR)
endef
endif

# Mỗi tệp .o trong build/ có cùng đường dẫn con với mã nguồn trong src/ hoặc tests/.
PROTO_OBJS := $(addprefix build/common/,protocol.o frame.o encode.o decode.o)
STORAGE_OBJS := $(addprefix build/storage/,connection.o users.o games.o queries.o settlement.o)

SERVER_OBJS := $(addprefix build/server/, \
    main.o server.o diagnostics.o commands.o responses.o \
    network/event_loop.o network/connections.o network/io.o \
    lobby/auth.o lobby/account_results.o lobby/presence.o lobby/challenge.o \
    game/game.o game/match_start.o game/match_clock.o game/match_move.o game/match_end.o game/match_log.o \
    db/db_queue.o db/db_notify.o db/db_jobs.o)
SERVER_OBJS += $(PROTO_OBJS) build/common/sha256.o $(STORAGE_OBJS)

CLIENT_OBJS := $(addprefix build/client/, \
    main.o interactive.o net.o board.o menu.o \
    commands/commands.o commands/match_commands.o commands/queries.o \
    events/events.o events/match_events.o events/query_events.o)
CLIENT_OBJS += $(PROTO_OBJS) build/tests/unit/client/client_selftest.o build/tests/unit/client/client_messages.o

ifneq ($(OS),Windows_NT)
    # Auto-select a usable Linux client UI.  ANSI needs no ncurses
    # development package, while ncursesw is checked explicitly before
    # it is selected as the default.
    ifeq ($(origin TUI),undefined)
        NCURSES_WIDE_AVAILABLE := $(shell printf '\#include <ncursesw/curses.h>\nint main(void){return 0;}\n' | $(CC) $(CPPFLAGS) -D_XOPEN_SOURCE_EXTENDED -x c - -lncursesw -o /dev/null >/dev/null 2>&1 && echo 1)
        ifeq ($(NCURSES_WIDE_AVAILABLE),1)
            TUI := 1
        else
            TUI := ansi
            $(warning ncursesw is unavailable; defaulting to the dependency-free ANSI TUI)
        endif
    endif
endif
ifeq ($(TUI),1)
    NCURSES_WIDE_AVAILABLE := $(shell printf '\#include <ncursesw/curses.h>\nint main(void){return 0;}\n' | $(CC) $(CPPFLAGS) -D_XOPEN_SOURCE_EXTENDED -x c - -lncursesw -o /dev/null >/dev/null 2>&1 && echo 1)
    ifneq ($(NCURSES_WIDE_AVAILABLE),1)
        NCURSES_H_AVAILABLE := $(shell printf '\#include <ncurses.h>\nint main(void){return 0;}\n' | $(CC) $(CPPFLAGS) -D_XOPEN_SOURCE_EXTENDED -x c - -lncursesw -o /dev/null >/dev/null 2>&1 && echo 1)
    endif
    ifneq ($(NCURSES_WIDE_AVAILABLE)$(NCURSES_H_AVAILABLE),)
        NCURSES_WIDE_AVAILABLE := 1
    endif
    ifneq ($(NCURSES_WIDE_AVAILABLE),1)
        $(error ncursesw is unavailable. Install libncurses-dev, or build TUI=ansi or TUI=0)
    endif
    CPPFLAGS += -DCARO_TUI -D_XOPEN_SOURCE_EXTENDED
    CLIENT_OBJS += build/client/tui/tui.o build/client/tui/tui_draw.o
    CLIENT_LIBS += -lncursesw
    TUI_TEST := tests/test_tui.py
else ifeq ($(TUI),ansi)
    CPPFLAGS += -DCARO_TUI
    CLIENT_OBJS += $(addprefix build/client/ansi/,tui_terminal.o tui_actions.o tui_board.o tui_draw.o tui_events.o tui_input.o)
    TUI_TEST := tests/test_tui_ansi.py
endif
ifneq ($(TUI_TEST),)
    CLIENT_OBJS += build/client/clock.o
endif

TEST_OBJS := $(addprefix build/tests/unit/protocol/,test_protocol.o protocol_framing.o protocol_parsing.o protocol_queries.o) \
             $(PROTO_OBJS)
TEST_GAME_OBJS := $(addprefix build/tests/unit/game/,test_game.o game_rules.o game_wins.o game_end.o) \
                  build/server/game/game.o
TEST_STORAGE_OBJS := $(addprefix build/tests/unit/storage/,test_storage.o storage_basic.o storage_queries.o \
                      storage_settlement.o storage_recovery.o) $(STORAGE_OBJS)
TEST_AUTH_OBJS := build/tests/unit/auth/test_auth.o build/server/lobby/auth.o build/common/sha256.o $(STORAGE_OBJS)

ALL_OBJS := $(sort $(SERVER_OBJS) $(CLIENT_OBJS) $(TEST_OBJS) $(TEST_GAME_OBJS) $(TEST_STORAGE_OBJS) $(TEST_AUTH_OBJS))
OUTPUT_DIRS := $(BIN_DIR) $(sort $(patsubst %/,%,$(dir $(ALL_OBJS))))

.PHONY: all server client test test_game test_storage test_auth test_tui test_clock sanitize clean dirs
.SECONDARY:

all: dirs server client test

sanitize:
	$(MAKE) clean
	$(MAKE) all CFLAGS="-Wall -Wextra -std=c11 -pedantic -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie" LDFLAGS="-fsanitize=address,undefined -no-pie"

dirs: $(OUTPUT_DIRS)

$(OUTPUT_DIRS):
ifeq ($(OS),Windows_NT)
	@if not exist "$(subst /,\,$@)" mkdir "$(subst /,\,$@)"
else
	@mkdir -p "$@"
endif

server: dirs $(SERVER_BIN)

client: dirs $(CLIENT_BIN)

test_tui: server client
ifeq ($(TUI_TEST),)
	$(error Choose TUI=1 or TUI=ansi for test_tui)
else
	$(PYTHON) $(TUI_TEST)
endif

test_clock: server
	$(PYTHON) tests/test_clock.py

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
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) $(CLIENT_LIBS)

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
-include $(ALL_OBJS:.o=.d)
